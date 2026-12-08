#ifndef PSP_VIDEO_GL_H
#define PSP_VIDEO_GL_H

/*
 * psp_video_gl.h - Hardware-accelerated OpenGL ES 2.0 YUV420P video renderer
 * on Mali-450 MP4 (Mesa lima + simpledrm KMS via SDL2).
 *
 * Offloads YUV->RGB color conversion (BT.601 / BT.709 / full-range), bilinear
 * scaling, aspect-ratio fitting/zoom, 90-degree panel rotation, and OSD
 * compositing to the Mali-450 GPU, leaving all 8 Cortex-A7 NEON cores for
 * FFmpeg multi-threaded bitstream decoding. Falls back to /dev/fb0 if KMS/GL
 * is unavailable.
 */

#include <SDL.h>
#include <GLES2/gl2.h>

static struct {
    int active;
    SDL_Window *win;
    SDL_GLContext ctx;
    GLuint yuv_prog;
    GLint yuv_a_lpos, yuv_a_uv;
    GLint yuv_u_y, yuv_u_u, yuv_u_v, yuv_u_full, yuv_u_bt709, yuv_u_cscale;
    GLuint tex_y, tex_u, tex_v;
    int tex_yw, tex_yh, tex_cw, tex_ch, tex_vw, tex_vh;
    GLint max_texture_size;

    GLuint rgb_prog;
    GLint rgb_a_lpos, rgb_a_uv, rgb_u_tex, rgb_u_alpha;
    GLuint tex_osd_top, tex_osd_bot, tex_full;
} vgl;

