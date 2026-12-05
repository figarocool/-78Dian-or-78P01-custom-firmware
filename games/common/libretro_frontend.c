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
#include "native_saves.h"
#include "fps_overlay.h"
#ifdef DIRECT_DISC
#include <stdarg.h>
#else
#include "../nes/font5x7.h"
#endif

static unsigned now_ms(void)
{
    return SDL_GetTicks();
}

#include "mt6592_sticks.h"

enum { WIDTH = 256, HEIGHT = 240, TEXTURE_HEIGHT = 512, AUDIO_RATE = 44100, MAX_ROMS = 32 };
#ifdef DIRECT_DISC
enum { TEXTURE_WIDTH = 1024 };
#else
enum { TEXTURE_WIDTH = 512, DISC_ASPECT_X = 16, DISC_ASPECT_Y = 9 };
#endif
#define BUTTON(name) (1u << RETRO_DEVICE_ID_JOYPAD_##name)
enum {
    A = BUTTON(A), B = BUTTON(B), X = BUTTON(X), Y = BUTTON(Y),
    L = BUTTON(L), R = BUTTON(R), SELECT = BUTTON(SELECT), START = BUTTON(START),
    L2 = BUTTON(L2), R2 = BUTTON(R2),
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
#ifdef DIRECT_DISC
    if (SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16000) pad |= L2;
    if (SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000) pad |= R2;
#endif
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
#ifdef DIRECT_DISC
    if ((pad & SELECT) && (pad & (L | R))) {
        if (pad & L) pad |= L2;
        if (pad & R) pad |= R2;
        pad &= ~(SELECT | L | R);
    }
    if (keys[SDL_SCANCODE_Q]) pad |= L2;
    if (keys[SDL_SCANCODE_W]) pad |= R2;
#endif
    return pad | read_controller();
}

static SDL_Texture *texture;
static SDL_AudioStream *audio_stream;
static SDL_AudioDeviceID audio;
static SDL_Rect picture = {0, 0, WIDTH, HEIGHT};
static unsigned input;
static const char *rom_directory = ROM_DIRECTORY;
#ifndef DIRECT_DISC
static char roms[MAX_ROMS][256];
static unsigned rom_count;
static uint16_t pixels[HEIGHT][WIDTH];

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

#else
static const char *bios_directory;
static char direct_ram_path[96], direct_state_path[96], direct_meta_path[96];
static uint64_t direct_ram_checksum;

static void direct_save_progress(void)
{
    size_t ram_size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    const void *ram = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    if (ram && ram_size) {
        uint64_t sum = save_hash(ram, ram_size);
        if (sum != direct_ram_checksum && save_write(direct_ram_path, ram, ram_size)) direct_ram_checksum = sum;
    }
    size_t size = retro_serialize_size();
    void *state = size ? malloc(size) : NULL;
    if (state && retro_serialize(state, size)) save_write(direct_state_path, state, size);
    free(state);
}

static void direct_prepare_saves(const char *disc)
{
    uint64_t key = save_hash(disc, strlen(disc));
    char ram[96], state[96];
    save_paths(rom_directory, key, ram, state);
    SDL_strlcpy(direct_ram_path, ram, sizeof(direct_ram_path));
    SDL_strlcpy(direct_state_path, state, sizeof(direct_state_path));
    snprintf(direct_meta_path, sizeof(direct_meta_path), "%s/%016llx.game", rom_directory, (unsigned long long)key);
    FILE *meta = fopen(direct_meta_path, "wb");
    if (meta) { fputs(disc, meta); fclose(meta); }
}

static bool has_ps1_bios(const char *directory)
{
    DIR *dir = opendir(directory);
    if (!dir) return false;
    bool found = false;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        if (SDL_strncasecmp(entry->d_name, "scph", 4) &&
            SDL_strncasecmp(entry->d_name, "psxonpsp", 8))
            continue;
        char path[512];
        struct stat info;
        int n = snprintf(path, sizeof(path), "%s/%s", directory, entry->d_name);
        if (n > 0 && (size_t)n < sizeof(path) && !stat(path, &info) &&
            S_ISREG(info.st_mode) && info.st_size == 512 * 1024) {
            found = true;
            break;
        }
    }
    closedir(dir);
    return found;
}

static const char *find_ps1_bios_directory(void)
{
    static const char *const candidates[] = {
        "/mnt/internal/PS1/BIOS", "/mnt/sdcard/PS1/BIOS", "/mnt/internal/media/0/PS1/BIOS"
    };
    for (size_t i = 0; i < SDL_arraysize(candidates); i++)
        if (has_ps1_bios(candidates[i])) return candidates[i];
    return rom_directory;
}

