#include <SDL.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "libretro.h"
#include "frontend_profile.h"
#include "../nes/font5x7.h"

static unsigned now_ms(void)
{
    return SDL_GetTicks();
}

#include "mt6592_sticks.h"

enum { WIDTH = 256, HEIGHT = 240, TEXTURE_SIZE = 512, AUDIO_RATE = 44100, MAX_ROMS = 32 };
#define BUTTON(name) (1u << RETRO_DEVICE_ID_JOYPAD_##name)
enum {
    A = BUTTON(A), B = BUTTON(B), X = BUTTON(X), Y = BUTTON(Y),
    L = BUTTON(L), R = BUTTON(R), SELECT = BUTTON(SELECT), START = BUTTON(START),
    UP = BUTTON(UP), DOWN = BUTTON(DOWN), LEFT = BUTTON(LEFT), RIGHT = BUTTON(RIGHT)
};

static const struct {
    unsigned pin;
    SDL_Scancode key;
    unsigned mask;
} buttons[] = {
    {167, SDL_SCANCODE_Z, FACE_SOUTH}, {168, SDL_SCANCODE_X, FACE_WEST},
    {92, SDL_SCANCODE_C, A}, {5, SDL_SCANCODE_V, X},
    {117, SDL_SCANCODE_A, L}, {118, SDL_SCANCODE_S, R},
    {74, SDL_SCANCODE_RSHIFT, SELECT}, {11, SDL_SCANCODE_RETURN, START},
    {114, SDL_SCANCODE_UP, UP}, {82, SDL_SCANCODE_DOWN, DOWN},
    {83, SDL_SCANCODE_LEFT, LEFT}, {81, SDL_SCANCODE_RIGHT, RIGHT},
};

static volatile uint32_t *gpio;
static unsigned idle[SDL_arraysize(buttons)];
static uint16_t pixels[HEIGHT][WIDTH];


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
        {SDL_CONTROLLER_BUTTON_A, FACE_SOUTH}, {SDL_CONTROLLER_BUTTON_X, FACE_WEST},
        {SDL_CONTROLLER_BUTTON_B, A}, {SDL_CONTROLLER_BUTTON_Y, X},
        {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, L}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, R}, {SDL_CONTROLLER_BUTTON_BACK, SELECT},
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

static char roms[MAX_ROMS][256];
static unsigned rom_count;
static SDL_Texture *texture;
static SDL_AudioStream *audio_stream;
static SDL_AudioDeviceID audio;
static SDL_Rect picture = {0, 0, WIDTH, HEIGHT};
static unsigned input;
static const char *rom_directory = ROM_DIRECTORY;

static unsigned scan_roms(const char *directory)
{
    DIR *dir = opendir(directory);
    if (!dir) return 0;
    struct dirent *entry;
    unsigned count = 0;
    while (count < MAX_ROMS && (entry = readdir(dir))) {
        const char *suffix = strrchr(entry->d_name, '.');
        if (suffix && (SDL_strcasecmp(suffix, ROM_EXTENSION) == 0 || SDL_strcasecmp(suffix, ROM_ALTERNATIVE) == 0)) {
            SDL_strlcpy(roms[count], entry->d_name, sizeof(roms[count]));
            ++count;
        }
    }
    closedir(dir);
    return count;
}

static bool environment(unsigned command, void *data)
{
    switch (command) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        return *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_RGB565;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        *(const char **)data = rom_directory;
        return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
        *(bool *)data = true;
        return true;
    default:
        return false;
    }
}

static void video_frame(const void *data, unsigned width, unsigned height, size_t pitch)
{
    if (!data || width > TEXTURE_SIZE || height > TEXTURE_SIZE) return;
    picture.w = width;
    picture.h = height;
    SDL_UpdateTexture(texture, &picture, data, (int)pitch);
}

static size_t sound(const int16_t *data, size_t frames)
{
    if (!audio_stream) return frames;
    SDL_AudioStreamPut(audio_stream, data, frames * 2 * sizeof(*data));
    int16_t converted[2048];
    while (SDL_AudioStreamAvailable(audio_stream) > 0) {
        int n = SDL_AudioStreamGet(audio_stream, converted, sizeof(converted));
        if (n <= 0) break;
        if (SDL_GetQueuedAudioSize(audio) < AUDIO_RATE * sizeof(int16_t) / 4)
            SDL_QueueAudio(audio, converted, n);
    }
    return frames;
}

static void sample(int16_t left, int16_t right)
{
    int16_t pair[] = {left, right};
    sound(pair, 1);
}

static void input_poll(void) {}

static int16_t input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
    if (port || device != RETRO_DEVICE_JOYPAD || index || id > RETRO_DEVICE_ID_JOYPAD_R3)
        return 0;
    return (input >> id) & 1;
}

