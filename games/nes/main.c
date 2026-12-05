#include <SDL.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>

#include "z1010/nes_core.h"
#include "font5x7.h"
#include "../common/native_saves.h"
#include "../common/fps_overlay.h"

#define SAVE_DIRECTORY "/persist/apps/nes"

static unsigned now_ms(void)
{
    return SDL_GetTicks();
}

#include "mt6592_sticks.h"

enum { WIDTH = 256, HEIGHT = 240, AUDIO_RATE = 44100 };
enum { A = 1, B = 2, SELECT = 4, START = 8, UP = 16, DOWN = 32, LEFT = 64, RIGHT = 128, ROM_BACK = 256 };

#include "roms.h"

static const struct {
    unsigned pin;
    SDL_Scancode key;
    unsigned mask;
} buttons[] = {
    {5, SDL_SCANCODE_ESCAPE, ROM_BACK},
    {167, SDL_SCANCODE_Z, A}, {168, SDL_SCANCODE_X, B},
    {74, SDL_SCANCODE_RSHIFT, SELECT}, {11, SDL_SCANCODE_RETURN, START},
    {114, SDL_SCANCODE_UP, UP}, {82, SDL_SCANCODE_DOWN, DOWN},
    {83, SDL_SCANCODE_LEFT, LEFT}, {81, SDL_SCANCODE_RIGHT, RIGHT},
};

static volatile uint32_t *gpio;
static unsigned idle[SDL_arraysize(buttons)];
static uint16_t pixels[HEIGHT][WIDTH];
static nes_t nes;
static char ram_path[96], state_path[96];
static uint64_t ram_checksum;
static bool battery_ram;

static void save_nes_progress(void)
{
    if (battery_ram) {
        uint64_t checksum = save_hash(nes.sram, sizeof(nes.sram));
        if (checksum != ram_checksum && save_write(ram_path, nes.sram, sizeof(nes.sram)))
            ram_checksum = checksum;
    }
    nes_t state = nes;
    state.prg = state.chr_rom = NULL;
    state.chr = NULL;
    memset(state.prg_bank, 0, sizeof(state.prg_bank));
    memset(state.chr_bank, 0, sizeof(state.chr_bank));
    memset(state.nt, 0, sizeof(state.nt));
    state.line_cb = NULL;
    state.line_ctx = NULL;
    save_write(state_path, &state, sizeof(state));
}

static void restore_nes_progress(const uint8_t *rom, size_t size, bool resume)
{
    save_paths(SAVE_DIRECTORY, save_hash(rom, size), ram_path, state_path);
    battery_ram = (rom[6] & 2) != 0;
    nes_t state;
    if (resume && save_read(state_path, &state, sizeof(state)) &&
        state.mapper == nes.mapper && state.prg_size == nes.prg_size &&
        state.chr_size == nes.chr_size && state.m4_sel < 8 && state.m1_count < 5) {
        state.prg = nes.prg;
        state.chr_rom = nes.chr_rom;
        state.line_cb = nes.line_cb;
        nes = state;
        nes.chr = nes.chr_rom ? (uint8_t *)nes.chr_rom : nes.chr_ram;
        nes_set_mirror(&nes, nes.mirror);
        nes_prg8(&nes, 0, 0); nes_prg8(&nes, 1, 1);
        nes_prg8(&nes, 2, -2); nes_prg8(&nes, 3, -1);
        for (int i = 0; i < 8; i++) nes_chr1(&nes, i, i);
        if (nes.mapper == 1) nes_m1_update(&nes);
        if (nes.mapper == 4 || nes.mapper == 119) nes_m4_update(&nes);
        if (nes.mapper == 2 || nes.mapper == 3 || nes.mapper == 7)
            nes_mapper_write(&nes, 0x8000, nes.m_bank);
    }
    if (battery_ram) {
        save_read(ram_path, nes.sram, sizeof(nes.sram));
        ram_checksum = save_hash(nes.sram, sizeof(nes.sram));
    }
}


static unsigned read_gpio(unsigned pin)
{
    return (gpio[(0x500 + (pin / 16) * 16) / 4] >> (pin % 16)) & 1u;
}

static void open_hardware(void)
{
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) return;
    void *page = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, 0x10005000);
    if (page != MAP_FAILED) {
        gpio = page;
        for (size_t i = 0; i < SDL_arraysize(buttons); ++i) idle[i] = read_gpio(buttons[i].pin);
    }
    page = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x11001000);
    if (page != MAP_FAILED) auxadc_mmio = page;
    close(fd);
}

static SDL_GameController *controller;