static GLuint vgl_compile(GLenum type, const char *src)
{
    GLuint sh = glCreateShader(type);
    if (!sh) return 0;
    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[256];
        glGetShaderInfoLog(sh, sizeof(log), NULL, log);
        fprintf(stderr, "[psp_video_gl] shader error: %s\n", log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

static GLuint vgl_link(const char *vs_src, const char *fs_src)
{
    GLuint vs = vgl_compile(GL_VERTEX_SHADER, vs_src);
    GLuint fs = vgl_compile(GL_FRAGMENT_SHADER, fs_src);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

static GLuint vgl_make_tex(GLint filter)
{
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

static int vgl_init(void)
{
    if (getenv("PSP_VIDEO_SW")) return 0;
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "[psp_video_gl] SDL_Init failed: %s (using SW fallback)\n", SDL_GetError());
        return 0;
    }
    SDL_ShowCursor(SDL_DISABLE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);

    vgl.win = SDL_CreateWindow("PSP Video", 0, 0, PW, PH,
                               SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN);
    if (!vgl.win) {
        fprintf(stderr, "[psp_video_gl] SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 0;
    }
    vgl.ctx = SDL_GL_CreateContext(vgl.win);
    if (!vgl.ctx) {
        fprintf(stderr, "[psp_video_gl] SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(vgl.win);
        vgl.win = NULL;
        SDL_Quit();
        return 0;
    }
    SDL_GL_SetSwapInterval(1);

    /* Landscape [0..1]x[0..1] -> 90° CW rotated onto 720x1280 portrait panel */
    static const char *vs_rot =
        "attribute vec2 a_lpos;\n"
        "attribute vec2 a_uv;\n"
        "varying vec2 v_uv;\n"
        "void main() {\n"
        "  gl_Position = vec4(1.0 - 2.0 * a_lpos.y, 1.0 - 2.0 * a_lpos.x, 0.0, 1.0);\n"
        "  v_uv = a_uv;\n"
        "}\n";

    static const char *fs_yuv =
        "precision mediump float;\n"
        "varying vec2 v_uv;\n"
        "uniform sampler2D u_y;\n"
        "uniform sampler2D u_u;\n"
        "uniform sampler2D u_v;\n"
        "uniform float u_full;\n"
        "uniform float u_bt709;\n"
        "uniform float u_cscale;\n"
        "void main() {\n"
        "  vec2 cuv = vec2(v_uv.x * u_cscale, v_uv.y);\n"
        "  float y = texture2D(u_y, v_uv).r;\n"
        "  float u = texture2D(u_u, cuv).r - 0.5;\n"
        "  float v = texture2D(u_v, cuv).r - 0.5;\n"
        "  y = mix((y - 0.062745) * 1.164384, y, u_full);\n"
        "  u *= mix(1.0, 0.878431, u_full); v *= mix(1.0, 0.878431, u_full);\n"
        "  vec3 rgb601 = vec3(y + 1.596027 * v, y - 0.391762 * u - 0.812968 * v, y + 2.017232 * u);\n"
        "  vec3 rgb709 = vec3(y + 1.792741 * v, y - 0.213249 * u - 0.532909 * v, y + 2.112402 * u);\n"
        "  gl_FragColor = vec4(clamp(mix(rgb601, rgb709, u_bt709), 0.0, 1.0), 1.0);\n"
        "}\n";

    static const char *fs_rgb =
        "precision mediump float;\n"
        "varying vec2 v_uv;\n"
        "uniform sampler2D u_tex;\n"
        "uniform float u_alpha;\n"
        "void main() {\n"
        "  gl_FragColor = vec4(texture2D(u_tex, v_uv).rgb, u_alpha);\n"
        "}\n";

    vgl.yuv_prog = vgl_link(vs_rot, fs_yuv);
    vgl.rgb_prog = vgl_link(vs_rot, fs_rgb);
    if (!vgl.yuv_prog || !vgl.rgb_prog) {
        if (vgl.yuv_prog) glDeleteProgram(vgl.yuv_prog);
        if (vgl.rgb_prog) glDeleteProgram(vgl.rgb_prog);
        SDL_GL_DeleteContext(vgl.ctx);
        SDL_DestroyWindow(vgl.win);
        SDL_Quit();
        memset(&vgl, 0, sizeof(vgl));
        return 0;
    }

    vgl.yuv_a_lpos  = glGetAttribLocation(vgl.yuv_prog, "a_lpos");
    vgl.yuv_a_uv    = glGetAttribLocation(vgl.yuv_prog, "a_uv");
    vgl.yuv_u_y     = glGetUniformLocation(vgl.yuv_prog, "u_y");
    vgl.yuv_u_u     = glGetUniformLocation(vgl.yuv_prog, "u_u");
    vgl.yuv_u_v     = glGetUniformLocation(vgl.yuv_prog, "u_v");
    vgl.yuv_u_full   = glGetUniformLocation(vgl.yuv_prog, "u_full");
    vgl.yuv_u_bt709  = glGetUniformLocation(vgl.yuv_prog, "u_bt709");
    vgl.yuv_u_cscale = glGetUniformLocation(vgl.yuv_prog, "u_cscale");

    vgl.rgb_a_lpos  = glGetAttribLocation(vgl.rgb_prog, "a_lpos");
    vgl.rgb_a_uv    = glGetAttribLocation(vgl.rgb_prog, "a_uv");
    vgl.rgb_u_tex   = glGetUniformLocation(vgl.rgb_prog, "u_tex");
    vgl.rgb_u_alpha = glGetUniformLocation(vgl.rgb_prog, "u_alpha");

    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &vgl.max_texture_size);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    vgl.tex_y = vgl_make_tex(GL_LINEAR);
    vgl.tex_u = vgl_make_tex(GL_LINEAR);
    vgl.tex_v = vgl_make_tex(GL_LINEAR);
    vgl.tex_osd_top = vgl_make_tex(GL_NEAREST);
    vgl.tex_osd_bot = vgl_make_tex(GL_NEAREST);
    vgl.tex_full    = vgl_make_tex(GL_NEAREST);

    glBindTexture(GL_TEXTURE_2D, vgl.tex_osd_top);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, LW, 62, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, NULL);
    glBindTexture(GL_TEXTURE_2D, vgl.tex_osd_bot);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, LW, 108, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, NULL);
    glBindTexture(GL_TEXTURE_2D, vgl.tex_full);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, LW, LH, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, NULL);

    int dw = PW, dh = PH;
    SDL_GL_GetDrawableSize(vgl.win, &dw, &dh);
    glViewport(0, 0, dw, dh);
    fprintf(stderr, "[psp_video_gl] GPU active: %s (%s)\n",
            (const char *)glGetString(GL_RENDERER), (const char *)glGetString(GL_VERSION));
    vgl.active = 1;
    return 1;
}

