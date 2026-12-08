/*
 * gst_pspvdec.c - GStreamer element "pspvdech264": H.264 on the MT6592
 * hardware decoder (psp_vdec_client.h -> psp_vdec_helper -> VDEC).
 *
 * Ranked above avdec_h264, so playbin/decodebin (the browser's video) pick it
 * for 8-bit 4:2:0 H.264 up to 1920x1088; h264parse in front gives Annex B
 * access units. Pictures come back in display order, each one goes to the
 * pending frame with the smallest PTS. If the helper fails mid-stream it is
 * restarted and decoding resumes at the next IDR picture. The element is not
 * registered when the phone has no hardware decoder (or PSP_VIDEO_HW=0).
 */
#include <gst/gst.h>
#include <gst/video/video.h>
#include <gst/video/gstvideodecoder.h>
#include "psp_vdec_client.h"

GST_DEBUG_CATEGORY_STATIC(pspvdec_debug);
#define GST_CAT_DEFAULT pspvdec_debug

typedef struct {
	GstVideoDecoder parent;
	vdec_client *c;
	GstVideoCodecState *input;
	gint out_w, out_h;
	guint fails;
} GstPspVdec;

typedef struct {
	GstVideoDecoderClass parent_class;
} GstPspVdecClass;

GType gst_psp_vdec_get_type(void);
G_DEFINE_TYPE(GstPspVdec, gst_psp_vdec, GST_TYPE_VIDEO_DECODER)
#define PSP_VDEC(o) ((GstPspVdec *)(o))

static GstStaticPadTemplate sink_template = GST_STATIC_PAD_TEMPLATE("sink", GST_PAD_SINK, GST_PAD_ALWAYS,
	GST_STATIC_CAPS("video/x-h264, stream-format = (string) byte-stream, alignment = (string) au, "
			"profile = (string) { constrained-baseline, baseline, main, high }, "
			"width = (int) [ 16, 1920 ], height = (int) [ 16, 1088 ]"));

static GstStaticPadTemplate src_template = GST_STATIC_PAD_TEMPLATE("src", GST_PAD_SRC, GST_PAD_ALWAYS,
	GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("I420")));

static gboolean psp_vdec_stop(GstVideoDecoder *dec)
{
	GstPspVdec *self = PSP_VDEC(dec);
	vdec_client_close(&self->c);
	g_clear_pointer(&self->input, gst_video_codec_state_unref);
	self->out_w = self->out_h = 0;
	return TRUE;
}

static gboolean psp_vdec_output_state(GstPspVdec *self, gint w, gint h)
{
	GstVideoDecoder *dec = GST_VIDEO_DECODER(self);
	if (w == self->out_w && h == self->out_h) return TRUE;
	GstVideoCodecState *st = gst_video_decoder_set_output_state(dec, GST_VIDEO_FORMAT_I420, w, h, self->input);
	if (!st) return FALSE;
	gst_video_codec_state_unref(st);
	self->out_w = w;
	self->out_h = h;
	return gst_video_decoder_negotiate(dec);
}

static gboolean psp_vdec_set_format(GstVideoDecoder *dec, GstVideoCodecState *state)
{
	GstPspVdec *self = PSP_VDEC(dec);
	g_clear_pointer(&self->input, gst_video_codec_state_unref);
	self->input = gst_video_codec_state_ref(state);
	gint w = GST_VIDEO_INFO_WIDTH(&state->info), h = GST_VIDEO_INFO_HEIGHT(&state->info);
	if (!self->c) {
		self->c = vdec_client_open(VDEC_CODEC_H264, (uint32_t)w, (uint32_t)h);
		if (!self->c) {
			GST_ERROR_OBJECT(self, "MT6592 decoder unavailable");
			return FALSE;
		}
		GST_INFO_OBJECT(self, "H.264 %dx%d on the MT6592 decoder", w, h);
	} else {
		/* new stream parameters (e.g. an adaptive switch): restart at the
		 * next IDR with the new SPS/PPS */
		vdec_client_restart(self->c);
	}
	self->out_w = self->out_h = 0;
	return psp_vdec_output_state(self, w, h);
}

