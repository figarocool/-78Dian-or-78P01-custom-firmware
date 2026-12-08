#ifndef PSP_AUDIO_AV_H
#define PSP_AUDIO_AV_H

#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswresample/swresample.h>
#include <fluidsynth.h>

#define PSP_AUDIO_RATE 44100
#define PSP_AUDIO_CHUNK 1024

static char audio_album_dir[512];
static char audio_cover_path[640];
static unsigned char *audio_cover_rgb;
static int audio_cover_w, audio_cover_h;

static int audio_natural_cmp(const char *a, const char *b)
{
    while (*a && *b) {
        if (*a >= '0' && *a <= '9' && *b >= '0' && *b <= '9') {
            unsigned long av = 0, bv = 0;
            while (*a == '0') ++a;
            while (*b == '0') ++b;
            while (*a >= '0' && *a <= '9') { av = av * 10 + (unsigned)(*a++ - '0'); }
            while (*b >= '0' && *b <= '9') { bv = bv * 10 + (unsigned)(*b++ - '0'); }
            if (av != bv) return av < bv ? -1 : 1;
            continue;
        }
        int ac = (unsigned char)*a++, bc = (unsigned char)*b++;
        if (ac >= 'A' && ac <= 'Z') ac += 32;
        if (bc >= 'A' && bc <= 'Z') bc += 32;
        if (ac != bc) return ac < bc ? -1 : 1;
    }
    return *a ? 1 : (*b ? -1 : 0);
}

static void audio_cover_draw(void)
{
    if (!audio_cover_rgb) {
        static const char *const names[] = { "cover.jpg", "Cover.jpg", "folder.jpg", "front.jpg", "cover.png" };
        for (unsigned i = 0; i < sizeof(names)/sizeof(names[0]); ++i) {
            snprintf(audio_cover_path, sizeof(audio_cover_path), "%s/%s", audio_album_dir, names[i]);
            audio_cover_rgb = stbi_load(audio_cover_path, &audio_cover_w, &audio_cover_h, NULL, 3);
            if (audio_cover_rgb && audio_cover_w > 0 && audio_cover_h > 0) break;
            if (audio_cover_rgb) stbi_image_free(audio_cover_rgb);
            audio_cover_rgb = NULL;
        }
    }
    if (!audio_cover_rgb || audio_cover_w <= 0 || audio_cover_h <= 0) return;
    const int size = 190, x0 = LW - 250, y0 = 165;
    fill_rect(x0 - 4, y0 - 4, size + 8, size + 8, 205, 220, 235, 230);
    for (int y = 0; y < size; ++y) {
        int sy = y * audio_cover_h / size;
        for (int x = 0; x < size; ++x) {
            int sx = x * audio_cover_w / size;
            const unsigned char *p = audio_cover_rgb + ((size_t)sy * audio_cover_w + sx) * 3;
            frame_buf[(y0 + y) * LW + x0 + x] = rgb565(p[0], p[1], p[2]);
        }
    }
}

static int audio_ext(const char *name)
{
    static const char *const exts[] = {
        ".mp3", ".wav", ".flac", ".ogg", ".oga", ".opus", ".aac", ".m4a", ".m4b",
        ".wma", ".aif", ".aiff", ".ape", ".wv", ".tta", ".caf", ".au", ".ac3", ".dts",
        ".mp2", ".mpc", ".amr", ".3ga", ".mka", ".spx", ".ra", ".mid", ".midi", ".kar", ".rmi"
    };
    for (size_t i = 0; i < sizeof(exts) / sizeof(exts[0]); ++i)
        if (has_ext_ci(name, exts[i])) return 1;
    return 0;
}

static int audio_is_midi(const char *name)
{
    return has_ext_ci(name, ".mid") || has_ext_ci(name, ".midi") ||
           has_ext_ci(name, ".kar") || has_ext_ci(name, ".rmi");
}