static void vgl_shutdown(void)
{
    if (!vgl.active) return;
    GLuint texs[6] = { vgl.tex_y, vgl.tex_u, vgl.tex_v, vgl.tex_osd_top, vgl.tex_osd_bot, vgl.tex_full };
    glDeleteTextures(6, texs);
    if (vgl.yuv_prog) glDeleteProgram(vgl.yuv_prog);
    if (vgl.rgb_prog) glDeleteProgram(vgl.rgb_prog);
    if (vgl.ctx) SDL_GL_DeleteContext(vgl.ctx);
    if (vgl.win) SDL_DestroyWindow(vgl.win);
    SDL_Quit();
    memset(&vgl, 0, sizeof(vgl));
}

static void vgl_pump_events(void)
{
    if (!vgl.active) return;
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_QUIT) video_stop = 1;
    }
}

static void vgl_draw_rgb_strip(GLuint tex, int ly, int lh, const uint16_t *pixels, float alpha)
{
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, LW, lh, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, pixels);
    float y0 = (float)ly / (float)LH;
    float y1 = (float)(ly + lh) / (float)LH;
    const GLfloat pos[8] = { 0.0f, y0,  1.0f, y0,  0.0f, y1,  1.0f, y1 };
    const GLfloat uv[8]  = { 0.0f, 0.0f,  1.0f, 0.0f,  0.0f, 1.0f,  1.0f, 1.0f };
    glUseProgram(vgl.rgb_prog);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    glUniform1i(vgl.rgb_u_tex, 0);
    glUniform1f(vgl.rgb_u_alpha, alpha);
    glEnableVertexAttribArray((GLuint)vgl.rgb_a_lpos);
    glEnableVertexAttribArray((GLuint)vgl.rgb_a_uv);
    glVertexAttribPointer((GLuint)vgl.rgb_a_lpos, 2, GL_FLOAT, GL_FALSE, 0, pos);
    glVertexAttribPointer((GLuint)vgl.rgb_a_uv,   2, GL_FLOAT, GL_FALSE, 0, uv);
    if (alpha < 0.99f) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisable(GL_BLEND);
    glDisableVertexAttribArray((GLuint)vgl.rgb_a_lpos);
    glDisableVertexAttribArray((GLuint)vgl.rgb_a_uv);
}

static void vgl_present_full_fb(void)
{
    if (!vgl.active) { blit_fb(); return; }
    vgl_pump_events();
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    vgl_draw_rgb_strip(vgl.tex_full, 0, LH, frame_buf, 1.0f);
    SDL_GL_SwapWindow(vgl.win);
}

static void vgl_upload_plane(GLuint tex, int *cur_w, int *cur_h, int stride, int h, const uint8_t *data)
{
    glBindTexture(GL_TEXTURE_2D, tex);
    if (*cur_w != stride || *cur_h != h) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, stride, h, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, data);
        *cur_w = stride;
        *cur_h = h;
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, stride, h, GL_LUMINANCE, GL_UNSIGNED_BYTE, data);
    }
}

static void vgl_draw_osd(void)
{
    static const char *const asp[3] = { "NORMALE", "ZOOM", "INTERO" };
    fill_rect(0, 0, LW, 62, 10, 16, 30, 255);
    draw_text(32, 18, vid_title, 3, 255, 255, 255, 255);
    char info[80];
    snprintf(info, sizeof(info), "GLES2  %dx%d  %s  VOL:%d", vid_w, vid_h, asp[vid_aspect], vol_level);
    draw_text(LW - 560, 22, info, 2, 120, 240, 185, 255);

    fill_rect(0, LH - 108, LW, 108, 10, 16, 30, 255);
    fill_rect(44, LH - 84, LW - 88, 14, 40, 55, 80, 255);
    int prog = (vid_dur > 0.1) ? (int)((vid_cur / vid_dur) * (LW - 88)) : 0;
    if (prog > LW - 88) prog = LW - 88;
    fill_rect(44, LH - 84, prog, 14, 90, 225, 255, 255);
    char t1[16], t2[16], tl[48];
    fmt_time(t1, (int)vid_cur); fmt_time(t2, (int)vid_dur);
    snprintf(tl, sizeof(tl), "%s / %s   %s", t1, t2, vid_paused ? "[PAUSA]" : "[PLAY]");
    draw_text(44, LH - 58, tl, 2, 255, 255, 255, 255);
    draw_text(44, LH - 30, "X:PLAY/PAUSA  L/R:-/+10S  QUAD:SCHERMO  SU/GIU:VOL  TRI:OSD  O:ESCI", 2, 180, 225, 255, 255);

    vgl_draw_rgb_strip(vgl.tex_osd_top, 0, 62, frame_buf, 0.80f);
    vgl_draw_rgb_strip(vgl.tex_osd_bot, LH - 108, 108, &frame_buf[(LH - 108) * LW], 0.82f);
}

