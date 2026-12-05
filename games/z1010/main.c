#include <SDL.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <stdbool.h>
#include <SDL_gamecontroller.h>
#include "../nes/font5x7.h"
#include "../common/native_saves.h"

#define U32_SCREEN_W 240
#define U32_SCREEN_H 320
#define U32_RGB(r,g,b) ((uint16_t)(((r) >> 3) << 11 | ((g) >> 2) << 5 | ((b) >> 3)))
#define COLOR_BLACK 0
#define COLOR_WHITE 0xffff
#define SAVE_DIR "/persist/apps/z1010"

enum {
    KEY_CALL = 1, KEY_UP = 4, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_SOFTL, KEY_SOFTR,
    KEY_OK = 13, KEY_END, KEY_HASH = '#', KEY_STAR = '*',
    KEY_0 = '0', KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9
};

static uint16_t u32_fb[U32_SCREEN_W * U32_SCREEN_H];
static uint16_t u32_rotated[U32_SCREEN_W * U32_SCREEN_H];
static SDL_Renderer *renderer;
static SDL_Texture *texture;
static SDL_AudioDeviceID audio;
static SDL_AudioStream *audio_stream;
static uint32_t last_present;
static const volatile uint32_t *gpio;
static int set_silent;
static int phone_display;
static SDL_GameController *controller;
static unsigned now_ms(void) { return SDL_GetTicks(); }
#include "../../ui/mt6592_sticks.h"
static int stick_axes[HW_STICK_AXES];

static void u32_rect(int x, int y, int w, int h, uint16_t color)
{
    int right = SDL_min(U32_SCREEN_W, x + w), bottom = SDL_min(U32_SCREEN_H, y + h);
    for (int row = SDL_max(y, 0); row < bottom; row++)
        for (int col = SDL_max(x, 0); col < right; col++)
            u32_fb[row * U32_SCREEN_W + col] = color;
}

static void u32_clear(uint16_t color)
{
    u32_rect(0, 0, U32_SCREEN_W, U32_SCREEN_H, color);
}

static void u32_draw_text(int x, int y, const char *text, uint16_t color, int scale)
{
    for (; *text; text++, x += 6 * scale) {
        unsigned char c = *text;
        if (c < 32 || c > 126) c = '?';
        const uint8_t *glyph = font5x7[c - 32];
        for (int row = 0; row < 7; row++)
            for (int col = 0; col < 5; col++)
                if (glyph[row] & (1u << (4 - col)))
                    u32_rect(x + col * scale, y + row * scale, scale, scale, color);
    }
}
#define se_draw_text u32_draw_text
#define fw_sci_get_tick SDL_GetTicks
#define fw_sci_sleep SDL_Delay

static void u32_present(void)
{
    const uint16_t *frame = u32_fb;
    int pitch = U32_SCREEN_W * (int)sizeof(*u32_fb);
    if (phone_display) {
        /* Match Prince of Persia: rotate pixels before submitting the texture.
         * This avoids SDL_RenderCopyEx clipping the rotated destination when
         * the portrait logical canvas is mapped onto the panel. */
        for (int y = 0; y < U32_SCREEN_H; ++y)
            for (int x = 0; x < U32_SCREEN_W; ++x)
                u32_rotated[x * U32_SCREEN_H + (U32_SCREEN_H - 1 - y)] =
                    u32_fb[y * U32_SCREEN_W + x];
        frame = u32_rotated;
        pitch = U32_SCREEN_H * (int)sizeof(*u32_fb);
    }
    SDL_UpdateTexture(texture, NULL, frame, pitch);
    SDL_RenderClear(renderer);
    SDL_RenderCopy(renderer, texture, NULL, NULL);
    SDL_RenderPresent(renderer);
    last_present = SDL_GetTicks();
}

static unsigned gpio_read(unsigned pin)
{
    return (gpio[(0x500 + (pin / 16) * 16) / 4] >> (pin % 16)) & 1;
}

static struct {
    unsigned pin;
    SDL_Scancode keyboard;
    int key;
    unsigned idle, held;
    uint32_t repeat;
} buttons[] = {
    {114, SDL_SCANCODE_UP, KEY_UP}, {82, SDL_SCANCODE_DOWN, KEY_DOWN},
    {83, SDL_SCANCODE_LEFT, KEY_LEFT}, {81, SDL_SCANCODE_RIGHT, KEY_RIGHT},
    {167, SDL_SCANCODE_Z, KEY_OK}, {92, SDL_SCANCODE_ESCAPE, KEY_SOFTR},
    {168, SDL_SCANCODE_X, KEY_SOFTL}, {5, SDL_SCANCODE_C, KEY_STAR},
#if defined(GAME_AOE)
    {11, SDL_SCANCODE_RETURN, KEY_5}, {117, SDL_SCANCODE_A, KEY_0},
    {118, SDL_SCANCODE_S, KEY_HASH}, {74, SDL_SCANCODE_RSHIFT, KEY_HASH},
#elif defined(GAME_PINBALL)
    {11, SDL_SCANCODE_RETURN, KEY_OK}, {117, SDL_SCANCODE_A, KEY_SOFTL},
    {118, SDL_SCANCODE_S, KEY_CALL}, {74, SDL_SCANCODE_RSHIFT, KEY_HASH},
#else
    {11, SDL_SCANCODE_RETURN, KEY_OK}, {117, SDL_SCANCODE_A, KEY_SOFTL},
    {118, SDL_SCANCODE_S, KEY_SOFTL}, {74, SDL_SCANCODE_RSHIFT, KEY_HASH},
#endif
    {0, SDL_SCANCODE_0, KEY_0}, {0, SDL_SCANCODE_1, KEY_1},
    {0, SDL_SCANCODE_2, KEY_2}, {0, SDL_SCANCODE_3, KEY_3},
    {0, SDL_SCANCODE_4, KEY_4}, {0, SDL_SCANCODE_5, KEY_5},
    {0, SDL_SCANCODE_6, KEY_6}, {0, SDL_SCANCODE_7, KEY_7},
    {0, SDL_SCANCODE_8, KEY_8}, {0, SDL_SCANCODE_9, KEY_9},
};

