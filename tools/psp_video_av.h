#ifndef PSP_VIDEO_AV_H
#define PSP_VIDEO_AV_H

#include <signal.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>

#define VIDEO_RESUME_DIR "/persist/video"
#define VIDEO_CHECKPOINT_MS 5000
#define VIDEO_RATE 44100

static volatile sig_atomic_t video_stop;

#ifdef PSP_VIDEO_GLES2
#include "psp_video_gl.h"
#endif
#include "psp_vdec_hw.h"

static void video_request_stop(int signal)
{
    (void)signal;
    video_stop = 1;
}

static int video_resume_path(const char *path, char out[96])
{
    struct stat status;
    if (stat(path, &status) || !S_ISREG(status.st_mode)) return 0;
    uint64_t hash = UINT64_C(14695981039346656037);
    for (const unsigned char *p = (const unsigned char *)path; *p; p++)
        hash = (hash ^ *p) * UINT64_C(1099511628211);
    mkdir(VIDEO_RESUME_DIR, 0755);
    snprintf(out, 96, VIDEO_RESUME_DIR "/%016llx-%llx-%llx.pos",
             (unsigned long long)hash, (unsigned long long)status.st_size,
             (unsigned long long)status.st_mtime);
    return 1;
}

static int64_t video_read_position(const char *path)
{
    if (!*path) return 0;
    FILE *file = fopen(path, "r");
    long long value = 0;
    if (file) {
        if (fscanf(file, "%lld", &value) != 1) value = 0;
        fclose(file);
    }
    return value > 0 && value <= 7LL * 24 * 3600 * AV_TIME_BASE ? value : 0;
}

static void video_save_position(const char *path, int64_t position)
{
    if (!*path || position <= 0) return;
    char tmp[110];
    snprintf(tmp, sizeof(tmp), "%s.XXXXXX", path);
    int fd = mkstemp(tmp);
    if (fd < 0) return;
    char data[32];
    int length = snprintf(data, sizeof(data), "%lld\n", (long long)position);
    int ok = write(fd, data, length) == length && fsync(fd) == 0;
    if (close(fd) != 0) ok = 0;
    if (ok && rename(tmp, path) == 0) {
        int dir = open(VIDEO_RESUME_DIR, O_RDONLY | O_DIRECTORY);
        if (dir >= 0) { fsync(dir); close(dir); }
    } else {
        unlink(tmp);
    }
}

typedef struct {
    AVFormatContext *input;
    AVCodecContext *video, *audio;
    AVFrame *frame, *yuv_frame;
    uint8_t *yuv_buf;
    int yuv_w, yuv_h;
    AVPacket *packet;
    struct SwsContext *scale;
    SwrContext *resample;
    uint8_t *pcm;
    unsigned pcm_size;
    int video_stream, audio_stream;
    int64_t origin, position, seek_floor, next_video, next_audio, frame_step;
    int64_t wall_position;
    unsigned wall_ms, checkpoint;
    int clock_set, has_picture;
    int64_t seek_request;
    char resume_path[96];
    vdec_hw *hw;                 /* MT6592 VDEC; NULL = FFmpeg decodes video */
} video_player;

static uint16_t video_picture[LW * LH + 32];

static AVCodecContext *video_open_decoder(AVFormatContext *input, int stream)
{
    if (stream < 0) return NULL;
    const AVCodecParameters *parameters = input->streams[stream]->codecpar;
    const AVCodec *codec = avcodec_find_decoder(parameters->codec_id);
    if (!codec) return NULL;
    AVCodecContext *context = avcodec_alloc_context3(codec);
    if (!context) return NULL;
    if (avcodec_parameters_to_context(context, parameters) >= 0) {
        if (parameters->codec_type == AVMEDIA_TYPE_VIDEO) {
            context->thread_count = 8; /* all 8 Cortex-A7 NEON cores */
            context->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
            context->flags2 |= AV_CODEC_FLAG2_FAST;
        } else {
            context->thread_count = 1;
        }
        if (avcodec_open2(context, codec, NULL) >= 0) return context;
    }
    avcodec_free_context(&context);
    return NULL;
}