static float vgl_last_u_max_y = 1.0f, vgl_last_u_max_c = 1.0f;
static int   vgl_last_full = 0, vgl_last_bt709 = 0;
static double vgl_last_aspect = 16.0 / 9.0;

static void vgl_render_cached(void)
{
    if (!vgl.active || !vgl.tex_yw) return;
    vgl_pump_events();
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    float x0 = 0.0f, y0 = 0.0f, x1 = 1.0f, y1 = 1.0f;
    float u0 = 0.0f, v0 = 0.0f, u1 = 1.0f, v1 = 1.0f;
    double scr = (double)LW / (double)LH;
    if (vid_aspect == 0) {
        /* Fit inside 1280x720 preserving aspect ratio */
        if (vgl_last_aspect > scr) {
            float h = (float)(scr / vgl_last_aspect);
            y0 = (1.0f - h) * 0.5f;
            y1 = y0 + h;
        } else {
            float w = (float)(vgl_last_aspect / scr);
            x0 = (1.0f - w) * 0.5f;
            x1 = x0 + w;
        }
    } else if (vid_aspect == 1) {
        /* Zoom/crop to fill 1280x720 without distortion */
        if (vgl_last_aspect > scr) {
            float keep = (float)(scr / vgl_last_aspect);
            u0 = (1.0f - keep) * 0.5f;
            u1 = u0 + keep;
        } else {
            float keep = (float)(vgl_last_aspect / scr);
            v0 = (1.0f - keep) * 0.5f;
            v1 = v0 + keep;
        }
    }

    float uy0 = u0 * vgl_last_u_max_y, uy1 = u1 * vgl_last_u_max_y;
    const GLfloat pos[8] = { x0, y0,  x1, y0,  x0, y1,  x1, y1 };
    /* Use u_max_y for texture coordinates; chroma stride matches luma/2 in FFmpeg */
    const GLfloat uv[8]  = { uy0, v0,  uy1, v0,  uy0, v1,  uy1, v1 };

    glUseProgram(vgl.yuv_prog);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, vgl.tex_y); glUniform1i(vgl.yuv_u_y, 0);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, vgl.tex_u); glUniform1i(vgl.yuv_u_u, 1);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, vgl.tex_v); glUniform1i(vgl.yuv_u_v, 2);
    glUniform1f(vgl.yuv_u_full,   vgl_last_full ? 1.0f : 0.0f);
    glUniform1f(vgl.yuv_u_bt709,  vgl_last_bt709 ? 1.0f : 0.0f);
    glUniform1f(vgl.yuv_u_cscale, vgl_last_u_max_y > 0.001f ? (vgl_last_u_max_c / vgl_last_u_max_y) : 1.0f);

    glEnableVertexAttribArray((GLuint)vgl.yuv_a_lpos);
    glEnableVertexAttribArray((GLuint)vgl.yuv_a_uv);
    glVertexAttribPointer((GLuint)vgl.yuv_a_lpos, 2, GL_FLOAT, GL_FALSE, 0, pos);
    glVertexAttribPointer((GLuint)vgl.yuv_a_uv,   2, GL_FLOAT, GL_FALSE, 0, uv);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray((GLuint)vgl.yuv_a_lpos);
    glDisableVertexAttribArray((GLuint)vgl.yuv_a_uv);
    glActiveTexture(GL_TEXTURE0);

    if (vid_osd || vid_paused)
        vgl_draw_osd();

    SDL_GL_SwapWindow(vgl.win);
}

#endif
