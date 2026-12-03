/*
 * Minimal SDL2_image replacement for the PSP Phone build of SDLPoP.
 *
 * SDLPoP only loads PNG images through IMG_Load/IMG_Load_RW (game icon and
 * the lighting mask); all the original DOS art is in the DAT/directory
 * formats decoded by the game itself.  PNG decoding is done with stb_image
 * so the phone does not need libpng or the real SDL2_image library.
 */

#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

static char img_error[256];

const char *IMG_GetError(void)
{
	return img_error[0] ? img_error : "SDL_image (stb) error";
}

int IMG_Init(int flags)
{
	(void)flags;
	return 0;
}

void IMG_Quit(void)
{
}

static SDL_Surface *surface_from_pixels(int w, int h, const unsigned char *pixels, int has_alpha)
{
	SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32,
		has_alpha ? SDL_PIXELFORMAT_RGBA32 : SDL_PIXELFORMAT_RGB24);
	if (!s) {
		SDL_snprintf(img_error, sizeof(img_error), "%s", SDL_GetError());
		return NULL;
	}
	if (SDL_MUSTLOCK(s)) SDL_LockSurface(s);
	for (int y = 0; y < h; ++y) {
		if (has_alpha) {
			unsigned char *dst = (unsigned char *)s->pixels + y * s->pitch;
			memcpy(dst, pixels + (size_t)y * w * 4, (size_t)w * 4);
		} else {
			unsigned char *dst = (unsigned char *)s->pixels + y * s->pitch;
			const unsigned char *src = pixels + (size_t)y * w * 4;
			for (int x = 0; x < w; ++x) {
				dst[x * 3 + 0] = src[x * 4 + 0];
				dst[x * 3 + 1] = src[x * 4 + 1];
				dst[x * 3 + 2] = src[x * 4 + 2];
			}
		}
	}
	if (SDL_MUSTLOCK(s)) SDL_UnlockSurface(s);
	return s;
}

static SDL_Surface *image_from_memory(const void *data, int size)
{
	if (!data || size <= 0) {
		SDL_snprintf(img_error, sizeof(img_error), "empty image data");
		return NULL;
	}
	int w = 0, h = 0, comp = 0;
	stbi_uc *pixels = stbi_load_from_memory((const stbi_uc *)data, size, &w, &h, &comp, 4);
	if (!pixels) {
		SDL_snprintf(img_error, sizeof(img_error), "stb_image: %s", stbi_failure_reason());
		return NULL;
	}
	SDL_Surface *s = surface_from_pixels(w, h, pixels, comp == 4);
	stbi_image_free(pixels);
	return s;
}

SDL_Surface *IMG_Load_RW(SDL_RWops *src, int freesrc)
{
	if (!src) {
		SDL_snprintf(img_error, sizeof(img_error), "IMG_Load_RW: NULL RWops");
		return NULL;
	}
	Sint64 size = SDL_RWsize(src);
	size_t cap = (size > 0 && size < (Sint64)0x4000000) ? (size_t)size : 65536;
	size_t used = 0;
	unsigned char *buf = (unsigned char *)malloc(cap);
	int ok = buf != NULL;

	while (ok) {
		if (used == cap) {
			cap *= 2;
			unsigned char *nb = (unsigned char *)realloc(buf, cap);
			if (!nb) ok = 0; else buf = nb;
		}
		if (!ok) break;
		size_t got = SDL_RWread(src, buf + used, 1, cap - used);
		if (got == 0) break;
		used += got;
	}
	if (freesrc) SDL_RWclose(src);

	SDL_Surface *s = NULL;
	if (ok && used > 0) {
		s = image_from_memory(buf, (int)used);
	} else if (!ok) {
		SDL_snprintf(img_error, sizeof(img_error), "IMG_Load_RW: out of memory");
	}
	free(buf);
	return s;
}

SDL_Surface *IMG_Load(const char *file)
{
	if (!file) return NULL;
	SDL_RWops *rw = SDL_RWFromFile(file, "rb");
	if (!rw) {
		SDL_snprintf(img_error, sizeof(img_error), "IMG_Load: %s", SDL_GetError());
		return NULL;
	}
	return IMG_Load_RW(rw, 1);
}

int IMG_SavePNG(SDL_Surface *surface, const char *file)
{
	if (!surface || !file) return -1;
	SDL_Surface *rgba = SDL_ConvertSurfaceFormat(surface, SDL_PIXELFORMAT_RGBA32, 0);
	if (!rgba) {
		SDL_snprintf(img_error, sizeof(img_error), "IMG_SavePNG: %s", SDL_GetError());
		return -1;
	}
	int ok = stbi_write_png(file, rgba->w, rgba->h, 4, rgba->pixels, rgba->pitch);
	SDL_FreeSurface(rgba);
	if (!ok) {
		SDL_snprintf(img_error, sizeof(img_error), "IMG_SavePNG: cannot write %s", file);
		return -1;
	}
	return 0;
}