static void video_refresh(video_player *player)
{
    if (!player->has_picture) return;
#ifdef PSP_VIDEO_GLES2
    if (vgl.active) {
        vgl_render_cached();
        return;
    }
#endif
    memcpy(frame_buf, video_picture, sizeof(frame_buf));
    vid_draw_frame_and_osd(NULL);
}

/* Audio runs on its own thread from a queue of timed PCM. Files often
 * interleave the audio well ahead of the video (0.8 s in common AVI): the
 * decoder must not wait on audio packets, or the video starves. The thread
 * writes each sample when the playback clock reaches its timestamp. */
#include <pthread.h>
#define AQ_RING (VIDEO_RATE * 4)            /* frames: 4 s of stereo audio */
static int16_t aq_ring[AQ_RING * 2];
static unsigned aq_head, aq_count;
static int64_t aq_stamp;                    /* timestamp of the frame at aq_head */
static pthread_mutex_t aq_lock = PTHREAD_MUTEX_INITIALIZER;
static volatile int aq_quit;
static int aq_running;
static pthread_t aq_thread;
static video_player *aq_player;

static void aq_clear(void)
{
    pthread_mutex_lock(&aq_lock);
    aq_head = aq_count = 0;
    pthread_mutex_unlock(&aq_lock);
}

static void aq_advance(unsigned n)
{
    aq_head = (aq_head + n) % AQ_RING;
    aq_count -= n;
    aq_stamp += av_rescale(n, AV_TIME_BASE, VIDEO_RATE);
}

static void aq_push(int64_t stamp, const int16_t *pcm, unsigned n)
{
    pthread_mutex_lock(&aq_lock);
    int64_t expected = aq_stamp + av_rescale(aq_count, AV_TIME_BASE, VIDEO_RATE);
    if (!aq_count || stamp - expected > 200000 || expected - stamp > 200000) {
        aq_head = aq_count = 0;             /* start, or a jump in the stream */
        aq_stamp = stamp;
    }
    if (n > AQ_RING) { pcm += (n - AQ_RING) * 2; n = AQ_RING; }
    if (aq_count + n > AQ_RING) aq_advance(aq_count + n - AQ_RING);   /* drop the oldest */
    unsigned tail = (aq_head + aq_count) % AQ_RING;
    for (unsigned done = 0; done < n;) {
        unsigned chunk = n - done;
        if (chunk > AQ_RING - tail) chunk = AQ_RING - tail;
        memcpy(aq_ring + tail * 2, pcm + done * 2, chunk * 4);
        done += chunk;
        tail = (tail + chunk) % AQ_RING;
    }
    aq_count += n;
    pthread_mutex_unlock(&aq_lock);
}

static void *aq_main(void *unused)
{
    (void)unused;
    static int16_t out[1024 * 2];
    while (!aq_quit) {
        video_player *p = aq_player;
        if (vid_paused || !p || !p->clock_set || alsa_fd < 0) { usleep(10000); continue; }
        int64_t wall = p->wall_position + (int64_t)(unsigned)(now_ms() - p->wall_ms) * 1000;
        pthread_mutex_lock(&aq_lock);
        if (!aq_count) { pthread_mutex_unlock(&aq_lock); usleep(5000); continue; }
        int64_t lead = aq_stamp - wall;
        if (lead > 20000) { pthread_mutex_unlock(&aq_lock); usleep(lead > 100000 ? 20000 : 5000); continue; }
        if (lead < -250000) {                /* far behind the picture: skip ahead */
            int64_t skip = av_rescale(-lead, VIDEO_RATE, AV_TIME_BASE);
            aq_advance(skip < (int64_t)aq_count ? (unsigned)skip : aq_count);
            pthread_mutex_unlock(&aq_lock);
            continue;
        }
        unsigned n = aq_count < 1024 ? aq_count : 1024;
        if (n > AQ_RING - aq_head) n = AQ_RING - aq_head;
        memcpy(out, aq_ring + aq_head * 2, n * 4);
        aq_advance(n);
        pthread_mutex_unlock(&aq_lock);
        alsa_write(out, (int)n);             /* blocks while the ALSA buffer is full */
    }
    return NULL;
}