static void core_log(enum retro_log_level level, const char *format, ...)
{
    if (level < RETRO_LOG_INFO) return;
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
}
#endif

static bool environment(unsigned command, void *data)
{
    switch (command) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        return *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_RGB565;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
#ifdef DIRECT_DISC
        *(const char **)data = bios_directory;
#else
        *(const char **)data = rom_directory;
#endif
        return true;
#ifdef DIRECT_DISC
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        ((struct retro_log_callback *)data)->log = core_log;
        return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *(const char **)data = rom_directory;
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        struct retro_variable *var = data;
        if (strcmp(var->key, "pcsx_rearmed_memcard1") == 0) var->value = "serial";
        else if (strcmp(var->key, "pcsx_rearmed_memcard2") == 0) var->value = "disabled";
        else { var->value = NULL; return false; }
        return true;
    }
#endif
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
        *(bool *)data = true;
        return true;
    default:
        return false;
    }
}

static void video_frame(const void *data, unsigned width, unsigned height, size_t pitch)
{
    if (!data || width > TEXTURE_WIDTH || height > TEXTURE_HEIGHT) return;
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

#ifndef DIRECT_DISC
static char ram_path[96], state_path[96];
static uint64_t ram_checksum;

static void save_rom_progress(void)
{
    size_t ram_size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    const void *ram = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    if (ram && ram_size) {
        uint64_t checksum = save_hash(ram, ram_size);
        if (checksum != ram_checksum && save_write(ram_path, ram, ram_size))
            ram_checksum = checksum;
    }
    size_t size = retro_serialize_size();
    void *state = size ? malloc(size) : NULL;
    if (state && retro_serialize(state, size)) save_write(state_path, state, size);
    free(state);
}

static bool load_rom(const char *directory, const char *name, bool resume)
{
    char path[512];
    int length = snprintf(path, sizeof(path), "%s/%s", directory, name);
    if (length < 0 || (size_t)length >= sizeof(path)) return false;
    struct retro_system_info info;
    retro_get_system_info(&info);
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    void *data = NULL;
    if (size > 0 && size <= 32 * 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0)
        data = malloc(size);
    bool read_ok = data && fread(data, 1, size, file) == (size_t)size;
    fclose(file);
    if (!read_ok) {
        free(data);
        return false;
    }
    save_paths(SAVE_DIRECTORY, save_hash(data, size), ram_path, state_path);
    struct retro_game_info game = {.path = path, .data = info.need_fullpath ? NULL : data,
                                   .size = info.need_fullpath ? 0 : (size_t)size};
    if (info.need_fullpath) { free(data); data = NULL; }
    bool loaded = retro_load_game(&game);
    free(data);
    if (loaded) {
        if (resume) {
            size_t state_size = retro_serialize_size();
            void *state = state_size ? malloc(state_size) : NULL;
            if (state && save_read(state_path, state, state_size) &&
                !retro_unserialize(state, state_size))
                retro_reset();
            free(state);
        }
        size_t ram_size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
        void *ram = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
        if (ram && ram_size) {
            save_read(ram_path, ram, ram_size);
            ram_checksum = save_hash(ram, ram_size);
        }
    }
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
    text(18, 182, error ? "IMPOSSIBILE CARICARE LA ROM" : "CROCE: RIPRENDI   START: NUOVA", 0xffff, 1);
    text(18, 202, "L + R + START: INDIETRO", 0xffff, 1);
    video_frame(pixels, WIDTH, HEIGHT, sizeof(pixels[0]));
}

#endif

static void present(SDL_Renderer *renderer, bool rotated)
{
    int w, h;
    if (SDL_GetRendererOutputSize(renderer, &w, &h) != 0) return;
    /* KMS may expose the native portrait panel or an already-landscape
     * drawable. Rotate only the former; rotating both produces a tiny image. */
    int rotate_frame = rotated && h > w;
    int width = SDL_min(rotate_frame ? h : w,
                        (rotate_frame ? w : h) * DISC_ASPECT_X / DISC_ASPECT_Y);
    int height = width * DISC_ASPECT_Y / DISC_ASPECT_X;
    SDL_Rect dest = {(w - width) / 2, (h - height) / 2, width, height};
    SDL_RenderClear(renderer);
    SDL_RenderCopyEx(renderer, texture, &picture, &dest, rotate_frame ? 90 : 0, NULL, SDL_FLIP_NONE);
    fps_overlay(renderer);
    SDL_RenderPresent(renderer);
}

static void stop_rom(void)
{
#ifdef DIRECT_DISC
    direct_save_progress();
#else
    save_rom_progress();
#endif
    retro_unload_game();
    if (audio_stream) SDL_FreeAudioStream(audio_stream);
    audio_stream = NULL;
    if (audio) SDL_ClearQueuedAudio(audio);
}

int main(int argc, char **argv)
{
#ifdef DIRECT_DISC
    if (argc != 2) return 1;
    save_init(rom_directory);
    direct_prepare_saves(argv[1]);
    bios_directory = find_ps1_bios_directory();
#else
    save_init(SAVE_DIRECTORY);
    if (argc > 1) rom_directory = argv[1];
    rom_count = scan_roms(rom_directory);
#endif
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) goto fail;
    bool rotated = SDL_strcasecmp(SDL_GetCurrentVideoDriver(), "kmsdrm") == 0;
    SDL_Window *window = SDL_CreateWindow(SYSTEM_NAME, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                          640, 360, rotated ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    if (!window) goto fail;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_Renderer *renderer = SDL_CreateRenderer(window, -1, 0);
    if (!renderer) goto fail;
    texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING,
                               TEXTURE_WIDTH, TEXTURE_HEIGHT);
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

    bool running = true;
#ifdef DIRECT_DISC
    struct retro_game_info game = { .path = argv[1] };
    bool playing = retro_load_game(&game);
    if (!playing) {
        SDL_Log(SYSTEM_NAME ": impossibile caricare %s", argv[1]);
        running = false;
    }
    struct retro_system_av_info info;
    retro_get_system_av_info(&info);
    double fps = playing && info.timing.fps > 0 ? info.timing.fps : 60.0;
    if (playing && audio && info.timing.sample_rate > 0)
        audio_stream = SDL_NewAudioStream(AUDIO_S16SYS, 2, (int)info.timing.sample_rate,
                                          AUDIO_S16SYS, 2, AUDIO_RATE);
    if (playing) {
        size_t state_size = retro_serialize_size();
        void *state = state_size ? malloc(state_size) : NULL;
        if (state && save_read(direct_state_path, state, state_size)) retro_unserialize(state, state_size);
        free(state);
        size_t ram_size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
        void *ram = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
        if (ram && ram_size) { save_read(direct_ram_path, ram, ram_size); direct_ram_checksum = save_hash(ram, ram_size); }
    }
    Uint32 next_save = SDL_GetTicks() + 30000;
    int result = playing ? 0 : 1;
#else
    bool playing = false, back_held = false, error = false;
    unsigned selected = 0, previous = 0;
    double fps = 60.0;
    int result = 0;
    Uint32 next_save = SDL_GetTicks() + 30000;
#endif
    Uint64 clock = SDL_GetPerformanceFrequency(), deadline = SDL_GetPerformanceCounter();
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event))
            if (event.type == SDL_QUIT || (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE))
                running = false;
        if (!running || save_quit) break;
        input = read_pad();