static void audio_screen(const char *title, const char *codec, int paused, int seconds, int total)
{
    fill_rect(0, 0, LW, LH, 8, 18, 38, 255);
    fill_rect(0, 0, LW, 90, 15, 42, 78, 255);
    draw_text(40, 22, "PSP MUSIC PLAYER", 3, 255, 255, 255, 255);
    draw_text(40, 64, title, 2, 145, 220, 255, 255);
    draw_text(80, 260, codec, 3, 230, 240, 255, 255);
    audio_cover_draw();
    fill_rect(80, 390, LW - 160, 16, 32, 54, 80, 255);
    if (total > 0) fill_rect(80, 390, (LW - 160) * seconds / total, 16, 80, 215, 255, 255);
    char timer[64];
    snprintf(timer, sizeof(timer), "%02d:%02d / %02d:%02d  %s",
             seconds / 60, seconds % 60, total / 60, total % 60, paused ? "PAUSA" : "PLAY");
    draw_text(80, 430, timer, 2, 240, 248, 255, 255);
    draw_text(40, 650, "X: PAUSA   L/R: TRACCIA   SX/DX: CERCA   SU/GIU: VOLUME   O: ESCI", 2, 180, 220, 255, 255);
    blit_fb();
}

static int audio_music_midi(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) || ftell(f) <= 0) { fclose(f); return -1; }
    long length = ftell(f);
    if (length > 32 * 1024 * 1024 || fseek(f, 0, SEEK_SET)) { fclose(f); return -1; }
    uint8_t *data = malloc((size_t)length);
    if (!data || fread(data, 1, (size_t)length, f) != (size_t)length) { free(data); fclose(f); return -1; }
    fclose(f);
    const uint8_t *midi = data;
    size_t midi_size = (size_t)length;
    if (has_ext_ci(path, ".rmi")) {
        midi = NULL;
        for (size_t i = 12; i + 8 <= midi_size;) {
            uint32_t n = (uint32_t)data[i+4] | ((uint32_t)data[i+5] << 8) |
                         ((uint32_t)data[i+6] << 16) | ((uint32_t)data[i+7] << 24);
            if (n > midi_size - i - 8) break;
            if (!memcmp(data + i, "data", 4) && n >= 14 && !memcmp(data + i + 8, "MThd", 4)) {
                midi = data + i + 8; midi_size = n; break;
            }
            i += 8 + n + (n & 1u);
        }
        if (!midi) { free(data); return -1; }
    }

    fluid_settings_t *settings = new_fluid_settings();
    if (!settings) { free(data); return -1; }
    fluid_settings_setnum(settings, "synth.sample-rate", PSP_AUDIO_RATE);
    fluid_settings_setnum(settings, "synth.gain", 0.7);
    fluid_settings_setint(settings, "synth.reverb.active", 0);
    fluid_settings_setint(settings, "synth.chorus.active", 0);
    fluid_settings_setint(settings, "synth.threadsafe-api", 0);
    fluid_synth_t *synth = new_fluid_synth(settings);
    fluid_player_t *player = synth ? new_fluid_player(synth) : NULL;
    int sfid = -1;
    if (synth) {
        sfid = fluid_synth_sfload(synth, "/system/share/sounds/TimGM6mb.sf2", 1);
        if (sfid < 0) sfid = fluid_synth_sfload(synth, "/usr/share/soundfonts/TimGM6mb.sf2", 1);
    }
    int ok = player && sfid >= 0 && fluid_player_add_mem(player, midi, midi_size) == FLUID_OK &&
             alsa_open(PSP_AUDIO_RATE) == 0 && fluid_player_play(player) == FLUID_OK;
    free(data);
    if (!ok) {
        if (player) delete_fluid_player(player);
        if (synth) delete_fluid_synth(synth);
        delete_fluid_settings(settings);
        return -1;
    }
    const char *base = strrchr(path, '/');
    unsigned last_draw = 0;
    int paused = 0;
    int result = 2;
    int16_t left[PSP_AUDIO_CHUNK], right[PSP_AUDIO_CHUNK], pcm[PSP_AUDIO_CHUNK * 2];
    unsigned start_wait = now_ms();
    while (fluid_player_get_status(player) == FLUID_PLAYER_READY && now_ms() - start_wait < 1000)
        usleep(1000);
    media_bg_ok = 1;
    media_set_track(path);
    while (fluid_player_get_status(player) == FLUID_PLAYER_PLAYING) {
        media_paused_now = paused;
        int key = poll_key();
        if (key == 92 || key == 3 || key == 6) break;
        if (key == 167 || key == 11) paused = !paused;
        else if (key == 114) alsa_set_vol(vol_level + 1);
        else if (key == 82) alsa_set_vol(vol_level - 1);
        else if (key == 117 || key == 118) { result = key == 117 ? -1 : 1; break; }
        if (paused) { usleep(25000); continue; }
        if (fluid_synth_write_s16(synth, PSP_AUDIO_CHUNK, left, 0, 1, right, 0, 1) != FLUID_OK) break;
        for (int i = 0; i < PSP_AUDIO_CHUNK; ++i) { pcm[i*2] = left[i]; pcm[i*2+1] = right[i]; }
        alsa_write(pcm, PSP_AUDIO_CHUNK);
        if (!media_bg && now_ms() - last_draw > 250) {
            audio_screen(base ? base + 1 : path, "MIDI / SOUNDFONT GM", paused, 0, 0);
            last_draw = now_ms();
        }
    }
    fluid_player_stop(player);
    fluid_player_join(player);
    delete_fluid_player(player);
    delete_fluid_synth(synth);
    delete_fluid_settings(settings);
    if (alsa_fd >= 0) { close(alsa_fd); alsa_fd = -1; }
    return result;
}