static void aq_start(video_player *player)
{
    aq_player = player;
    aq_quit = 0;
    aq_running = pthread_create(&aq_thread, NULL, aq_main, NULL) == 0;
}

static void aq_stop(void)
{
    aq_quit = 1;
    if (aq_running) pthread_join(aq_thread, NULL);
    aq_running = 0;
}

static void video_reset_audio(void)
{
    aq_clear();
    if (alsa_fd < 0) return;
    ioctl(alsa_fd, SNDRV_PCM_IOCTL_DROP, 0);
    ioctl(alsa_fd, SNDRV_PCM_IOCTL_PREPARE, 0);
}

static void video_controls(video_player *player)
{
    unsigned now = now_ms();
    int key = poll_key();
    static int dbg = -1;
    if (dbg < 0) dbg = getenv("PSP_VIDEO_DEBUG") != NULL;
    if (dbg && key < 0) {
        /* debug: a key code written to /tmp/video_key is a key press */
        FILE *kf = fopen("/tmp/video_key", "r");
        if (kf) {
            if (fscanf(kf, "%d", &key) != 1) key = -1;
            fclose(kf);
            unlink("/tmp/video_key");
        }
    }
    if (dbg) {
        static unsigned last;
        if (key >= 0) fprintf(stderr, "[video] key %d\n", key);
        if (now - last >= 1000) {
            last = now;
            fprintf(stderr, "[video] pos %.2f paused %d picture %d nv %.2f na %.2f\n",
                    player->position / 1e6, vid_paused, player->has_picture,
                    player->next_video / 1e6, player->next_audio / 1e6);
        }
    }
    if (key == 92 || key == 3 || key == 6) video_stop = 1;
    else if (key == 167 || key == 11) {
        vid_paused = !vid_paused;
        player->wall_position = player->position;
        player->wall_ms = now;
        if (alsa_fd >= 0) {                   /* keep the queue: it resumes in sync */
            ioctl(alsa_fd, SNDRV_PCM_IOCTL_DROP, 0);
            ioctl(alsa_fd, SNDRV_PCM_IOCTL_PREPARE, 0);
        }
    } else if (key == 5) {
        vid_osd = !vid_osd;
        vid_osd_until = now + 4000;
        video_refresh(player);
        return;
    } else if (key == 168) {
        vid_aspect = (vid_aspect + 1) % 3;
    } else if (key == 114 || key == 82) alsa_set_vol(vol_level + (key == 114 ? 1 : -1));
    else if (key == 83 || key == 117 || key == 81 || key == 118) {
        int64_t target = player->position + ((key == 83 || key == 117) ? -10 : 10) * AV_TIME_BASE;
        if (target < 0) target = 0;
        if (player->input->duration > AV_TIME_BASE && target > player->input->duration - AV_TIME_BASE)
            target = player->input->duration - AV_TIME_BASE;
        player->seek_request = target;
    }
    if (key >= 0) {
        vid_osd = 1;
        vid_osd_until = now + 4000;
        video_refresh(player);
    } else if (vid_osd && !vid_paused && (int)(now - vid_osd_until) >= 0) {
        vid_osd = 0;
        video_refresh(player);
    }
}

static int video_wait(video_player *player, int64_t timestamp, int audio)
{
    if (!player->clock_set) {
        player->wall_position = timestamp;
        player->wall_ms = now_ms();
        player->clock_set = 1;
    }
    for (;;) {
        video_controls(player);
        if (video_stop || player->seek_request >= 0) return 0;
        int64_t elapsed = (unsigned)(now_ms() - player->wall_ms) * INT64_C(1000);
        int64_t wait = timestamp - player->wall_position - elapsed - (audio ? 40000 : 0);
        if (!vid_paused) {
            if (wait <= 0) return 1;
            if (wait > 2 * AV_TIME_BASE) {
                player->wall_position = timestamp;
                player->wall_ms = now_ms();
                return 1;
            }
        }
        usleep(8000);
    }
}

