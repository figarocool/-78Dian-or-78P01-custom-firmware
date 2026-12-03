/*
 * psp_platform.h - MUCH 78P01 "PSP Phone" glue for SDLPoP.
 *
 * The console has no X11/Wayland and no Linux keypad driver: the gamepad
 * buttons are only readable through the MT6592 GPIO registers, and the panel
 * is a portrait 720x1280 framebuffer that the phone UI uses in landscape by
 * rotating the image 90 degrees.  This module reads the buttons/stick and
 * injects normal SDL keyboard events, and rotates the 320x200 game frame
 * before presenting it.
 */
#ifndef PSP_PLATFORM_H
#define PSP_PLATFORM_H

#include <SDL2/SDL.h>

/* Estrae i dati incorporati nell'ELF e restituisce la cartella che li
 * contiene ("data/" incluso), oppure NULL se non e' possibile scrivere. */
const char *psp_embed_extract(void);

/* Base directory that contains the game "data" folder, or NULL. */
const char *psp_data_root(void);
/* Same as above but for player-editable files (controls.conf). */
const char *psp_config_path(char *buf, int size, const char *name);

void psp_input_init(void);
void psp_input_poll(void);
void psp_input_quit(void);

void psp_video_init(SDL_Renderer *renderer);
void psp_present(SDL_Renderer *renderer, SDL_Texture *texture, SDL_Surface *surface);

#endif
