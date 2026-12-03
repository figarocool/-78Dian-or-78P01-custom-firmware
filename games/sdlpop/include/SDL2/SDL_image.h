/*
 * Minimal SDL2_image replacement for the PSP Phone build.
 * The game only needs PNG decoding (icon, lighting mask) and PNG screenshots.
 * Decoding is provided by stb_image, so no libpng/SDL2_image is required.
 */
#ifndef SDLPoP_SDL_IMAGE_COMPAT_H
#define SDLPoP_SDL_IMAGE_COMPAT_H

#include <SDL2/SDL.h>

#define IMG_INIT_JPG 0x00000001
#define IMG_INIT_PNG 0x00000002
#define IMG_INIT_TIF 0x00000004
#define IMG_INIT_WEBP 0x00000008

extern int IMG_Init(int flags);
extern void IMG_Quit(void);
extern const char *IMG_GetError(void);
extern SDL_Surface *IMG_Load(const char *file);
extern SDL_Surface *IMG_Load_RW(SDL_RWops *src, int freesrc);
extern int IMG_SavePNG(SDL_Surface *surface, const char *file);

#endif
