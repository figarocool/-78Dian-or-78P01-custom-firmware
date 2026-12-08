/*
 * psp_vdec_hw.h - MT6592 hardware video decoding for psp_video: FFmpeg glue
 * around psp_vdec_client.h. Packets go through FFmpeg bitstream filters
 * (Annex B for H.264, unpacked B-frames for DivX); any failure returns -1
 * and the player continues with FFmpeg.
 */
#ifndef PSP_VDEC_HW_H
#define PSP_VDEC_HW_H

#include <libavcodec/bsf.h>
#include "psp_vdec_client.h"

typedef struct {
	vdec_client *c;
	AVBSFContext *bsf;
	AVPacket *fpkt;
	int64_t last_ts;
} vdec_hw;

static void vdec_hw_close(vdec_hw **hp)
{
	vdec_hw *h = *hp;
	if (!h) return;
	vdec_client_close(&h->c);
	av_bsf_free(&h->bsf);
	av_packet_free(&h->fpkt);
	free(h);
	*hp = NULL;
}

static vdec_hw *vdec_hw_open(const AVStream *stream)
{
	const AVCodecParameters *par = stream->codecpar;
	int codec = par->codec_id == AV_CODEC_ID_MPEG4 ? VDEC_CODEC_MPEG4 :
		    par->codec_id == AV_CODEC_ID_H264 ? VDEC_CODEC_H264 : 0;
	if (!codec || par->width < 16 || par->height < 16) return NULL;
	/* 4:2:0 8-bit only (H.264 High 10 / 4:2:2 stay in software) */
	if (par->format != AV_PIX_FMT_NONE && par->format != AV_PIX_FMT_YUV420P &&
	    par->format != AV_PIX_FMT_YUVJ420P) return NULL;
	vdec_hw *h = calloc(1, sizeof(*h));
	if (!h) return NULL;
	h->last_ts = AV_NOPTS_VALUE;
	const char *filter = codec == VDEC_CODEC_MPEG4 ? "mpeg4_unpack_bframes" :
			     (par->extradata_size > 0 && par->extradata[0] == 1 ? "h264_mp4toannexb" : "null");
	const AVBitStreamFilter *f = av_bsf_get_by_name(filter);
	if (!f || av_bsf_alloc(f, &h->bsf) < 0 ||
	    avcodec_parameters_copy(h->bsf->par_in, par) < 0) goto fail;
	h->bsf->time_base_in = stream->time_base;
	if (av_bsf_init(h->bsf) < 0 || !(h->fpkt = av_packet_alloc())) goto fail;
	if (!(h->c = vdec_client_open(codec, par->width, par->height))) goto fail;
	/* MPEG-4 in MP4/MKV keeps VOS/VOL in extradata */
	if (codec == VDEC_CODEC_MPEG4) vdec_client_set_headers(h->c, par->extradata, par->extradata_size);
	return h;
fail:
	vdec_hw_close(&h);
	return NULL;
}

/* Seek: restart the decoder, the next packet must be a keyframe. */
static void vdec_hw_reset(vdec_hw *h)
{
	vdec_client_restart(h->c);
	av_bsf_flush(h->bsf);
	h->last_ts = AV_NOPTS_VALUE;
}

/* Fill an AVFrame (no copy) with picture i of a reply. */
static void vdec_hw_frame(vdec_hw *h, const struct vdec_reply *rep, int i, AVFrame *frame,
			  const AVCodecParameters *par)
{
	av_frame_unref(frame);
	frame->format = AV_PIX_FMT_YUV420P;
	frame->width = rep->width;
	frame->height = rep->height;
	vdec_client_planes(h->c, rep, i, frame->data, frame->linesize);
	frame->color_range = par->color_range;
	frame->colorspace = par->color_space;
	frame->sample_aspect_ratio = par->sample_aspect_ratio;
}

#endif