static int audio_music_file(const char *path)
{
    if (audio_is_midi(path)) {
        int rc = audio_music_midi(path);
        return rc == -1 ? -2 : rc;
    }
    AVFormatContext *input = NULL;
    AVCodecContext *decoder = NULL;
    AVPacket *packet = NULL;
    AVFrame *frame = NULL;
    SwrContext *resample = NULL;
    uint8_t *pcm = NULL;
    int rc = -2, paused = 0, stream = -1, seconds = 0, total = 0;
    unsigned pcm_size = 0;
    if (avformat_open_input(&input, path, NULL, NULL) < 0 || avformat_find_stream_info(input, NULL) < 0) goto done;
    stream = av_find_best_stream(input, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
    if (stream < 0) goto done;
    const AVCodec *codec = avcodec_find_decoder(input->streams[stream]->codecpar->codec_id);
    decoder = codec ? avcodec_alloc_context3(codec) : NULL;
    if (!decoder || avcodec_parameters_to_context(decoder, input->streams[stream]->codecpar) < 0 ||
        avcodec_open2(decoder, codec, NULL) < 0) goto done;
    AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
    if (swr_alloc_set_opts2(&resample, &stereo, AV_SAMPLE_FMT_S16, PSP_AUDIO_RATE,
                            &decoder->ch_layout, decoder->sample_fmt, decoder->sample_rate, 0, NULL) < 0 ||
        swr_init(resample) < 0) goto done;
    packet = av_packet_alloc(); frame = av_frame_alloc();
    if (!packet || !frame || alsa_open(PSP_AUDIO_RATE) < 0) goto done;
    if (input->duration > 0) total = (int)(input->duration / AV_TIME_BASE);
    const char *base = strrchr(path, '/');
    unsigned last_draw = 0;
    media_bg_ok = 1;
    media_set_track(path);
    for (;;) {
        media_paused_now = paused;
        int key = poll_key();
        if (key == 92 || key == 3 || key == 6) { rc = 0; break; }
        if (key == 167 || key == 11) paused = !paused;
        else if (key == 114) alsa_set_vol(vol_level + 1);
        else if (key == 82) alsa_set_vol(vol_level - 1);
        else if (key == 117 || key == 118) { rc = key == 117 ? -1 : 1; break; }
        else if (key == 83 || key == 81) {
            int target = seconds + (key == 81 ? 10 : -10);
            if (target < 0) target = 0;
            if (av_seek_frame(input, stream, av_rescale_q(target, (AVRational){1,1}, input->streams[stream]->time_base), AVSEEK_FLAG_BACKWARD) >= 0) {
                avcodec_flush_buffers(decoder); swr_close(resample); swr_init(resample); seconds = target;
                if (alsa_fd >= 0) ioctl(alsa_fd, SNDRV_PCM_IOCTL_PREPARE, 0);
            }
        }
        if (paused) { if (!media_bg) audio_screen(base ? base + 1 : path, codec->name, paused, seconds, total); usleep(25000); continue; }
        if (av_read_frame(input, packet) < 0) { rc = 2; break; }
        if (packet->stream_index == stream && avcodec_send_packet(decoder, packet) >= 0) {
            while (avcodec_receive_frame(decoder, frame) >= 0) {
                int capacity = swr_get_out_samples(resample, frame->nb_samples);
                if (capacity > 0 && capacity <= PSP_AUDIO_RATE) {
                    av_fast_malloc(&pcm, &pcm_size, (size_t)capacity * 4);
                    if (!pcm) { av_frame_unref(frame); continue; }
                    uint8_t *out[] = { pcm };
                    int count = swr_convert(resample, out, capacity,
                                            (const uint8_t **)frame->extended_data, frame->nb_samples);
                    if (count > 0) {
                        for (int pos = 0; pos < count; pos += PSP_AUDIO_CHUNK)
                            alsa_write((int16_t *)pcm + pos * 2,
                                       (count - pos < PSP_AUDIO_CHUNK) ? count - pos : PSP_AUDIO_CHUNK);
                    }
                }
                if (frame->best_effort_timestamp != AV_NOPTS_VALUE)
                    seconds = (int)av_rescale_q(frame->best_effort_timestamp,
                        input->streams[stream]->time_base, (AVRational){1,1});
                av_frame_unref(frame);
            }
        }
        av_packet_unref(packet);
        if (!media_bg && now_ms() - last_draw > 250) {
            audio_screen(base ? base + 1 : path, codec->name, paused, seconds, total);
            last_draw = now_ms();
        }
    }
done:
    if (alsa_fd >= 0) { close(alsa_fd); alsa_fd = -1; }
    av_free(pcm); swr_free(&resample); av_frame_free(&frame); av_packet_free(&packet);
    avcodec_free_context(&decoder); avformat_close_input(&input);
    return rc;
}

static int run_av_music_player(const char *start_path)
{
    char dir[512];
    snprintf(dir, sizeof(dir), "%s", start_path);
    char *slash = strrchr(dir, '/');
    if (slash) *slash = 0; else snprintf(dir, sizeof(dir), ".");
    snprintf(audio_album_dir, sizeof(audio_album_dir), "%s", dir);
    if (audio_cover_rgb) { stbi_image_free(audio_cover_rgb); audio_cover_rgb = NULL; }
    audio_cover_w = audio_cover_h = 0;
    char playlist[64][512]; int count = 0, selected = 0;
    DIR *d = opendir(dir); struct dirent *entry;
    if (d) while (count < 64 && (entry = readdir(d))) {
        if (!audio_ext(entry->d_name)) continue;
        snprintf(playlist[count], sizeof(playlist[count]), "%s/%s", dir, entry->d_name);
        if (!strcmp(playlist[count], start_path)) selected = count;
        ++count;
    }
    if (d) closedir(d);
    for (int i = 1; i < count; ++i) {
        char item[512]; snprintf(item, sizeof(item), "%s", playlist[i]);
        int j = i;
        while (j > 0 && audio_natural_cmp(strrchr(playlist[j-1], '/') ? strrchr(playlist[j-1], '/') + 1 : playlist[j-1],
                                          strrchr(item, '/') ? strrchr(item, '/') + 1 : item) > 0) {
            snprintf(playlist[j], sizeof(playlist[j]), "%s", playlist[j-1]); --j;
        }
        snprintf(playlist[j], sizeof(playlist[j]), "%s", item);
    }
    selected = 0;
    for (int i = 0; i < count; ++i) if (!strcmp(playlist[i], start_path)) { selected = i; break; }
    if (!count) { snprintf(playlist[0], sizeof(playlist[0]), "%s", start_path); count = 1; }
    for (unsigned attempts = 0; attempts < (unsigned)count; ++attempts) {
        int rc = audio_music_file(playlist[selected]);
        if (rc == -2) {
            if (media_bg) return 1;      /* nobody sees the error: just stop */
            media_bg_ok = 0;
            memset(frame_buf, 0, sizeof(frame_buf));
            draw_text(100, 300, "FORMATO AUDIO NON SUPPORTATO", 3, 255, 180, 120, 255);
            draw_text(100, 360, "VERIFICA CODEC O FILE MIDI", 2, 200, 230, 255, 255);
            draw_text(100, 420, "PREMI O PER TORNARE", 2, 200, 230, 255, 255);
            blit_fb(); while (poll_key() < 0) usleep(20000); return 1;
        }
        if (rc == -1) selected = (selected + count - 1) % count;
        else if (rc > 0) selected = (selected + 1) % count;
        else break;
    }
    return 0;
}

#endif
