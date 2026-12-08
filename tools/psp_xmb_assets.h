/* psp_xmb_assets.h - decodes a PSP game's XMB extras for the firmware
 * (included by psp_media.c in the ffmpeg audio build, /system/bin/psp_audio):
 *
 *   psp_audio --xmb-assets <ICON1.PMF|-> <SND0.AT3|-> <out.icon> <out.pcm>
 *
 * ICON1.PMF (H.264 in a PSMF stream, 144x80) becomes RGB565 frames for the
 * animated game icon: header "XICN", width, height, fps * 1000, frame count
 * (all little-endian uint32), then the frames. SND0.AT3 (ATRAC3/ATRAC3plus in
 * RIFF) becomes raw 44.1 kHz stereo S16 for the menu music. Each output is
 * written under a temporary name and renamed when complete, so the firmware
 * only ever maps finished files. */
#include <libswscale/swscale.h>
#include <libavutil/imgutils.h>

#define XA_ICON_W 144
#define XA_ICON_H 80
#define XA_ICON_MAX_FRAMES 300
#define XA_BGM_MAX_S 90

static int xa_finish(const char *tmp, const char *out, int ok) {
    if (ok) ok = rename(tmp, out) == 0;
    if (!ok) unlink(tmp);
    return ok;
}

static int xa_decode_icon(const char *in, const char *out) {
    char tmp[256];
    snprintf(tmp, sizeof(tmp), "%s.part", out);
    AVFormatContext *fmt = NULL;
    AVCodecContext *dec = NULL;
    struct SwsContext *sws = NULL;
    AVFrame *frame = av_frame_alloc();
    AVPacket *pkt = av_packet_alloc();
    FILE *f = NULL;
    int ok = 0, frames = 0;
    if (!frame || !pkt) goto done;
    if (avformat_open_input(&fmt, in, NULL, NULL) < 0 || avformat_find_stream_info(fmt, NULL) < 0) goto done;
    int vs = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
    if (vs < 0) goto done;
    const AVCodec *codec = avcodec_find_decoder(fmt->streams[vs]->codecpar->codec_id);
    if (!codec || !(dec = avcodec_alloc_context3(codec))) goto done;
    if (avcodec_parameters_to_context(dec, fmt->streams[vs]->codecpar) < 0 || avcodec_open2(dec, codec, NULL) < 0) goto done;
    AVRational fr = av_guess_frame_rate(fmt, fmt->streams[vs], NULL);
    uint32_t fps1000 = (fr.num > 0 && fr.den > 0) ? (uint32_t)((int64_t)fr.num * 1000 / fr.den) : 29970;
    if (fps1000 < 1000 || fps1000 > 60000) fps1000 = 29970;
    if (!(f = fopen(tmp, "wb"))) goto done;
    uint32_t hdr[5] = { 0x4e434958u /* "XICN" */, XA_ICON_W, XA_ICON_H, fps1000, 0 };
    fwrite(hdr, sizeof(hdr), 1, f);
    static uint16_t px[XA_ICON_W * XA_ICON_H];
    int eof = 0;
    while (frames < XA_ICON_MAX_FRAMES) {
        int r = avcodec_receive_frame(dec, frame);
        if (r == 0) {
            sws = sws_getCachedContext(sws, frame->width, frame->height, frame->format,
                                       XA_ICON_W, XA_ICON_H, AV_PIX_FMT_RGB565LE,
                                       SWS_BILINEAR, NULL, NULL, NULL);
            if (!sws) goto done;
            uint8_t *dst[4] = { (uint8_t *)px, NULL, NULL, NULL };
            int stride[4] = { XA_ICON_W * 2, 0, 0, 0 };
            sws_scale(sws, (const uint8_t *const *)frame->data, frame->linesize, 0, frame->height, dst, stride);
            fwrite(px, sizeof(px), 1, f);
            frames++;
            continue;
        }
        if (r == AVERROR_EOF) break;
        if (eof) break;
        if (av_read_frame(fmt, pkt) < 0) { eof = 1; avcodec_send_packet(dec, NULL); continue; }
        if (pkt->stream_index == vs) avcodec_send_packet(dec, pkt);
        av_packet_unref(pkt);
    }
    hdr[4] = (uint32_t)frames;
    fseek(f, 0, SEEK_SET);
    fwrite(hdr, sizeof(hdr), 1, f);
    ok = frames > 0;
done:
    if (f) fclose(f);
    sws_freeContext(sws);
    av_packet_free(&pkt);
    av_frame_free(&frame);
    avcodec_free_context(&dec);
    avformat_close_input(&fmt);
    return xa_finish(tmp, out, ok);
}

static int xa_decode_bgm(const char *in, const char *out) {
    char tmp[256];
    snprintf(tmp, sizeof(tmp), "%s.part", out);
    AVFormatContext *fmt = NULL;
    AVCodecContext *dec = NULL;
    SwrContext *swr = NULL;
    AVFrame *frame = av_frame_alloc();
    AVPacket *pkt = av_packet_alloc();
    FILE *f = NULL;
    int ok = 0;
    long written = 0, cap = 44100L * XA_BGM_MAX_S;
    if (!frame || !pkt) goto done;
    if (avformat_open_input(&fmt, in, NULL, NULL) < 0 || avformat_find_stream_info(fmt, NULL) < 0) goto done;
    int as = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
    if (as < 0) goto done;
    const AVCodec *codec = avcodec_find_decoder(fmt->streams[as]->codecpar->codec_id);
    if (!codec || !(dec = avcodec_alloc_context3(codec))) goto done;
    if (avcodec_parameters_to_context(dec, fmt->streams[as]->codecpar) < 0 || avcodec_open2(dec, codec, NULL) < 0) goto done;
    AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
    if (swr_alloc_set_opts2(&swr, &stereo, AV_SAMPLE_FMT_S16, 44100,
                            &dec->ch_layout, dec->sample_fmt, dec->sample_rate, 0, NULL) < 0 ||
        swr_init(swr) < 0) goto done;
    if (!(f = fopen(tmp, "wb"))) goto done;
    static int16_t buf[2 * 8192];
    int eof = 0;
    while (written < cap) {
        int r = avcodec_receive_frame(dec, frame);
        if (r == 0) {
            uint8_t *o[1] = { (uint8_t *)buf };
            int n = swr_convert(swr, o, 8192, (const uint8_t **)frame->extended_data, frame->nb_samples);
            if (n > 0) { fwrite(buf, 4, (size_t)n, f); written += n; }
            continue;
        }
        if (r == AVERROR_EOF) break;
        if (eof) break;
        if (av_read_frame(fmt, pkt) < 0) { eof = 1; avcodec_send_packet(dec, NULL); continue; }
        if (pkt->stream_index == as) avcodec_send_packet(dec, pkt);
        av_packet_unref(pkt);
    }
    ok = written > 44100 / 4; /* at least a quarter of a second */
done:
    if (f) fclose(f);
    swr_free(&swr);
    av_packet_free(&pkt);
    av_frame_free(&frame);
    avcodec_free_context(&dec);
    avformat_close_input(&fmt);
    return xa_finish(tmp, out, ok);
}

/* The icon first: it shows at once; the music follows a moment later. */
static int xa_main(int argc, char **argv) {
    if (argc < 6) return 1;
    av_log_set_level(AV_LOG_QUIET);
    int ok = 0;
    if (strcmp(argv[2], "-") != 0) ok |= xa_decode_icon(argv[2], argv[4]);
    if (strcmp(argv[3], "-") != 0) ok |= xa_decode_bgm(argv[3], argv[5]) << 1;
    return ok ? 0 : 2;
}