static unsigned read_controller(void)
{
    if (controller && !SDL_GameControllerGetAttached(controller)) {
        SDL_GameControllerClose(controller);
        controller = NULL;
    }
    if (!controller) {
        for (int i = 0; i < SDL_NumJoysticks() && !controller; ++i)
            if (SDL_IsGameController(i)) controller = SDL_GameControllerOpen(i);
        if (!controller) return 0;
    }
    static const struct { SDL_GameControllerButton button; unsigned mask; } mapping[] = {
        {SDL_CONTROLLER_BUTTON_Y, ROM_BACK}, {SDL_CONTROLLER_BUTTON_A, A}, {SDL_CONTROLLER_BUTTON_X, B},
        {SDL_CONTROLLER_BUTTON_B, B}, {SDL_CONTROLLER_BUTTON_BACK, SELECT},
        {SDL_CONTROLLER_BUTTON_START, START}, {SDL_CONTROLLER_BUTTON_DPAD_UP, UP},
        {SDL_CONTROLLER_BUTTON_DPAD_DOWN, DOWN}, {SDL_CONTROLLER_BUTTON_DPAD_LEFT, LEFT},
        {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, RIGHT},
    };
    unsigned pad = 0;
    for (size_t i = 0; i < SDL_arraysize(mapping); ++i)
        if (SDL_GameControllerGetButton(controller, mapping[i].button)) pad |= mapping[i].mask;
    Sint16 x = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTX);
    Sint16 y = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTY);
    if (x < -10000) pad |= LEFT;
    if (x > 10000) pad |= RIGHT;
    if (y < -10000) pad |= UP;
    if (y > 10000) pad |= DOWN;
    return pad;
}

static unsigned read_pad(void)
{
    const Uint8 *keys = SDL_GetKeyboardState(NULL);
    unsigned pad = 0;
    for (size_t i = 0; i < SDL_arraysize(buttons); ++i) {
        if (keys[buttons[i].key] || (gpio && read_gpio(buttons[i].pin) != idle[i]))
            pad |= buttons[i].mask;
    }
    int axes[HW_STICK_AXES];
    hw_read_sticks(axes);
    for (int stick = 0; stick < HW_STICK_AXES; stick += 2) {
        if (axes[stick] < 81) pad |= LEFT;
        if (axes[stick] > 175) pad |= RIGHT;
        if (axes[stick + 1] < 81) pad |= UP;
        if (axes[stick + 1] > 175) pad |= DOWN;
    }
    return pad | read_controller();
}

static void scanline(void *context, int y, const uint8_t *line)
{
    (void)context;
    for (int x = 0; x < WIDTH; ++x) pixels[y][x] = nes_rgb565[line[x] & 63];
}

static void text(int x, int y, const char *label, uint16_t color, int scale)
{
    for (; *label && x + 5 * scale <= WIDTH; ++label, x += 6 * scale) {
        unsigned char c = (unsigned char)*label;
        if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
        if (c < 32 || c > 126) c = '?';
        const uint8_t *glyph = font5x7[c - 32];
        for (int row = 0; row < 7; ++row)
            for (int col = 0; col < 5; ++col)
                if (glyph[row] & (1u << (4 - col)))
                    for (int dy = 0; dy < scale; ++dy)
                        for (int dx = 0; dx < scale; ++dx)
                            pixels[y + row * scale + dy][x + col * scale + dx] = color;
    }
}

static void menu(unsigned selected, int error)
{
    for (int y = 0; y < HEIGHT; ++y)
        for (int x = 0; x < WIDTH; ++x) pixels[y][x] = 0x10a4;
    text(18, 20, "NES", 0xffff, 3);
    unsigned first = selected >= 7 ? selected - 6 : 0;
    for (unsigned i = first; i < SDL_arraysize(roms) && i < first + 7; ++i) {
        int y = 52 + 17 * (i - first);
        if (i == selected) text(12, y, ">", 0x5eff, 1);
        text(24, y, roms[i].label, i == selected ? 0x5eff : 0xffff, 1);
    }
    text(18, 182, error ? "IMPOSSIBILE CARICARE LA ROM" : "CROCE: RIPRENDI   START: NUOVA", 0xffff, 1);
    text(18, 202, "TRIANGOLO: INDIETRO", 0xffff, 1);
}

static void present(SDL_Renderer *renderer, SDL_Texture *texture, int rotated)
{
    int w, h;
    if (SDL_GetRendererOutputSize(renderer, &w, &h) != 0) return;
    int rotate_frame = rotated && h > w;
    int width = SDL_min(rotate_frame ? h : w,
                        (rotate_frame ? w : h) * 16 / 9);
    int height = width * 9 / 16;
    SDL_Rect dest = {(w - width) / 2, (h - height) / 2, width, height};
    SDL_UpdateTexture(texture, NULL, pixels, sizeof(pixels[0]));
    SDL_RenderClear(renderer);
    SDL_RenderCopyEx(renderer, texture, NULL, &dest, rotate_frame ? 90 : 0, NULL, SDL_FLIP_NONE);
    fps_overlay(renderer);
    SDL_RenderPresent(renderer);
}