static int u32_poll_key(void)
{
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_QUIT) exit(0);
        if (event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_FINGERDOWN) {
            int x = event.type == SDL_FINGERDOWN ? (int)(event.tfinger.x * 320.0f) : event.button.x * 320 / 640;
            int y = event.type == SDL_FINGERDOWN ? (int)(event.tfinger.y * 240.0f) : event.button.y * 240 / 360;
            /* In landscape, screen edges act as a directional pad and the center
             * confirms, for both mouse emulation and native touch events. */
            if (x < 80) return KEY_LEFT;
            if (x > 240) return KEY_RIGHT;
            if (y < 60) return KEY_UP;
            if (y > 180) return KEY_DOWN;
            return KEY_OK;
        }
    }
    uint32_t now = SDL_GetTicks();
    if (now - last_present >= 33) u32_present();
    if (save_quit) exit(0);
    const Uint8 *keys = SDL_GetKeyboardState(NULL);
    for (unsigned i = 0; i < SDL_arraysize(buttons); i++) {
        unsigned pin = buttons[i].pin;
        bool pressed = keys[buttons[i].keyboard] || (gpio && pin && gpio_read(pin) != buttons[i].idle);
        if (!pressed) {
            buttons[i].held = 0;
            continue;
        }
        bool repeatable = buttons[i].key >= KEY_UP && buttons[i].key <= KEY_RIGHT;
#ifdef GAME_PINBALL
        repeatable |= pin == 117 || pin == 118;
#endif
        if (!buttons[i].held || (repeatable && SDL_TICKS_PASSED(now, buttons[i].repeat))) {
            buttons[i].repeat = now + (buttons[i].held ? 55 : 170);
            buttons[i].held = 1;
            return buttons[i].key;
        }
    }
    if (controller) {
        static const struct { SDL_GameControllerButton button; int key; } mapping[] = {
            {SDL_CONTROLLER_BUTTON_DPAD_UP, KEY_UP}, {SDL_CONTROLLER_BUTTON_DPAD_DOWN, KEY_DOWN},
            {SDL_CONTROLLER_BUTTON_DPAD_LEFT, KEY_LEFT}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, KEY_RIGHT},
            {SDL_CONTROLLER_BUTTON_A, KEY_OK}, {SDL_CONTROLLER_BUTTON_B, KEY_SOFTR}
        };
        for (size_t i=0; i<SDL_arraysize(mapping); ++i)
            if (SDL_GameControllerGetButton(controller, mapping[i].button)) return mapping[i].key;
        int x=SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTX);
        int y=SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTY);
        if (x < -10000) return KEY_LEFT; if (x > 10000) return KEY_RIGHT;
        if (y < -10000) return KEY_UP; if (y > 10000) return KEY_DOWN;
    }
    hw_read_sticks(stick_axes);
    static uint32_t axis_repeat;
    static int axis_key;
    int analog = stick_axes[0] < 80 ? KEY_LEFT : stick_axes[0] > 176 ? KEY_RIGHT :
                 stick_axes[1] < 80 ? KEY_UP : stick_axes[1] > 176 ? KEY_DOWN : 0;
    if (analog) {
        if (analog != axis_key) { axis_key = analog; axis_repeat = now + 170; return analog; }
        if (SDL_TICKS_PASSED(now, axis_repeat)) { axis_repeat = now + 100; return analog; }
    } else axis_key = 0;
    SDL_Delay(1);
    return 0;
}

static void clear_audio(void)
{
    if (audio) SDL_ClearQueuedAudio(audio);
    if (audio_stream) SDL_AudioStreamClear(audio_stream);
}

static int fw_spk_pcm_write(const int16_t *samples, int count)
{
    if (!audio_stream) return -1;
    SDL_AudioStreamPut(audio_stream, samples, count * sizeof(*samples));
    int16_t buffer[1024];
    int bytes;
    while ((bytes = SDL_AudioStreamGet(audio_stream, buffer, sizeof(buffer))) > 0) {
        if (SDL_GetQueuedAudioSize(audio) < 44100 / 2)
            SDL_QueueAudio(audio, buffer, bytes);
    }
    return 0;
}