static bool load_rom(const char *directory, const char *name)
{
    char path[512];
    int length = snprintf(path, sizeof(path), "%s/%s", directory, name);
    if (length < 0 || (size_t)length >= sizeof(path)) return false;
    struct retro_system_info info;
    retro_get_system_info(&info);
    if (info.need_fullpath) {
        struct retro_game_info game = {.path = path};
        return retro_load_game(&game);
    }
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    void *data = NULL;
    if (size > 0 && size <= 16 * 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0)
        data = malloc(size);
    bool loaded = false;
    if (data && fread(data, 1, size, file) == (size_t)size) {
        struct retro_game_info game = {.path = path, .data = data, .size = size};
        loaded = retro_load_game(&game);
    }
    free(data);
    fclose(file);
    return loaded;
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

static void draw_menu(unsigned selected, bool error)
{
    for (int y = 0; y < HEIGHT; ++y)
        for (int x = 0; x < WIDTH; ++x) pixels[y][x] = 0x10a4;
    text(18, 20, SYSTEM_NAME, 0xffff, 3);
    unsigned first = selected >= 7 ? selected - 6 : 0;
    for (unsigned i = first; i < rom_count && i < first + 7; ++i) {
        int y = 52 + 17 * (i - first);
        if (i == selected) text(12, y, ">", 0x5eff, 1);
        text(24, y, roms[i], i == selected ? 0x5eff : 0xffff, 1);
    }
    if (!rom_count) text(18, 68, "COPIA LE ROM IN ROMS/" SYSTEM_NAME, 0xffff, 1);
    text(18, 182, error ? "IMPOSSIBILE CARICARE LA ROM" : "CROCE O START: GIOCA", 0xffff, 1);
    text(18, 202, "SELECT + START: INDIETRO", 0xffff, 1);
    video_frame(pixels, WIDTH, HEIGHT, sizeof(pixels[0]));
}

static void present(SDL_Renderer *renderer, bool rotated)
{
    int w, h;
    if (SDL_GetRendererOutputSize(renderer, &w, &h) != 0) return;
    int width = SDL_min(rotated ? h : w, (rotated ? w : h) * 16 / 9);
    int height = width * 9 / 16;
    SDL_Rect dest = {(w - width) / 2, (h - height) / 2, width, height};
    SDL_RenderClear(renderer);
    SDL_RenderCopyEx(renderer, texture, &picture, &dest, rotated ? 90 : 0, NULL, SDL_FLIP_NONE);
    SDL_RenderPresent(renderer);
}

static void stop_rom(void)
{
    retro_unload_game();
    if (audio_stream) SDL_FreeAudioStream(audio_stream);
    audio_stream = NULL;
    if (audio) SDL_ClearQueuedAudio(audio);
}

int main(int argc, char **argv)
{
    if (argc > 1) rom_directory = argv[1];
    rom_count = scan_roms(rom_directory);
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) goto fail;
    bool rotated = SDL_strcasecmp(SDL_GetCurrentVideoDriver(), "kmsdrm") == 0;
    SDL_Window *window = SDL_CreateWindow(SYSTEM_NAME, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                          640, 360, rotated ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    if (!window) goto fail;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_Renderer *renderer = SDL_CreateRenderer(window, -1, 0);
    if (!renderer) goto fail;
    texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING,
                               TEXTURE_SIZE, TEXTURE_SIZE);
    if (!texture) goto fail;

    SDL_AudioSpec spec = {.freq = AUDIO_RATE, .format = AUDIO_S16SYS, .channels = 2, .samples = 1024};
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0)
        audio = SDL_OpenAudioDevice(NULL, 0, &spec, NULL, 0);
    if (audio) SDL_PauseAudioDevice(audio, 0);
    else SDL_Log(SYSTEM_NAME ": audio non disponibile: %s", SDL_GetError());

    SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER);
    open_hardware();
    retro_set_environment(environment);
    retro_set_video_refresh(video_frame);
    retro_set_audio_sample(sample);
    retro_set_audio_sample_batch(sound);
    retro_set_input_poll(input_poll);
    retro_set_input_state(input_state);
    retro_init();

    bool running = true, playing = false, back_held = false, error = false;
    unsigned selected = 0, previous = 0;
    double fps = 60.0;
    Uint64 clock = SDL_GetPerformanceFrequency(), deadline = SDL_GetPerformanceCounter();
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event))
            if (event.type == SDL_QUIT || (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE))
                running = false;
        input = read_pad();
        unsigned pressed = input & ~previous;
        previous = input;
        bool back = (input & (SELECT | START)) == (SELECT | START);
        if (back && !back_held) {
            if (!playing) break;
            stop_rom();
            playing = false;
        } else if (!playing && !back && rom_count) {
            if (pressed & UP) selected = (selected + rom_count - 1) % rom_count;
            if (pressed & DOWN) selected = (selected + 1) % rom_count;
            if (pressed & (A | B | START)) {
                playing = load_rom(rom_directory, roms[selected]);
                error = !playing;
                if (playing) {
                    struct retro_system_av_info info;
                    retro_get_system_av_info(&info);
                    fps = info.timing.fps;
                    if (audio) audio_stream = SDL_NewAudioStream(AUDIO_S16SYS, 2, (int)info.timing.sample_rate,
                                                               AUDIO_S16SYS, 2, AUDIO_RATE);
                    SDL_Log(SYSTEM_NAME ": %s, %.2f fps", roms[selected], fps);
                }
            }
        }
        back_held = back;
        if (playing) retro_run();
        else draw_menu(selected, error);
        present(renderer, rotated);
        deadline += (Uint64)(clock / (playing ? fps : 60.0));
        Uint64 now = SDL_GetPerformanceCounter();
        if (deadline > now) SDL_Delay((Uint32)((deadline - now) * 1000 / clock));
        else if (now - deadline > clock / 15) deadline = now;
    }
    if (playing) stop_rom();
    retro_deinit();
    if (controller) SDL_GameControllerClose(controller);
    if (audio) SDL_CloseAudioDevice(audio);
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;

fail:
    SDL_Log(SYSTEM_NAME ": %s", SDL_GetError());
    SDL_Quit();
    return 1;
}