static void queue_sound(SDL_AudioDeviceID audio)
{
    int16_t mono[AUDIO_RATE / 50 + 1];
    int count = nes_apu_frame(&nes, mono, AUDIO_RATE, nes.frames % 60);
    if (!audio || SDL_GetQueuedAudioSize(audio) > 4 * AUDIO_RATE / 10) return;
    int16_t stereo[2 * SDL_arraysize(mono)];
    for (int i = 0; i < count; ++i)
        stereo[2 * i] = stereo[2 * i + 1] = mono[i];
    SDL_QueueAudio(audio, stereo, count * 2 * sizeof(*stereo));
}

int main(void)
{
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) goto fail;
    int rotated = SDL_strcasecmp(SDL_GetCurrentVideoDriver(), "kmsdrm") == 0;
    SDL_Window *window = SDL_CreateWindow("NES", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                          640, 480, rotated ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    if (!window) goto fail;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_Renderer *renderer = SDL_CreateRenderer(window, -1, 0);
    if (!renderer) goto fail;
    SDL_Texture *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB565,
                                              SDL_TEXTUREACCESS_STREAMING, WIDTH, HEIGHT);
    if (!texture) goto fail;

    SDL_AudioSpec spec = {.freq = AUDIO_RATE, .format = AUDIO_S16SYS, .channels = 2, .samples = 1024};
    SDL_AudioDeviceID audio = 0;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0)
        audio = SDL_OpenAudioDevice(NULL, 0, &spec, NULL, 0);
    if (audio) SDL_PauseAudioDevice(audio, 0);
    else SDL_Log("NES: audio non disponibile: %s", SDL_GetError());
    SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER);
    open_hardware();
    save_init(SAVE_DIRECTORY);

    unsigned selected = 0, previous = 0;
    int playing = 0, running = 1, error = 0, back_held = 0;
    Uint64 clock = SDL_GetPerformanceFrequency(), deadline = SDL_GetPerformanceCounter();
    Uint32 next_save = 0;
    while (running && !save_quit) {
        SDL_Event event;
        while (SDL_PollEvent(&event))
            if (event.type == SDL_QUIT) running = 0;
        unsigned pad = read_pad();
        unsigned pressed = pad & ~previous;
        previous = pad;

        int back = pad & ROM_BACK;
        if (back && !back_held) {
            if (!playing) break;
            save_nes_progress();
            playing = 0;
            if (audio) SDL_ClearQueuedAudio(audio);
        } else if (!playing && !back) {
            unsigned count = SDL_arraysize(roms);
            if (pressed & UP) selected = (selected + count - 1) % count;
            if (pressed & DOWN) selected = (selected + 1) % count;
            if (pressed & (A | START)) {
                const uint8_t *data = roms[selected].start;
                error = nes_load(&nes, data, (uint32_t)(roms[selected].end - data));
                if (!error) {
                    playing = 1;
                    nes.is_pal = nes_guess_pal(data, roms[selected].label);
                    nes.line_cb = scanline;
                    restore_nes_progress(data, roms[selected].end - data, !(pressed & START));
                    next_save = SDL_GetTicks() + 30000;
                    SDL_Log("NES: %s, mapper %d", roms[selected].label, nes.mapper);
                }
            }
        }

        back_held = back;
        if (playing) {
            nes.pad = (uint8_t)pad;
            nes_frame(&nes, 1);
            queue_sound(audio);
            if (SDL_TICKS_PASSED(SDL_GetTicks(), next_save)) {
                save_nes_progress();
                next_save = SDL_GetTicks() + 30000;
            }
        } else menu(selected, error);
        present(renderer, texture, rotated);

        deadline += clock / (playing ? (nes.is_pal ? 50 : 60) : 60);
        Uint64 now = SDL_GetPerformanceCounter();
        if (deadline > now) SDL_Delay((Uint32)((deadline - now) * 1000 / clock));
        else if (now - deadline > clock / 15) deadline = now;
    }
    if (playing) save_nes_progress();
    if (controller) SDL_GameControllerClose(controller);
    if (audio) SDL_CloseAudioDevice(audio);
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;

fail:
    SDL_Log("NES: %s", SDL_GetError());
    SDL_Quit();
    return 1;
}
