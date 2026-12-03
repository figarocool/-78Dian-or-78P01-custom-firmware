/*
 * psp_platform.c - MUCH 78P01 "PSP Phone" glue for SDLPoP.
 *
 * Buttons: on this phone the PSP-style gamepad is wired to MT6592 GPIOs and
 * there is no Linux input driver for them, so we poll the GPIO bank through
 * /dev/mem (the same method the firmware's native SDK uses) and translate
 * presses to ordinary SDL keyboard events.  The analog stick is a normal
 * evdev joystick, read through SDL.  Both can be remapped in controls.conf.
 *
 * Video: the panel keeps its native 720x1280 portrait orientation; the phone
 * UI is used in landscape by rotating the image.  We rotate the 320x200 game
 * frame 90 degrees clockwise before handing it to the renderer.
 */

#include "psp_platform.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* Data / config locations                                             */
/* ------------------------------------------------------------------ */

static const char *const psp_roots[] = {
	"/system/games/prince",
	"/persist/games/prince",
	"/mnt/internal/PSP/GAME/PRINCE",
	"/mnt/sdcard/PSP/GAME/PRINCE",
};

static int is_dir(const char *path)
{
	struct stat st;
	return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

const char *psp_data_root(void)
{
	static char root[256];
	static int done = 0;
	if (done) return root[0] ? root : NULL;
	done = 1;

	const char *env = getenv("PRINCE_DATA");
	if (env && env[0]) {
		snprintf(root, sizeof(root), "%s", env);
		char probe[300];
		snprintf(probe, sizeof(probe), "%s/data", root);
		if (is_dir(probe)) return root;
		/* PRINCE_DATA may already point at the data folder itself. */
		if (is_dir(root)) {
			size_t n = strlen(root);
			if (n > 5 && strcmp(root + n - 5, "/data") == 0) {
				root[n - 5] = 0;
				return root;
			}
		}
		root[0] = 0;
	}
	/* PBPX autonomo: i dati sono dentro l'ELF e vengono estratti qui. */
	const char *emb = psp_embed_extract();
	if (emb) {
		snprintf(root, sizeof(root), "%s", emb);
		return root;
	}

	if (is_dir("data")) {
		root[0] = '.';
		root[1] = 0;
		return root;
	}

	for (unsigned i = 0; i < sizeof(psp_roots) / sizeof(psp_roots[0]); ++i) {
		char probe[300];
		snprintf(probe, sizeof(probe), "%s/data", psp_roots[i]);
		if (is_dir(probe)) {
			snprintf(root, sizeof(root), "%s", psp_roots[i]);
			return root;
		}
	}
	root[0] = 0;
	return NULL;
}

const char *psp_config_path(char *buf, int size, const char *name)
{
	const char *root = psp_data_root();
	if (root) {
		snprintf(buf, size, "%s/%s", root, name);
		if (access(buf, R_OK) == 0) return buf;
	}
	snprintf(buf, size, "%s", name);
	return buf;
}

/* ------------------------------------------------------------------ */
/* GPIO buttons                                                        */
/* ------------------------------------------------------------------ */

#define GPIO_BASE_PHYS 0x10005000u
#define GPIO_BASE_SIZE 4096u
#define WDT_BASE_PHYS  0x10007000u

static volatile unsigned char *gpio_base;
static volatile unsigned int *wdt_base;

static inline int gpio_pin_low(int pin)
{
	if (!gpio_base) return 0;
	unsigned off = 0x500 + ((pin >> 4) << 4);
	unsigned val = *(volatile unsigned *)(gpio_base + off);
	return ((val >> (pin & 15)) & 1) == 0; /* active low */
}

typedef struct {
	int pin;
	SDL_Scancode scancode;
} psp_binding;

/* Defaults follow the pin map used by the phone firmware (ui/game_session.h).
 * Both GPIO 114 and GPIO 168 are wired as "up" here because the boards differ;
 * edit controls.conf (pin + SDL key name) to change any of them. */
static const psp_binding default_bindings[] = {
	{ 83,  SDL_SCANCODE_LEFT },
	{ 81,  SDL_SCANCODE_RIGHT },
	{ 82,  SDL_SCANCODE_DOWN },
	{ 114, SDL_SCANCODE_UP },
	{ 168, SDL_SCANCODE_UP },
	{ 167, SDL_SCANCODE_LSHIFT }, /* Croce: azione */
	{ 92,  SDL_SCANCODE_ESCAPE }, /* Cerchio: menu/pausa */
	{ 5,   SDL_SCANCODE_UP },     /* Triangolo: salto */
	{ 11,  SDL_SCANCODE_RETURN }, /* Start: conferma */
	{ 74,  SDL_SCANCODE_ESCAPE }, /* Select */
	{ 117, SDL_SCANCODE_F9 },     /* L: quick load */
	{ 118, SDL_SCANCODE_F6 },     /* R: quick save */
};
#define NUM_DEFAULTS ((int)(sizeof(default_bindings) / sizeof(default_bindings[0])))
#define MAX_BINDINGS 32
static psp_binding bindings[MAX_BINDINGS];
static int binding_count;

static int stick_deadzone = 8000;
static SDL_Joystick *joystick;
static int joystick_tried;

#define MAX_KEYS 32
static SDL_Scancode key_list[MAX_KEYS];
static unsigned char key_state[MAX_KEYS];
static int key_count;

static void load_controls(void)
{
	char path[300];
	psp_config_path(path, sizeof(path), "controls.conf");
	FILE *f = fopen(path, "r");
	if (!f) {
		printf("[prince] controls: %s not found, using defaults\n", path);
		return;
	}
	char line[128];
	while (fgets(line, sizeof(line), f)) {
		char *p = line;
		while (*p == ' ' || *p == '\t') ++p;
		if (*p == '#' || *p == '\n' || *p == '\r' || *p == 0) continue;
		if (strncmp(p, "deadzone", 8) == 0) {
			int v = atoi(p + 8);
			if (v > 0 && v < 32000) stick_deadzone = v;
			continue;
		}
		char *end = NULL;
		long pin = strtol(p, &end, 0);
		if (end == p) continue;
		while (*end == ' ' || *end == '\t') ++end;
		char name[64];
		int n = 0;
		while (end[n] && end[n] != '\n' && end[n] != '\r' && end[n] != ' ' && end[n] != '\t' && n < 63) {
			name[n] = end[n];
			++n;
		}
		name[n] = 0;
		if (n == 0) continue;
		SDL_Scancode sc = SDL_GetScancodeFromName(name);
		if (sc == SDL_SCANCODE_UNKNOWN && strcmp(name, "NONE") != 0) {
			printf("[prince] controls: unknown key '%s' for pin %ld\n", name, pin);
			continue;
		}
		int found = -1;
		for (int i = 0; i < binding_count; ++i) {
			if (bindings[i].pin == (int)pin) { found = i; break; }
		}
		if (found >= 0) {
			bindings[found].scancode = sc;
		} else if (binding_count < MAX_BINDINGS) {
			bindings[binding_count].pin = (int)pin;
			bindings[binding_count].scancode = sc;
			++binding_count;
		}
	}
	fclose(f);
	printf("[prince] controls: loaded %s\n", path);
}

static void rebuild_key_list(void)
{
	key_count = 0;
	for (int i = 0; i < binding_count; ++i) {
		if (bindings[i].scancode == SDL_SCANCODE_UNKNOWN) continue;
		int seen = 0;
		for (int k = 0; k < key_count; ++k)
			if (key_list[k] == bindings[i].scancode) { seen = 1; break; }
		if (!seen && key_count < MAX_KEYS) {
			key_list[key_count++] = bindings[i].scancode;
		}
	}
}

static void push_key(SDL_Scancode sc, int down)
{
	SDL_Event e;
	SDL_zero(e);
	e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
	e.key.type = e.type;
	e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
	e.key.keysym.scancode = sc;
	e.key.keysym.sym = SDL_GetKeyFromScancode(sc);
	e.key.keysym.mod = KMOD_NONE;
	SDL_PushEvent(&e);
}

static void update_button_keys(void)
{
	for (int k = 0; k < key_count; ++k) {
		int down = 0;
		for (int i = 0; i < binding_count; ++i) {
			if (bindings[i].scancode != key_list[k]) continue;
			if (gpio_pin_low(bindings[i].pin)) { down = 1; break; }
		}
		if (down != key_state[k]) {
			key_state[k] = (unsigned char)down;
			push_key(key_list[k], down);
		}
	}
}

static void update_stick_keys(void)
{
	if (!joystick) {
		if (joystick_tried) return;
		joystick_tried = 1;
		int n = SDL_NumJoysticks();
		for (int i = 0; i < n; ++i) {
			joystick = SDL_JoystickOpen(i);
			if (joystick) break;
		}
		if (!joystick) return;
		printf("[prince] joystick: %s\n", SDL_JoystickName(joystick));
	}
	if (SDL_NumJoysticks() > 0 && !SDL_JoystickGetAttached(joystick)) return;
	if (SDL_JoystickNumAxes(joystick) < 2) return;

	Sint16 ax = SDL_JoystickGetAxis(joystick, 0);
	Sint16 ay = SDL_JoystickGetAxis(joystick, 1);

	static SDL_Scancode stick_keys[4] = {
		SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_UP, SDL_SCANCODE_DOWN
	};
	int want[4] = {
		ax < -stick_deadzone,
		ax >  stick_deadzone,
		ay < -stick_deadzone,
		ay >  stick_deadzone,
	};
	static int have[4];
	for (int i = 0; i < 4; ++i) {
		if (want[i] != have[i]) {
			have[i] = want[i];
			/* Do not synthesise an UP/DOWN key-up if a GPIO button
			 * mapped to the same scancode is still held. */
			if (!want[i]) {
				int held = 0;
				for (int k = 0; k < key_count; ++k)
					if (key_list[k] == stick_keys[i] && key_state[k]) { held = 1; break; }
				if (held) continue;
			}
			push_key(stick_keys[i], want[i]);
		}
	}
}

void psp_input_init(void)
{
	memcpy(bindings, default_bindings, sizeof(default_bindings));
	binding_count = NUM_DEFAULTS;
	int fd = open("/dev/mem", O_RDWR | O_SYNC);
	if (fd >= 0) {
		void *m = mmap(NULL, GPIO_BASE_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, GPIO_BASE_PHYS);
		if (m != MAP_FAILED) gpio_base = (volatile unsigned char *)m;
		void *w = mmap(NULL, GPIO_BASE_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, WDT_BASE_PHYS);
		if (w != MAP_FAILED) wdt_base = (volatile unsigned int *)w;
		close(fd);
	}
	if (!gpio_base) printf("[prince] controls: GPIO not available (running unprivileged?)\n");
	load_controls();
	rebuild_key_list();
	memset(key_state, 0, sizeof(key_state));
}

static inline void psp_wdt_kick(void)
{
	if (!wdt_base) return;
	wdt_base[0] = 0x22000000u;
	wdt_base[2] = 0x1971u;
}

void psp_input_poll(void)
{
	if (!gpio_base) return;
	update_stick_keys();
	update_button_keys();
}

void psp_input_quit(void)
{
	if (joystick) SDL_JoystickClose(joystick);
	joystick = NULL;
	if (gpio_base) munmap((void *)gpio_base, GPIO_BASE_SIZE);
	gpio_base = NULL;
}

/* ------------------------------------------------------------------ */
/* Video: rotate the portrait panel content 90 degrees clockwise       */
/* ------------------------------------------------------------------ */

#define PSP_ROT_W 200
#define PSP_ROT_H 320
static unsigned char rot_buf[PSP_ROT_W * PSP_ROT_H * 3];
static int video_inited;

void psp_video_init(SDL_Renderer *renderer)
{
	if (video_inited || !renderer) return;
	video_inited = 1;
	/* SDL_SetHint is global but init_scaling may change it; nearest is right
	 * for 2D pixel art. */
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
	SDL_RenderSetLogicalSize(renderer, PSP_ROT_W, PSP_ROT_H);
}

void psp_present(SDL_Renderer *renderer, SDL_Texture *texture, SDL_Surface *surface)
{
	psp_wdt_kick();
	if (!renderer || !texture || !surface || !surface->pixels) return;

	const int w = surface->w;
	const int h = surface->h;
	static int shown;
	if (!shown) { shown = 1; printf("[prince] first frame %dx%d (%d bpp)\n", w, h, surface->format->BytesPerPixel); }
	if (surface->format->BytesPerPixel != 3 || w > PSP_ROT_H || h > PSP_ROT_W) {
		/* Fallback: show something rather than nothing. */
		SDL_UpdateTexture(texture, NULL, surface->pixels, surface->pitch);
		SDL_RenderClear(renderer);
		SDL_RenderCopy(renderer, texture, NULL, NULL);
		SDL_RenderPresent(renderer);
		return;
	}

	const unsigned char *src = (const unsigned char *)surface->pixels;
	/* 90 degrees clockwise: (x,y) -> (h-1-y, x), destination width = h. */
	for (int y = 0; y < h; ++y) {
		const unsigned char *row = src + (size_t)y * surface->pitch;
		int dx = h - 1 - y;
		for (int x = 0; x < w; ++x) {
			unsigned char *dst = rot_buf + ((size_t)x * h + dx) * 3;
			dst[0] = row[x * 3 + 0];
			dst[1] = row[x * 3 + 1];
			dst[2] = row[x * 3 + 2];
		}
	}

	SDL_UpdateTexture(texture, NULL, rot_buf, h * 3);
	SDL_RenderClear(renderer);
	SDL_RenderCopy(renderer, texture, NULL, NULL);
	SDL_RenderPresent(renderer);

	/* Diagnostics: PRINCE_DUMP=/path/file.ppm saves one rotated frame
	 * (after PRINCE_DUMP_FRAME frames, default 120). */
	const char *dump = getenv("PRINCE_DUMP");
	if (dump && dump[0]) {
		static int frames;
		static int target;
		if (!target) {
			const char *t = getenv("PRINCE_DUMP_FRAME");
			target = t ? atoi(t) : 120;
			if (target <= 0) target = 120;
		}
		if (++frames == target) {
			FILE *f = fopen(dump, "wb");
			if (f) {
				fprintf(f, "P6\n%d %d\n255\n", h, w);
				fwrite(rot_buf, 1, (size_t)h * w * 3, f);
				fclose(f);
			}
		}
	}
}