/* Oldest (smallest PTS) frame still waiting for a picture. */
static GstVideoCodecFrame *psp_vdec_oldest(GstVideoDecoder *dec, guint *count)
{
	GList *frames = gst_video_decoder_get_frames(dec), *l;
	GstVideoCodecFrame *best = NULL;
	*count = g_list_length(frames);
	for (l = frames; l; l = l->next) {
		GstVideoCodecFrame *f = l->data;
		if (!best || (GST_CLOCK_TIME_IS_VALID(f->pts) &&
			      (!GST_CLOCK_TIME_IS_VALID(best->pts) || f->pts < best->pts)))
			best = f;
	}
	if (best) gst_video_codec_frame_ref(best);
	g_list_free_full(frames, (GDestroyNotify)gst_video_codec_frame_unref);
	return best;
}

static GstFlowReturn psp_vdec_pictures(GstPspVdec *self, const struct vdec_reply *rep)
{
	GstVideoDecoder *dec = GST_VIDEO_DECODER(self);
	GstFlowReturn ret = GST_FLOW_OK;
	for (guint32 i = 0; i < rep->npics && ret == GST_FLOW_OK; i++) {
		guint pending;
		GstVideoCodecFrame *frame = psp_vdec_oldest(dec, &pending);
		if (!frame) break;
		if (rep->pic[i].flags & VDEC_PIC_REPEAT) {
			/* not decodable: the sink keeps the previous picture */
			ret = gst_video_decoder_drop_frame(dec, frame);
			continue;
		}
		if (!psp_vdec_output_state(self, (gint)rep->width, (gint)rep->height)) {
			gst_video_decoder_drop_frame(dec, frame);
			return GST_FLOW_NOT_NEGOTIATED;
		}
		ret = gst_video_decoder_allocate_output_frame(dec, frame);
		if (ret != GST_FLOW_OK) {
			gst_video_decoder_drop_frame(dec, frame);
			break;
		}
		GstVideoCodecState *out = gst_video_decoder_get_output_state(dec);
		GstVideoFrame vf;
		if (out && gst_video_frame_map(&vf, &out->info, frame->output_buffer, GST_MAP_WRITE)) {
			uint8_t *data[3];
			int linesize[3];
			vdec_client_planes(self->c, rep, (int)i, data, linesize);
			for (int p = 0; p < 3; p++) {
				guint8 *dst = GST_VIDEO_FRAME_PLANE_DATA(&vf, p);
				gint stride = GST_VIDEO_FRAME_PLANE_STRIDE(&vf, p);
				gint rows = p ? ((gint)rep->height + 1) / 2 : (gint)rep->height;
				gint bytes = p ? ((gint)rep->width + 1) / 2 : (gint)rep->width;
				for (gint r = 0; r < rows; r++)
					memcpy(dst + r * stride, data[p] + r * linesize[p], (size_t)bytes);
			}
			gst_video_frame_unmap(&vf);
			ret = gst_video_decoder_finish_frame(dec, frame);
		} else {
			ret = gst_video_decoder_drop_frame(dec, frame);
		}
		if (out) gst_video_codec_state_unref(out);
	}
	return ret;
}

static GstFlowReturn psp_vdec_handle_frame(GstVideoDecoder *dec, GstVideoCodecFrame *frame)
{
	GstPspVdec *self = PSP_VDEC(dec);
	vdec_client *c = self->c;
	GstMapInfo map;
	struct vdec_reply rep;
	if (!c || !gst_buffer_map(frame->input_buffer, &map, GST_MAP_READ))
		return gst_video_decoder_drop_frame(dec, frame);
	uint32_t cmd = VDEC_CMD_DECODE, len = 0;
	gboolean ok = TRUE;
	if (c->need_init) {
		gboolean key = GST_VIDEO_CODEC_FRAME_IS_SYNC_POINT(frame) || vdec_client_h264_idr(map.data, (int)map.size);
		gboolean has = vdec_client_has_headers(c, map.data, (int)map.size);
		if (has) vdec_client_keep_headers(c, map.data, (int)map.size);
		if (!key || (!has && !c->headers_len)) {
			gst_buffer_unmap(frame->input_buffer, &map);
			return gst_video_decoder_drop_frame(dec, frame);   /* wait for an IDR */
		}
		cmd = VDEC_CMD_INIT;
	}
	len = vdec_client_put(c, map.data, (int)map.size, cmd == VDEC_CMD_INIT);
	gst_buffer_unmap(frame->input_buffer, &map);
	ok = len && vdec_client_call(c, cmd, len, &rep) == 0;
	gst_video_codec_frame_unref(frame);   /* the base class keeps it pending */
	if (!ok) {
		GST_WARNING_OBJECT(self, "decoder failed, restarting at the next IDR");
		if (++self->fails > 20) {
			GST_ELEMENT_ERROR(self, STREAM, DECODE, ("MT6592 decoder keeps failing"), (NULL));
			return GST_FLOW_ERROR;
		}
		vdec_client_restart(c);
		/* frames sent to the old decoder will never come back */
		guint pending;
		GstVideoCodecFrame *f;
		while ((f = psp_vdec_oldest(dec, &pending)) != NULL)
			gst_video_decoder_drop_frame(dec, f);
		return GST_FLOW_OK;
	}
	self->fails = 0;
	GstFlowReturn ret = psp_vdec_pictures(self, &rep);
	/* frames the decoder swallowed (no picture) would pile up */
	guint pending;
	GstVideoCodecFrame *f = psp_vdec_oldest(dec, &pending);
	if (f && pending > 24) gst_video_decoder_drop_frame(dec, f);
	else if (f) gst_video_codec_frame_unref(f);
	return ret;
}

