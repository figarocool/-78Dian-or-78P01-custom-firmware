#include <SDL.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static unsigned now_ms(void)
{
    return SDL_GetTicks();
}

#include "mt6592_sticks.h"

extern const unsigned char tyrian_assets[], tyrian_assets_end[];
extern int tyrian_main(int argc, char **argv);
static volatile uint32_t *gpio;
static volatile uint32_t *watchdog;

static const struct {
    unsigned pin;
    SDL_Scancode key;
} buttons[] = {
    {114, SDL_SCANCODE_UP}, {82, SDL_SCANCODE_DOWN},
    {83, SDL_SCANCODE_LEFT}, {81, SDL_SCANCODE_RIGHT},
    {167, SDL_SCANCODE_SPACE}, {92, SDL_SCANCODE_ESCAPE},
    {168, SDL_SCANCODE_RETURN}, {5, SDL_SCANCODE_P},
    {117, SDL_SCANCODE_LCTRL}, {118, SDL_SCANCODE_LALT},
    {11, SDL_SCANCODE_RETURN}, {74, SDL_SCANCODE_ESCAPE},
};

static int gpio_read(unsigned pin)
{
    return (gpio[(0x500 + (pin / 16) * 16) / 4] >> (pin % 16)) & 1;
}

static unsigned char idle[sizeof(buttons) / sizeof(buttons[0])];

static void open_hardware(void)
{
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) return;

    void *page = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, 0x10005000);
    if (page != MAP_FAILED) {
        gpio = page;
        for (size_t i = 0; i < sizeof(idle); ++i) idle[i] = gpio_read(buttons[i].pin);
    }
    page = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x10007000);
    if (page != MAP_FAILED) watchdog = page;
    page = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x11001000);
    if (page != MAP_FAILED) auxadc_mmio = page;
    close(fd);
}

static void read_stick_keys(unsigned char *pressed)
{
    static unsigned last_poll;
    static int axes[HW_STICK_AXES] = {128, 128, 128, 128};
    unsigned now = now_ms();
    if (now - last_poll >= 8) {
        hw_read_sticks(axes);
        last_poll = now;
    }

    // Pick the more deflected stick per axis to avoid opposing directions.
    int x = axes[0] - 128, y = axes[1] - 128;
    int right_x = axes[2] - 128, right_y = axes[3] - 128;
    if (abs(right_x) > abs(x)) x = right_x;
    if (abs(right_y) > abs(y)) y = right_y;
    pressed[SDL_SCANCODE_LEFT]  |= x < -47;
    pressed[SDL_SCANCODE_RIGHT] |= x > 47;
    pressed[SDL_SCANCODE_UP]    |= y < -47;
    pressed[SDL_SCANCODE_DOWN]  |= y > 47;
}

int __real_SDL_PollEvent(SDL_Event *event);
int __wrap_SDL_PollEvent(SDL_Event *event)
{
    if (watchdog) {
        watchdog[0] = 0x22000000;
        watchdog[2] = 0x1971;
    }
    if (gpio || auxadc_mmio) {
        static unsigned char previous[SDL_NUM_SCANCODES];
        unsigned char pressed[SDL_NUM_SCANCODES] = {0};
        if (gpio) {
            for (size_t i = 0; i < sizeof(idle); ++i)
                pressed[buttons[i].key] |= gpio_read(buttons[i].pin) != idle[i];
        }
        if (auxadc_mmio) read_stick_keys(pressed);

        for (size_t i = 0; i < sizeof(idle); ++i) {
            SDL_Scancode key = buttons[i].key;
            if (pressed[key] == previous[key]) continue;
            SDL_Event input = {0};
            input.type = pressed[key] ? SDL_KEYDOWN : SDL_KEYUP;
            input.key.state = pressed[key] ? SDL_PRESSED : SDL_RELEASED;
            input.key.keysym.scancode = key;
            input.key.keysym.sym = SDL_GetKeyFromScancode(key);
            SDL_PushEvent(&input);
            previous[key] = pressed[key];
        }
    }
    return __real_SDL_PollEvent(event);
}

static int phone_display(void)
{
    const char *driver = SDL_GetCurrentVideoDriver();
    return driver && SDL_strcasecmp(driver, "kmsdrm") == 0;
}

int __real_SDL_SetWindowFullscreen(SDL_Window *, Uint32);
int __wrap_SDL_SetWindowFullscreen(SDL_Window *window, Uint32 flags)
{
    return __real_SDL_SetWindowFullscreen(window, phone_display() ? SDL_WINDOW_FULLSCREEN_DESKTOP : flags);
}

