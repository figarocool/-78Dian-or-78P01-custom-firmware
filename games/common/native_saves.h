#ifndef NATIVE_SAVES_H
#define NATIVE_SAVES_H

#include <signal.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static volatile sig_atomic_t save_quit;
static void save_request_quit(int sig)
{
    (void)sig;
    save_quit = 1;
}

static void save_init(const char *directory)
{
    mkdir("/persist/apps", 0755);
    mkdir(directory, 0755);
    struct sigaction action = { .sa_handler = save_request_quit };
    sigemptyset(&action.sa_mask);
    sigaction(SIGTERM, &action, NULL);
}

static uint64_t save_hash(const void *data, size_t size)
{
    const uint8_t *bytes = data;
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < size; i++)
        hash = (hash ^ bytes[i]) * UINT64_C(1099511628211);
    return hash;
}

static bool save_read(const char *path, void *data, size_t size)
{
    if (!size) return false;
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    bool ok = fseek(file, 0, SEEK_END) == 0 && ftell(file) == (long)size &&
              fseek(file, 0, SEEK_SET) == 0 && fread(data, 1, size, file) == size;
    fclose(file);
    return ok;
}

static bool save_write(const char *path, const void *data, size_t size)
{
    if (!size) return false;
    char temporary[128];
    int length = snprintf(temporary, sizeof(temporary), "%s.XXXXXX", path);
    if (length < 0 || (size_t)length >= sizeof(temporary)) return false;
    int fd = mkstemp(temporary);
    if (fd < 0) return false;
    FILE *file = fdopen(fd, "wb");
    bool ok = file && fwrite(data, 1, size, file) == size &&
              fflush(file) == 0 && fsync(fd) == 0;
    if (file) ok = fclose(file) == 0 && ok;
    else close(fd);
    if (ok) ok = rename(temporary, path) == 0;
    if (!ok) {
        unlink(temporary);
        SDL_Log("Salvataggio non riuscito: %s", path);
    }
    return ok;
}

static void save_paths(const char *dir, uint64_t key, char ram[96], char state[96])
{
    snprintf(ram, 96, "%s/%016llx.srm", dir, (unsigned long long)key);
    snprintf(state, 96, "%s/%016llx.state-v1", dir, (unsigned long long)key);
}

#endif