static void video_draw_av_frame(video_player *player, AVFrame *frame)
{
    if (frame->width < 1 || frame->height < 1 || frame->width > 8192 || frame->height > 8192) return;
    vid_w = frame->width;
    vid_h = frame->height;
    AVRational sar = av_guess_sample_aspect_ratio(player->input,
                                                   player->input->streams[player->video_stream], frame);
    double aspect = (double)vid_w / vid_h;
    if (sar.num > 0 && sar.den > 0) aspect *= av_q2d(sar);

#ifdef PSP_VIDEO_GLES2
    if (vgl.active && vid_w <= vgl.max_texture_size && vid_h <= vgl.max_texture_size) {
        const AVFrame *src = frame;
        int is_yuv420 = (frame->format == AV_PIX_FMT_YUV420P || frame->format == AV_PIX_FMT_YUVJ420P) &&
                        frame->linesize[0] >= vid_w && frame->linesize[1] >= (vid_w + 1) / 2 &&
                        frame->linesize[1] == frame->linesize[2] &&
                        frame->linesize[0] <= vgl.max_texture_size && frame->linesize[1] <= vgl.max_texture_size;
        if (!is_yuv420) {
            int cw = (vid_w + 1) & ~1, ch = (vid_h + 1) & ~1;
            if (!player->yuv_frame) player->yuv_frame = av_frame_alloc();
            if (player->yuv_w != cw || player->yuv_h != ch || !player->yuv_buf) {
                av_free(player->yuv_buf);
                size_t sz = (size_t)cw * (size_t)ch * 3 / 2 + 64;
                player->yuv_buf = (uint8_t *)av_malloc(sz);
                player->yuv_w = cw;
                player->yuv_h = ch;
            }
            if (player->yuv_frame && player->yuv_buf) {
                player->yuv_frame->data[0] = player->yuv_buf;
                player->yuv_frame->data[1] = player->yuv_buf + cw * ch;
                player->yuv_frame->data[2] = player->yuv_buf + cw * ch + (cw / 2) * (ch / 2);
                player->yuv_frame->linesize[0] = cw;
                player->yuv_frame->linesize[1] = cw / 2;
                player->yuv_frame->linesize[2] = cw / 2;
                player->scale = sws_getCachedContext(player->scale, vid_w, vid_h, frame->format,
                                                     cw, ch, AV_PIX_FMT_YUV420P,
                                                     SWS_FAST_BILINEAR, NULL, NULL, NULL);
                if (player->scale && sws_scale(player->scale, (const uint8_t *const *)frame->data,
                                               frame->linesize, 0, vid_h,
                                               player->yuv_frame->data, player->yuv_frame->linesize) > 0) {
                    src = player->yuv_frame;
                    is_yuv420 = 1;
                }
            }
        }
        if (is_yuv420) {
            int cw = (vid_w + 1) / 2, ch = (vid_h + 1) / 2;
            vgl_upload_plane(vgl.tex_y, &vgl.tex_yw, &vgl.tex_yh, src->linesize[0], vid_h, src->data[0]);
            vgl_upload_plane(vgl.tex_u, &vgl.tex_cw, &vgl.tex_ch, src->linesize[1], ch, src->data[1]);
            vgl_upload_plane(vgl.tex_v, &vgl.tex_vw, &vgl.tex_vh, src->linesize[2], ch, src->data[2]);
            vgl_last_u_max_y = (float)vid_w / (float)src->linesize[0];
            vgl_last_u_max_c = (float)cw / (float)src->linesize[1];
            vgl_last_full = (frame->format == AV_PIX_FMT_YUVJ420P || frame->color_range == AVCOL_RANGE_JPEG);
            vgl_last_bt709 = (frame->colorspace == AVCOL_SPC_BT709 ||
                              (frame->colorspace == AVCOL_SPC_UNSPECIFIED && vid_h >= 720));
            vgl_last_aspect = aspect;
            player->has_picture = 1;
            vgl_render_cached();
            return;
        }
    }
    /* Release KMS before presenting a frame through the framebuffer path. */
    vgl_shutdown();
#endif

    int width = LW, height = LH;
    if (vid_aspect == 0) {
        if (aspect > (double)LW / LH) height = (int)(LW / aspect);
        else width = (int)(LH * aspect);
    }
    if (width < 2 || height < 2) return;
    int x = (LW - width) / 2, y = (LH - height) / 2;
    if (x || y) memset(video_picture, 0, sizeof(video_picture));
    player->scale = sws_getCachedContext(player->scale, vid_w, vid_h, frame->format,
                                         width, height, AV_PIX_FMT_RGB565LE,
                                         SWS_FAST_BILINEAR, NULL, NULL, NULL);
    if (!player->scale) return;
    uint8_t *output[4] = { (uint8_t *)&video_picture[y * LW + x] };
    int strides[4] = { LW * 2 };
    if (sws_scale(player->scale, (const uint8_t *const *)frame->data, frame->linesize,
                  0, vid_h, output, strides) <= 0) return;
    player->has_picture = 1;
    video_refresh(player);
}