int __real_SDL_RenderCopy(SDL_Renderer *, SDL_Texture *, const SDL_Rect *, const SDL_Rect *);
int __wrap_SDL_RenderCopy(SDL_Renderer *renderer, SDL_Texture *texture,
                          const SDL_Rect *source, const SDL_Rect *destination)
{
    if (!phone_display()) return __real_SDL_RenderCopy(renderer, texture, source, destination);

    int width, height;
    if (SDL_GetRendererOutputSize(renderer, &width, &height) != 0) return -1;
    // The phone panel is portrait. Fill its 16:9 area after rotation.
    int image_width = SDL_min(height, width * 16 / 9);
    int image_height = image_width * 9 / 16;
    SDL_Rect rect = {(width - image_width) / 2, (height - image_height) / 2,
                     image_width, image_height};
    return SDL_RenderCopyEx(renderer, texture, source, &rect, 90, NULL, SDL_FLIP_NONE);
}

static SDL_AudioSpec mono_audio;

static void stereo_audio_callback(void *userdata, Uint8 *stream, int length)
{
    const SDL_AudioSpec *mono = userdata;
    mono->callback(mono->userdata, stream, length / 2);

    // Expand the mono mix backwards so we can reuse the output buffer.
    Sint16 *samples = (Sint16 *)stream;
    for (int i = length / (2 * sizeof(*samples)) - 1; i >= 0; --i) {
        samples[2 * i + 1] = samples[i];
        samples[2 * i] = samples[i];
    }
}

SDL_AudioDeviceID __real_SDL_OpenAudioDevice(const char *, int,
                                           const SDL_AudioSpec *, SDL_AudioSpec *, int);
SDL_AudioDeviceID __wrap_SDL_OpenAudioDevice(const char *device, int capture,
                                           const SDL_AudioSpec *desired,
                                           SDL_AudioSpec *obtained, int changes)
{
    const char *driver = SDL_GetCurrentAudioDriver();
    if (capture || !driver || SDL_strcasecmp(driver, "alsa") != 0 ||
        desired->channels != 1 || desired->format != AUDIO_S16SYS || !desired->callback)
        return __real_SDL_OpenAudioDevice(device, capture, desired, obtained, changes);

    // Match the AFE playback configuration used by the firmware and SDLPoP.
    mono_audio = *desired;
    mono_audio.userdata = NULL;
    SDL_AudioSpec stereo = *desired;
    stereo.freq = 44100;
    stereo.channels = 2;
    stereo.callback = stereo_audio_callback;
    stereo.userdata = &mono_audio;

    SDL_AudioSpec actual;
    SDL_AudioDeviceID id = __real_SDL_OpenAudioDevice(device, 0, &stereo, &actual, 0);
    if (id && obtained) {
        *obtained = *desired;
        obtained->freq = actual.freq;
        obtained->samples = actual.samples;
        obtained->size = actual.size / 2;
        obtained->silence = actual.silence;
    }
    return id;
}

static int extract(const char *dir)
{
    if (mkdir(dir, 0755) != 0 && errno != EEXIST) return -1;
    char marker[256];
    snprintf(marker, sizeof(marker), "%s/.ready", dir);
    if (access(marker, F_OK) == 0) return 0;

    char archive[] = "/tmp/opentyrian-data.XXXXXX";
    int fd = mkstemp(archive);
    if (fd < 0) return -1;
    FILE *file = fdopen(fd, "wb");
    if (!file) {
        close(fd);
        unlink(archive);
        return -1;
    }
    size_t size = (size_t)(tyrian_assets_end - tyrian_assets);
    int written = fwrite(tyrian_assets, 1, size, file) == size;
    int closed = fclose(file) == 0;
    int result = -1;
    if (written && closed) {
        pid_t child = fork();
        if (child == 0) {
            execl("/bin/tar", "tar", "-xzf", archive, "-C", dir, (char *)NULL);
            _exit(127);
        }
        if (child > 0) {
            int status;
            pid_t done;
            do {
                done = waitpid(child, &status, 0);
            } while (done < 0 && errno == EINTR);
            if (done == child && WIFEXITED(status) && WEXITSTATUS(status) == 0) {
                int marker_fd = open(marker, O_WRONLY | O_CREAT, 0644);
                if (marker_fd >= 0) result = close(marker_fd);
            }
        }
    }
    unlink(archive);
    return result;
}

int main(int argc, char **argv)
{
    const char *base = "/persist/opentyrian";
    if (mkdir(base, 0755) != 0 && errno != EEXIST) base = "/tmp";
    char dir[128];
    snprintf(dir, sizeof(dir), "%s/tyrian-" TYRIAN_DATA_VERSION, base);
    if (extract(dir) != 0) {
        fprintf(stderr, "OpenTyrian: estrazione dei dati fallita in %s\n", dir);
        return EXIT_FAILURE;
    }
    setenv("XDG_CONFIG_HOME", base, 0);
    open_hardware();

    char *args[argc + 3];
    memcpy(args, argv, argc * sizeof(*args));
    args[argc] = "--data";
    args[argc + 1] = dir;
    args[argc + 2] = NULL;
    return tyrian_main(argc + 2, args);
}