static int zap_api_play_tone(unsigned pitch, unsigned duration)
{
    if (!audio_stream) return -1;
    int16_t chunk[128];
    for (unsigned pos = 0, total = duration * 8; pos < total;) {
        unsigned count = SDL_min(SDL_arraysize(chunk), total - pos);
        for (unsigned i = 0; i < count; i++, pos++)
            chunk[i] = ((pos * pitch / 4000) & 1 ? 3000 : -3000) * (int)(total - pos) / (int)total;
        fw_spk_pcm_write(chunk, count);
    }
    return 0;
}

#if defined(GAME_TRIS)
#include "z1010_tris.h"
#define GAME_RUN run_tris_game
#elif defined(GAME_DAMA)
#include "z1010_dama.h"
#define GAME_RUN run_dama_game
#elif defined(GAME_SOLITAIRE)
#include "z1010_solitaire.h"
#define GAME_RUN run_xp_solitaire
#elif defined(GAME_PINBALL)
#define u32_is_real_hw() (audio_stream != NULL)
#define u32_volume_get() 5u
#define fw_spk_pcm_start(rate) ((void)(rate), audio_stream ? 0 : -1)
#define fw_spk_pcm_stop() clear_audio()
#define fw_nv_read(id, size, data) ((void)(id), !save_read(SAVE_DIR "/pinball.sav", data, size))
#define fw_nv_write(id, size, data) ((void)(id), !save_write(SAVE_DIR "/pinball.sav", data, size))
#include "z1010_pinball.h"
#define GAME_RUN run_space_cadet_pinball
#elif defined(GAME_AOE)
static int z1010_choice_list(const char *title, const char *const *items, int count, int selected)
{
    for (;;) {
        u32_clear(U32_RGB(32, 24, 16));
        u32_draw_text(12, 24, title, U32_RGB(255, 220, 136), 1);
        for (int i = 0; i < count; i++) {
            int y = 52 + i * 36;
            u32_rect(8, y, 224, 29, i == selected ? U32_RGB(96, 66, 32) : U32_RGB(49, 37, 24));
            u32_draw_text(14, y + 10, items[i], COLOR_WHITE, 1);
        }
        u32_present();
        int key;
        while (!(key = u32_poll_key())) {}
        if (key == KEY_OK) return selected;
        if (key == KEY_SOFTR) return -1;
        if (key == KEY_UP) selected = (selected + count - 1) % count;
        if (key == KEY_DOWN) selected = (selected + 1) % count;
    }
}
#include "z1010_aoe.h"
#define GAME_RUN run_aoe_game
#endif

int main(void)
{
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_TIMER) != 0) return 1;
    atexit(SDL_Quit);
    save_init(SAVE_DIR);
    phone_display = SDL_strcasecmp(SDL_GetCurrentVideoDriver(), "kmsdrm") == 0;
    SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER);
    for (int i = 0; i < SDL_NumJoysticks() && !controller; ++i)
        if (SDL_IsGameController(i)) controller = SDL_GameControllerOpen(i);
    SDL_Window *window = SDL_CreateWindow(GAME_TITLE, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                          640, 360, phone_display ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    if (!window) return 1;
    renderer = SDL_CreateRenderer(window, -1, 0);
    if (!renderer) return 1;
    SDL_RenderSetLogicalSize(renderer, U32_SCREEN_W, U32_SCREEN_H);
    texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING,
                                phone_display ? U32_SCREEN_H : U32_SCREEN_W,
                                phone_display ? U32_SCREEN_W : U32_SCREEN_H);
    if (!texture) return 1;

    SDL_AudioSpec format = { .freq = 44100, .format = AUDIO_S16SYS, .channels = 2, .samples = 1024 };
    audio = SDL_OpenAudioDevice(NULL, 0, &format, NULL, 0);
    if (audio) {
        audio_stream = SDL_NewAudioStream(AUDIO_S16SYS, 1, 8000, AUDIO_S16SYS, 2, 44100);
        SDL_PauseAudioDevice(audio, 0);
    }
    set_silent = !audio_stream;

    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd >= 0) {
        void *page = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, 0x10005000);
        if (page != MAP_FAILED) {
            gpio = page;
            for (unsigned i = 0; i < SDL_arraysize(buttons); i++)
                if (buttons[i].pin) buttons[i].idle = buttons[i].pin == 74 ? 1 : gpio_read(buttons[i].pin);
        }
        page = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x11001000);
        if (page != MAP_FAILED) auxadc_mmio = page;
        close(fd);
        hw_read_sticks(stick_axes); /* capture the stick centers before the first input poll */
    }

    GAME_RUN();
    if (gpio) munmap((void *)gpio, 4096);
    if (auxadc_mmio) munmap((void *)auxadc_mmio, 4096);
    if (controller) SDL_GameControllerClose(controller);
    if (audio_stream) SDL_FreeAudioStream(audio_stream);
    if (audio) SDL_CloseAudioDevice(audio);
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    return 0;
}