static void video_play_audio(video_player *player, AVFrame *frame, int64_t stamp)
{
    if (alsa_fd < 0 || frame->sample_rate <= 0) return;
    if (!player->resample) {
        AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        if (swr_alloc_set_opts2(&player->resample, &stereo, AV_SAMPLE_FMT_S16, VIDEO_RATE,
                                &frame->ch_layout, frame->format, frame->sample_rate, 0, NULL) < 0 ||
            swr_init(player->resample) < 0) {
            swr_free(&player->resample);
            return;
        }
    }
    int samples = swr_get_out_samples(player->resample, frame->nb_samples);
    if (samples <= 0 || samples > VIDEO_RATE) return;
    av_fast_malloc(&player->pcm, &player->pcm_size, samples * 4);
    if (!player->pcm) return;
    int count = swr_convert(player->resample, &player->pcm, samples,
                            (const uint8_t **)frame->extended_data, frame->nb_samples);
    if (count > 0) aq_push(stamp, (const int16_t *)player->pcm, (unsigned)count);
}

/* Wait for a video picture's time and draw it (draw = 0: the previous
 * picture stays on screen, e.g. an MPEG-4 frame the decoder repeats). */
static unsigned video_stat_drawn, video_stat_late, video_stat_resync;

static void video_present(video_player *player, AVFrame *frame, int64_t stamp, int draw)
{
    player->next_video = stamp + player->frame_step;
    if (stamp < player->seek_floor) return;
    if (!video_wait(player, stamp, 0)) return;
    unsigned t_in = now_ms();
    player->position = stamp > 0 ? stamp : 0;
    vid_cur = player->position / (double)AV_TIME_BASE;
    int64_t elapsed = (unsigned)(now_ms() - player->wall_ms) * INT64_C(1000);
    int64_t late = elapsed - (stamp - player->wall_position);
    if (late > 500000) {
        video_stat_resync++;
        player->wall_position = stamp;
        player->wall_ms = now_ms();
        late = 0;
    }
    if (draw && (!player->has_picture || late <= 120000)) {
        video_draw_av_frame(player, frame);
        video_stat_drawn++;
    } else if (draw) {
        video_stat_late++;
    }
    if (getenv("PSP_VIDEO_DEBUG") && now_ms() - t_in > 20) fprintf(stderr, "[video] draw %u ms\n", now_ms() - t_in);
    unsigned now = now_ms();
    if (now - player->checkpoint >= VIDEO_CHECKPOINT_MS) {
        video_save_position(player->resume_path, player->position);
        player->checkpoint = now;
    }
}

