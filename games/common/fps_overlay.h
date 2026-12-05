#ifndef PSPPHONE_FPS_OVERLAY_H
#define PSPPHONE_FPS_OVERLAY_H
#include <SDL.h>
#include <stdio.h>

static unsigned fps_mode;
static Uint32 fps_window_start;
static unsigned fps_window_frames, fps_display;

static void fps_overlay(SDL_Renderer *renderer)
{
    FILE *mode = fopen("/tmp/pspphone-fps-mode", "r");
    if (mode) {
        unsigned value = 0;
        if (fscanf(mode, "%u", &value) == 1 && value < 3) fps_mode = value;
        fclose(mode);
    }
    if (!fps_mode) return;
    Uint32 now = SDL_GetTicks();
    if (!fps_window_start) fps_window_start = now;
    ++fps_window_frames;
    if (now - fps_window_start >= 1000) {
        fps_display = fps_window_frames * 1000 / (now - fps_window_start);
        fps_window_frames = 0;
        fps_window_start = now;
    }
    char text[24];
    SDL_snprintf(text, sizeof(text), "FPS %u", fps_display);
    SDL_Rect bg = {8, 8, 12 + (int)SDL_strlen(text) * 12, 24};
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderFillRect(renderer, &bg);
    SDL_SetRenderDrawColor(renderer, 100, 255, 130, 255);
    static const uint8_t f[5] = {7,4,6,4,4}, p[5] = {6,5,6,4,4}, s[5] = {3,4,2,1,6}, space[5] = {0,0,0,0,0};
    static const uint8_t digits[10][5] = {{7,5,5,5,7},{2,6,2,2,7},{6,1,7,4,7},{6,1,3,1,6},{5,5,7,1,1},{7,4,6,1,6},{3,4,7,5,7},{7,1,2,2,2},{7,5,7,5,7},{7,5,7,1,6}};
    for (int i = 0; text[i]; ++i) {
        const uint8_t *rows = NULL;
        if (text[i] == 'F') rows=f; else if(text[i]=='P') rows=p; else if(text[i]=='S') rows=s; else if(text[i]==' ') rows=space;
        else if (text[i] >= '0' && text[i] <= '9') rows=digits[text[i]-'0'];
        if (!rows) continue;
        for (int y=0;y<5;y++) for (int x=0;x<3;x++) if(rows[y] & (1u << (2-x))) {
            SDL_Rect dot = {12 + i*12 + x*3, 17 + y*3, 3, 3};
            SDL_RenderFillRect(renderer, &dot);
        }
    }
}
#endif