static GstFlowReturn psp_vdec_drain(GstVideoDecoder *dec)
{
	GstPspVdec *self = PSP_VDEC(dec);
	struct vdec_reply rep;
	GstFlowReturn ret = GST_FLOW_OK;
	if (!self->c || self->c->need_init) return GST_FLOW_OK;
	for (int i = 0; i < 32 && ret == GST_FLOW_OK; i++) {
		if (vdec_client_call(self->c, VDEC_CMD_FLUSH, 0, &rep) || !rep.npics) break;
		ret = psp_vdec_pictures(self, &rep);
	}
	/* the decoder takes no more input after its end of stream */
	vdec_client_restart(self->c);
	return ret;
}

static gboolean psp_vdec_flush(GstVideoDecoder *dec)
{
	GstPspVdec *self = PSP_VDEC(dec);
	if (self->c) vdec_client_restart(self->c);
	return TRUE;
}

static void gst_psp_vdec_class_init(GstPspVdecClass *klass)
{
	GstElementClass *element = GST_ELEMENT_CLASS(klass);
	GstVideoDecoderClass *vdec = GST_VIDEO_DECODER_CLASS(klass);
	gst_element_class_add_static_pad_template(element, &sink_template);
	gst_element_class_add_static_pad_template(element, &src_template);
	gst_element_class_set_static_metadata(element, "MT6592 H.264 decoder",
		"Codec/Decoder/Video/Hardware", "H.264 on the MT6592 VDEC (78P01 phone)", "78P01psp");
	vdec->stop = GST_DEBUG_FUNCPTR(psp_vdec_stop);
	vdec->set_format = GST_DEBUG_FUNCPTR(psp_vdec_set_format);
	vdec->handle_frame = GST_DEBUG_FUNCPTR(psp_vdec_handle_frame);
	vdec->drain = GST_DEBUG_FUNCPTR(psp_vdec_drain);
	vdec->finish = GST_DEBUG_FUNCPTR(psp_vdec_drain);
	vdec->flush = GST_DEBUG_FUNCPTR(psp_vdec_flush);
}

static void gst_psp_vdec_init(GstPspVdec *self)
{
	gst_video_decoder_set_packetized(GST_VIDEO_DECODER(self), TRUE);
	gst_video_decoder_set_needs_format(GST_VIDEO_DECODER(self), TRUE);
}

static gboolean plugin_init(GstPlugin *plugin)
{
	GST_DEBUG_CATEGORY_INIT(pspvdec_debug, "pspvdec", 0, "MT6592 hardware video decoder");
	if (!vdec_client_available()) return TRUE;   /* no hardware: nothing to offer */
	return gst_element_register(plugin, "pspvdech264", GST_RANK_PRIMARY + 1, gst_psp_vdec_get_type());
}

#define PACKAGE "pspvdec"
GST_PLUGIN_DEFINE(GST_VERSION_MAJOR, GST_VERSION_MINOR, pspvdec, "MT6592 hardware video decoder",
		  plugin_init, "1.0", "unknown", PACKAGE, "https://localhost/78P01psp")