static void video_decode_packet(video_player *player, AVCodecContext *context, int stream,
                                const AVPacket *packet, int audio)
{
    if (!context || avcodec_send_packet(context, packet) < 0) return;
    AVRational timebase = player->input->streams[stream]->time_base;
    AVFrame *frame = player->frame;
    while (!video_stop && player->seek_request < 0 && avcodec_receive_frame(context, frame) >= 0) {
        int64_t *next = audio ? &player->next_audio : &player->next_video;
        int64_t stamp = frame->best_effort_timestamp == AV_NOPTS_VALUE ? *next :
                        av_rescale_q(frame->best_effort_timestamp, timebase, AV_TIME_BASE_Q) - player->origin;
        int64_t step = audio && frame->sample_rate > 0 ?
                       av_rescale(frame->nb_samples, AV_TIME_BASE, frame->sample_rate) : player->frame_step;
        *next = stamp + step;
        if (stamp < player->seek_floor) continue;
        if (audio) {                          /* queued: the audio thread times it */
            video_play_audio(player, frame, stamp);
            continue;
        }
        video_present(player, frame, stamp, 1);
    }
}

/* Hardware decoder failed: continue in software from the current position. */
static void video_hw_fallback(video_player *player)
{
    fprintf(stderr, "[video] decoder hardware non disponibile: uso FFmpeg\n");
    vdec_hw_close(&player->hw);
    player->seek_request = player->has_picture ? player->position : player->seek_floor;
}

static void video_hw_pictures(video_player *player, const struct vdec_reply *rep)
{
    const AVCodecParameters *par = player->input->streams[player->video_stream]->codecpar;
    vdec_hw *h = player->hw;
    for (uint32_t i = 0; i < rep->npics && !video_stop && player->seek_request < 0; i++) {
        int64_t stamp = vdec_client_pop_ts(h->c, player->next_video);
        int draw = !(rep->pic[i].flags & VDEC_PIC_REPEAT);
        if (vdec_client_too_many_repeats(h->c, !draw)) {
            fprintf(stderr, "[video] %u immagini ripetute su %u\n", h->c->repeats, h->c->pics);
            video_hw_fallback(player);
            return;
        }
        if (draw) vdec_hw_frame(player->hw, rep, i, player->frame, par);
        /* PSP_VIDEO_DUMP=N: append the first N hardware pictures (I420) to
         * /tmp/hw_dump.yuv and their timestamps to /tmp/hw_dump.txt */
        static int dumped;
        const char *dump = getenv("PSP_VIDEO_DUMP");
        if (draw && dump && dumped < atoi(dump) && stamp >= player->seek_floor) {
            FILE *y = fopen("/tmp/hw_dump.yuv", dumped ? "ab" : "wb"), *t = fopen("/tmp/hw_dump.txt", dumped ? "a" : "w");
            AVFrame *f = player->frame;
            for (int pl = 0; pl < 3 && y; pl++)
                for (int r = 0; r < (pl ? (f->height + 1) / 2 : f->height); r++)
                    fwrite(f->data[pl] + r * f->linesize[pl], 1, pl ? (f->width + 1) / 2 : f->width, y);
            if (t) fprintf(t, "%d %lld %dx%d\n", dumped, (long long)stamp, f->width, f->height);
            if (y) fclose(y);
            if (t) fclose(t);
            dumped++;
        }
        video_present(player, player->frame, stamp, draw);
    }
}