#ifdef DIRECT_DISC
        retro_run();
        if (SDL_TICKS_PASSED(SDL_GetTicks(), next_save)) {
            direct_save_progress();
            next_save = SDL_GetTicks() + 30000;
        }
#else
        unsigned pressed = input & ~previous;
        previous = input;
        bool back = (input & (L | R | START)) == (L | R | START);
        if (back && !back_held) {
            if (!playing) break;
            stop_rom();
            playing = false;
        } else if (!playing && !back && rom_count) {
            if (pressed & UP) selected = (selected + rom_count - 1) % rom_count;
            if (pressed & DOWN) selected = (selected + 1) % rom_count;
            if (pressed & (A | B | START)) {
                playing = load_rom(rom_directory, roms[selected], !(pressed & START));
                error = !playing;
                if (playing) {
                    struct retro_system_av_info info;
                    retro_get_system_av_info(&info);
                    fps = info.timing.fps;
                    next_save = SDL_GetTicks() + 30000;
                    if (audio) audio_stream = SDL_NewAudioStream(AUDIO_S16SYS, 2, (int)info.timing.sample_rate,
                                                               AUDIO_S16SYS, 2, AUDIO_RATE);
                    SDL_Log(SYSTEM_NAME ": %s, %.2f fps", roms[selected], fps);
                }
            }
        }
        back_held = back;
        if (playing) {
            retro_run();
            if (SDL_TICKS_PASSED(SDL_GetTicks(), next_save)) {
                save_rom_progress();
                next_save = SDL_GetTicks() + 30000;
            }
        } else draw_menu(selected, error);
#endif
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
    return result;

fail:
    SDL_Log(SYSTEM_NAME ": %s", SDL_GetError());
    SDL_Quit();
    return 1;
}
