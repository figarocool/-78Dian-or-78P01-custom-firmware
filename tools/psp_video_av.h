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
    AVFrame *frame;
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
        context->thread_count = parameters->codec_type == AVMEDIA_TYPE_VIDEO ? 4 : 1;
        if (avcodec_open2(context, codec, NULL) >= 0) return context;
    }
    avcodec_free_context(&context);
    return NULL;
}

static void video_refresh(video_player *player)
{
    if (!player->has_picture) return;
    memcpy(frame_buf, video_picture, sizeof(frame_buf));
    vid_draw_frame_and_osd(NULL);
}

static void video_reset_audio(void)
{
    if (alsa_fd < 0) return;
    ioctl(alsa_fd, SNDRV_PCM_IOCTL_DROP, 0);
    ioctl(alsa_fd, SNDRV_PCM_IOCTL_PREPARE, 0);
}

static void video_controls(video_player *player)
{
    unsigned now = now_ms();
    int key = poll_key();
    if (key == 92 || key == 3 || key == 6) video_stop = 1;
    else if (key == 167 || key == 11) {
        vid_paused = !vid_paused;
        player->wall_position = player->position;
        player->wall_ms = now;
        video_reset_audio();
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
    int width = LW, height = LH;
    AVRational sar = av_guess_sample_aspect_ratio(player->input,
                                                   player->input->streams[player->video_stream], frame);
    double aspect = (double)vid_w / vid_h;
    if (sar.num > 0 && sar.den > 0) aspect *= av_q2d(sar);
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

static void video_play_audio(video_player *player, AVFrame *frame)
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
    if (count > 0) alsa_write((const int16_t *)player->pcm, count);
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
        if (stamp < player->seek_floor || !video_wait(player, stamp, audio)) continue;
        if (audio) video_play_audio(player, frame);
        else {
            player->position = stamp > 0 ? stamp : 0;
            vid_cur = player->position / (double)AV_TIME_BASE;
            int64_t elapsed = (unsigned)(now_ms() - player->wall_ms) * INT64_C(1000);
            int64_t late = elapsed - (stamp - player->wall_position);
            if (late > 500000) {
                player->wall_position = stamp;
                player->wall_ms = now_ms();
                late = 0;
            }
            if (!player->has_picture || late <= 120000) video_draw_av_frame(player, frame);
        }
        unsigned now = now_ms();
        if (now - player->checkpoint >= VIDEO_CHECKPOINT_MS) {
            video_save_position(player->resume_path, player->position);
            player->checkpoint = now;
        }
    }
}

static int video_seek_av(video_player *player, int64_t target)
{
    if (avformat_seek_file(player->input, -1, INT64_MIN, target + player->origin,
                           target + player->origin, 0) < 0) return 0;
    avcodec_flush_buffers(player->video);
    if (player->audio) avcodec_flush_buffers(player->audio);
    swr_free(&player->resample);
    video_reset_audio();
    player->seek_floor = player->next_video = player->next_audio = target;
    player->clock_set = 0;
    return 1;
}

static int64_t video_resume_dialog(int64_t saved)
{
    if (saved <= 0 || !gpio_base) return saved;
    int resume = 1;
    for (;;) {
        memset(frame_buf, 0, sizeof(frame_buf));
        char when[16], message[80];
        fmt_time(when, (int)(saved / AV_TIME_BASE));
        snprintf(message, sizeof(message), "RIPRENDERE IL VIDEO DA %s?", when);
        draw_text(300, 290, message, 3, 255, 255, 255, 255);
        draw_text(350, 370, "RIPRENDI", 3, resume ? 110 : 220, resume ? 230 : 220, 255, 255);
        draw_text(690, 370, "DALL'INIZIO", 3, !resume ? 110 : 220, !resume ? 230 : 220, 255, 255);
        draw_text(450, 440, "X CONFERMA   O ESCI", 2, 200, 230, 255, 255);
        blit_fb();
        int key = -1;
        while (key < 0 && !video_stop) { key = poll_key(); usleep(16000); }
        if (video_stop || key == 92 || key == 3) return -1;
        if (key == 83 || key == 81) resume = key == 83;
        if (key == 167 || key == 11) return resume ? saved : 0;
    }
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
    int64_t begin = video_resume_dialog(saved);
    if (begin < 0) { rc = 0; goto done; }
    if (player.audio) alsa_open(VIDEO_RATE);
    if (begin > 0 && !video_seek_av(&player, begin)) begin = 0;
    fprintf(stderr, "Video: %s (%s), ripresa %.2f s\n", player.input->iformat->name,
            player.video->codec->name, begin / (double)AV_TIME_BASE);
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
                video_decode_packet(&player, player.video, player.video_stream, NULL, 0);
                video_decode_packet(&player, player.audio, player.audio_stream, NULL, 1);
                if (player.seek_request >= 0 && !video_stop) continue;
                ended = !video_stop;
            }
            break;
        }
        int stream = player.packet->stream_index;
        if (stream == player.video_stream)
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
        blit_fb();
        while (poll_key() < 0 && !video_stop) usleep(20000);
    }
    av_dict_free(&options);
    avcodec_free_context(&player.video);
    avcodec_free_context(&player.audio);
    avformat_close_input(&player.input);
    av_frame_free(&player.frame);
    av_packet_free(&player.packet);
    sws_freeContext(player.scale);
    swr_free(&player.resample);
    av_free(player.pcm);
    if (alsa_fd >= 0) { close(alsa_fd); alsa_fd = -1; }
    return rc;
}
#endif