/* Video packet through the MT6592 decoder (packet NULL: end of stream). */
static void video_hw_packet(video_player *player, const AVPacket *packet)
{
    vdec_hw *h = player->hw;
    AVStream *st = player->input->streams[player->video_stream];
    struct vdec_reply rep;
    if (av_bsf_send_packet(h->bsf, (AVPacket *)packet) < 0 && packet) return;
    while (!video_stop && player->hw && player->seek_request < 0) {
        AVPacket *p = h->fpkt;
        if (av_bsf_receive_packet(h->bsf, p) < 0) break;
        int64_t ts = p->pts != AV_NOPTS_VALUE ? p->pts : p->dts;
        int64_t stamp = ts != AV_NOPTS_VALUE ? av_rescale_q(ts, st->time_base, AV_TIME_BASE_Q) - player->origin :
                        h->last_ts != AV_NOPTS_VALUE ? h->last_ts + player->frame_step : player->next_video;
        h->last_ts = stamp;
        uint32_t cmd = VDEC_CMD_DECODE, len;
        vdec_client *c = h->c;
        if (c->need_init) {
            if (!(p->flags & AV_PKT_FLAG_KEY)) { av_packet_unref(p); continue; }
            int has = vdec_client_has_headers(c, p->data, p->size);
            if (has) vdec_client_keep_headers(c, p->data, p->size);
            else if (!c->headers_len) { av_packet_unref(p); video_hw_fallback(player); return; }
            len = vdec_client_put(c, p->data, p->size, 1);
            cmd = VDEC_CMD_INIT;
        } else {
            len = vdec_client_put(c, p->data, p->size, 0);
        }
        int picture = vdec_client_has_picture(c, p->data, p->size);
        av_packet_unref(p);
        if (!len || vdec_client_call(c, cmd, len, &rep)) { video_hw_fallback(player); return; }
        if (picture) vdec_client_push_ts(c, stamp);
        video_hw_pictures(player, &rep);
    }
    if (!packet && player->hw && !player->hw->c->need_init && player->seek_request < 0) {
        /* drain: each FLUSH hands back what the decoder still holds */
        for (int i = 0; i < 32 && player->hw && player->seek_request < 0 && !video_stop; i++) {
            if (vdec_client_call(player->hw->c, VDEC_CMD_FLUSH, 0, &rep) || !rep.npics) break;
            video_hw_pictures(player, &rep);
        }
    }
}

static int video_seek_av(video_player *player, int64_t target)
{
    if (avformat_seek_file(player->input, -1, INT64_MIN, target + player->origin,
                           target + player->origin, 0) < 0) return 0;
    avcodec_flush_buffers(player->video);
    if (player->hw) vdec_hw_reset(player->hw);
    if (player->audio) avcodec_flush_buffers(player->audio);
    swr_free(&player->resample);
    video_reset_audio();
    player->seek_floor = player->next_video = player->next_audio = target;
    player->clock_set = 0;
    return 1;
}

static int video_io_interrupted(void *opaque)
{
    (void)opaque;
    return video_stop != 0;
}

