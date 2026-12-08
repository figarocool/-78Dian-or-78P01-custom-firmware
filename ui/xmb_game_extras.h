/* PSP-style extras of the selected game in the XMB list: after a short pause
 * on a game its ICON1.PMF plays as an animated icon and its SND0.AT3 plays as
 * looped background music, like on the PSP. The two files are copied out of
 * the ISO/CSO/EBOOT.PBP into /tmp and decoded by /system/bin/psp_audio
 * --xmb-assets (ffmpeg) in a child process, so the menu never waits.
 *
 * Included from xmb_fb.c after psp_game_meta.h and psp_gameboot.h. */
#ifndef XMB_GAME_EXTRAS_H
#define XMB_GAME_EXTRAS_H

#define XGE_DELAY_MS 700
#define XGE_ICON1 "/tmp/xge-icon1.pmf"
#define XGE_SND0  "/tmp/xge-snd0.at3"
#define XGE_ICON  "/tmp/xge.icon"
#define XGE_PCM   "/tmp/xge.pcm"

enum { XGE_WAIT, XGE_DECODING, XGE_READY, XGE_NONE };
static char xge_path[128];
static int xge_state = XGE_NONE;
static unsigned xge_since, xge_retry;
static long xge_pid;
static const uint8_t *xge_icon_map;
static unsigned xge_icon_bytes, xge_icon_frames, xge_icon_fps, xge_icon_t0;

static void xge_unmap_icon(void) {
    if (xge_icon_map) sc3(91, (long)xge_icon_map, xge_icon_bytes, 0);
    xge_icon_map = 0;
}

static void xge_stop(void) {
    if (xge_pid > 0) {
        int st = 0;
        sc3(37, xge_pid, 9 /* SIGKILL */, 0);
        sc4(114, xge_pid, (long)&st, 0, 0);
    }
    xge_pid = 0;
    xge_unmap_icon();
    bgm_stop();
    static const char *const files[] = { XGE_ICON1, XGE_SND0, XGE_ICON, XGE_PCM,
                                         XGE_ICON ".part", XGE_PCM ".part" };
    if (xge_path[0])
        for (unsigned i = 0; i < sizeof(files) / sizeof(files[0]); i++) sc1(10, (long)files[i]);
    xge_path[0] = 0;
    xge_state = XGE_NONE;
}

static void xge_map_icon(void) {
    if (xge_icon_map) return;
    int fd = (int)sc3(5, (long)XGE_ICON, 0, 0);
    if (fd < 0) return;
    long size = sc3(19, fd, 0, 2);
    long addr = size > 20 ? sc6(192, 0, size, 1, 2, fd, 0) : -1;
    sc1(6, fd);
    if (addr < 0 && addr >= -4095) return;
    const uint32_t *h = (const uint32_t *)addr;
    unsigned fb = PGM_ICON_MAX_W * PGM_ICON_MAX_H * 2;
    if (h[0] != 0x4e434958u || h[1] != PGM_ICON_MAX_W || h[2] != PGM_ICON_MAX_H || !h[4] ||
        20u + h[4] * fb > (unsigned)size) {
        sc3(91, addr, size, 0);
        return;
    }
    xge_icon_map = (const uint8_t *)addr;
    xge_icon_bytes = (unsigned)size;
    xge_icon_frames = h[4];
    xge_icon_fps = h[3] ? h[3] : 29970;
    xge_icon_t0 = now_ms();
}

/* PSP games only: PS1 discs and PBPX packages have no such files. */
static int xge_candidate(const char *path) {
    return p_strend_ci(path, ".iso") || p_strend_ci(path, ".cso") || p_strend_ci(path, ".pbp");
}

/* Every main-loop pass: the game under the cursor, or 0 when none is shown. */
static void xge_tick(const char *path) {
    if (!path) { if (xge_path[0]) xge_stop(); return; }
    unsigned now = now_ms();
    if (!p_str_eq(path, xge_path)) {
        xge_stop();
        int k = 0; while (path[k] && k < 127) { xge_path[k] = path[k]; k++; }
        xge_path[k] = 0;
        xge_since = now;
        xge_state = xge_candidate(path) ? XGE_WAIT : XGE_NONE;
        return;
    }
    if (xge_state == XGE_WAIT && now - xge_since >= XGE_DELAY_MS) {
        int icon = pgm_extract_asset(path, "ICON1.PMF", XGE_ICON1);
        int snd = pgm_extract_asset(path, "SND0.AT3", XGE_SND0);
        xge_state = XGE_NONE;
        if (!icon && !snd) return;
        long pid = sc1(2, 0);
        if (pid == 0) {
            const char *argv[] = { "/system/bin/psp_audio", "--xmb-assets",
                                   icon ? XGE_ICON1 : "-", snd ? XGE_SND0 : "-",
                                   XGE_ICON, XGE_PCM, (const char *)0 };
            const char *envp[] = { "LD_LIBRARY_PATH=/system/lib", (const char *)0 };
            sc3(11, (long)argv[0], (long)argv, (long)envp);
            sc1(248, 127);
        }
        if (pid > 0) { xge_pid = pid; xge_state = XGE_DECODING; }
        return;
    }
    if (xge_state == XGE_DECODING) {
        xge_map_icon(); /* the icon file appears before the music is done */
        int st = 0;
        if (sc4(114, xge_pid, (long)&st, 1 /* WNOHANG */, 0) == xge_pid) {
            xge_pid = 0;
            xge_map_icon();
            if (!music_bg_pid) bgm_play(XGE_PCM);   /* the user's music wins */
            xge_state = XGE_READY;
            xge_retry = now;
        }
        return;
    }
    /* Back from a game or a player (they take the audio device): restart. */
    if (xge_state == XGE_READY && !bgm_map && !music_bg_pid && now - xge_retry >= 2000) {
        xge_retry = now;
        if (sc3(33, (long)XGE_PCM, 0, 0) == 0) bgm_play(XGE_PCM);
    }
}

/* Draws the current animation frame scaled to w x h; 0 when there is none. */
static int xge_draw_icon(uint16_t *dst, int dx, int dy, int dw, int dh) {
    if (!xge_icon_map || dw <= 0 || dh <= 0) return 0;
    /* 32-bit only (no 64-bit division in this freestanding build) */
    unsigned dur_us = 1000000000u / xge_icon_fps;             /* fps is x1000 */
    unsigned period_ms = xge_icon_frames * (dur_us / 10) / 100;
    if (!period_ms) period_ms = 1;
    unsigned frame = ((now_ms() - xge_icon_t0) % period_ms) * 1000u / dur_us;
    if (frame >= xge_icon_frames) frame = xge_icon_frames - 1;
    const uint16_t *px = (const uint16_t *)(xge_icon_map + 20) + (size_t)frame * PGM_ICON_MAX_W * PGM_ICON_MAX_H;
    for (int y = 0; y < dh; y++) {
        const uint16_t *row = px + (y * PGM_ICON_MAX_H / dh) * PGM_ICON_MAX_W;
        for (int x = 0; x < dw; x++) putpx_mode(dst, dx + x, dy + y, row[x * PGM_ICON_MAX_W / dw], is_portrait);
    }
    return 1;
}

#endif