static int run_av_video(const char *path)
{
    struct sigaction action = { .sa_handler = video_request_stop };
    sigemptyset(&action.sa_mask);
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
    video_player player = { .seek_request = -1, .audio_stream = -1 };
    AVDictionary *options = NULL;
    int rc = 1, ended = 0;
#ifdef PSP_VIDEO_GLES2
    vgl_init();
#endif
    player.input = avformat_alloc_context();
    if (!player.input) goto done;
    player.input->interrupt_callback.callback = video_io_interrupted;
    av_dict_set(&options, "protocol_whitelist", "file", 0);
    if (avformat_open_input(&player.input, path, NULL, &options) < 0 ||
        avformat_find_stream_info(player.input, NULL) < 0) goto done;
    player.video_stream = av_find_best_stream(player.input, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
    player.video = video_open_decoder(player.input, player.video_stream);
    player.frame = av_frame_alloc();
    player.packet = av_packet_alloc();
    if (!player.video || !player.frame || !player.packet) goto done;
    player.audio_stream = av_find_best_stream(player.input, AVMEDIA_TYPE_AUDIO,
                                               -1, player.video_stream, NULL, 0);
    player.audio = video_open_decoder(player.input, player.audio_stream);
    player.origin = player.input->start_time == AV_NOPTS_VALUE ? 0 : player.input->start_time;
    AVRational rate = av_guess_frame_rate(player.input, player.input->streams[player.video_stream], NULL);
    player.frame_step = rate.num > 0 && rate.den > 0 ? av_rescale(AV_TIME_BASE, rate.den, rate.num) : 40000;
    vid_dur = player.input->duration > 0 ? player.input->duration / (double)AV_TIME_BASE : 0;
    const char *name = strrchr(path, '/');
    snprintf(vid_title, sizeof(vid_title), "%s", name ? name + 1 : path);
    video_resume_path(path, player.resume_path);
    int64_t saved = video_read_position(player.resume_path);
    if (player.input->duration > 0 && saved >= player.input->duration) saved = 0;
    /* Resume straight from the saved position, like the PSP: no prompt.
     * The OSD below shows where playback restarted; seek back to restart. */
    int64_t begin = saved > 0 ? saved : 0;
    player.hw = vdec_hw_open(player.input->streams[player.video_stream]);
    if (player.audio && alsa_open(VIDEO_RATE) == 0) aq_start(&player);
    if (begin > 0 && !video_seek_av(&player, begin)) begin = 0;
    fprintf(stderr, "Video: %s (%s), ripresa %.2f s\n", player.input->iformat->name,
            player.hw ? "hardware MT6592" : player.video->codec->name, begin / (double)AV_TIME_BASE);
    vid_osd_until = now_ms() + 4000;
    player.checkpoint = now_ms();
    while (!video_stop) {
        video_controls(&player);
        if (player.seek_request >= 0) {
            video_seek_av(&player, player.seek_request);
            player.seek_request = -1;
        }
        if (vid_paused) { usleep(10000); continue; }
        int read_result = av_read_frame(player.input, player.packet);
        if (read_result < 0) {
            if (read_result == AVERROR_EOF) {
                if (player.hw) video_hw_packet(&player, NULL);
                else video_decode_packet(&player, player.video, player.video_stream, NULL, 0);
                video_decode_packet(&player, player.audio, player.audio_stream, NULL, 1);
                if (player.seek_request >= 0 && !video_stop) continue;
                ended = !video_stop;
            }
            break;
        }
        int stream = player.packet->stream_index;
        if (stream == player.video_stream && player.hw)
            video_hw_packet(&player, player.packet);
        else if (stream == player.video_stream)
            video_decode_packet(&player, player.video, stream, player.packet, 0);
        else if (stream == player.audio_stream)
            video_decode_packet(&player, player.audio, stream, player.packet, 1);
        av_packet_unref(player.packet);
    }
    if (ended && player.has_picture && player.resume_path[0]) unlink(player.resume_path);
    else video_save_position(player.resume_path, player.position);
    rc = player.has_picture || video_stop ? 0 : 1;
done:
    if (rc && gpio_base && !video_stop) {
        memset(frame_buf, 0, sizeof(frame_buf));
        draw_text(180, 300, "IMPOSSIBILE RIPRODURRE IL VIDEO", 3, 255, 180, 120, 255);
        draw_text(180, 360, "PREMI O PER TORNARE ALLA XMB", 2, 200, 230, 255, 255);
#ifdef PSP_VIDEO_GLES2
        vgl_present_full_fb();
#else
        blit_fb();
#endif
        while (poll_key() < 0 && !video_stop) usleep(20000);
    }
#ifdef PSP_VIDEO_GLES2
    vgl_shutdown();
#endif
    if (getenv("PSP_VIDEO_DEBUG"))
        fprintf(stderr, "[video] pictures drawn %u, dropped late %u, clock resyncs %u\n",
                video_stat_drawn, video_stat_late, video_stat_resync);
    vdec_hw_close(&player.hw);
    av_dict_free(&options);
    avcodec_free_context(&player.video);
    avcodec_free_context(&player.audio);
    avformat_close_input(&player.input);
    av_frame_free(&player.frame);
    av_frame_free(&player.yuv_frame);
    av_free(player.yuv_buf);
    av_packet_free(&player.packet);
    sws_freeContext(player.scale);
    swr_free(&player.resample);
    av_free(player.pcm);
    aq_stop();
    if (alsa_fd >= 0) { close(alsa_fd); alsa_fd = -1; }
    return rc;
}
#endif
