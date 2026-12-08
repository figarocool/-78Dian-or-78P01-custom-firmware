/*
 * md1_fsd.c - Open-source MediaTek CCCI FS proxy daemon for MT6592 MD1.
 *
 * Bridges MD1's /dev/ccci_fs requests (UTF-16LE Z:\NVRAM\... paths) to
 * /persist/nvram/md/... so the modem can read its IMEI and RF calibration.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define CCCI_FS_IOC_MAGIC       'K'
#define CCCI_FS_IOCTL_GET_INDEX _IO(CCCI_FS_IOC_MAGIC, 1)
#define CCCI_FS_IOCTL_SEND      _IOR(CCCI_FS_IOC_MAGIC, 2, unsigned int)
#define CCCI_FS_MAX_BUF_SIZE    16384
#define CCCI_FS_MAX_BUFFERS     5

#define FS_OP_OPEN              0x1001u
#define FS_OP_SEEK              0x1002u
#define FS_OP_READ              0x1003u
#define FS_OP_WRITE             0x1004u
#define FS_OP_CLOSE             0x1005u
#define FS_OP_CLOSEALL          0x1006u
#define FS_OP_CREATEDIR         0x1007u
#define FS_OP_REMOVEDIR         0x1008u
#define FS_OP_GETFILESIZE       0x1009u
#define FS_OP_GETFOLDERSIZE     0x100Au
#define FS_OP_RENAME            0x100Bu
#define FS_OP_MOVE              0x100Cu
#define FS_OP_COUNT             0x100Du
#define FS_OP_GETDISKINFO       0x100Eu
#define FS_OP_DELETE            0x100Fu
#define FS_OP_GETATTR           0x1010u
#define FS_OP_OPENHINT          0x1011u
#define FS_OP_FINDFIRST         0x1012u
#define FS_OP_FINDNEXT          0x1013u
#define FS_OP_FINDCLOSE         0x1014u
#define FS_OP_GETCLUSTERSIZE    0x1015u
#define FS_OP_SHUTDOWN          0x1018u
#define FS_OP_GETDRIVE          0x101Au
#define FS_API_RESP_ID          0xFFFF0000u

#define FS_NO_ERROR             0
#define FS_FILE_NOT_FOUND       (-9)
#define FS_PATH_NOT_FOUND       (-19)
#define FS_NO_MORE_FILES        (-44)
#define FS_GENERAL_FAILURE      (-1)

struct ccci_fs_slot {
    uint32_t fs_ops;
    uint8_t  buffer[CCCI_FS_MAX_BUF_SIZE];
};

#define MAX_HANDLES 128
static int handles[MAX_HANDLES];

#define MAX_FINDS 16
struct find_ctx {
    DIR *dir;
    char dirpath[320];
    char pattern[128];
};
static struct find_ctx finds[MAX_FINDS];

static uint32_t tlv_reply3(uint8_t *buf, int32_t ret, const void *d1, uint32_t l1, const void *d2, uint32_t l2) {
    uint32_t *u = (uint32_t *)buf;
    u[0] = 3;
    u[1] = 4;
    u[2] = (uint32_t)ret;
    u[3] = l1;
    uint32_t off = 16;
    if (l1 && d1) memcpy(buf + off, d1, l1);
    off += (l1 + 3u) & ~3u;
    *(uint32_t *)(buf + off) = l2;
    off += 4;
    if (l2 && d2) memcpy(buf + off, d2, l2);
    off += (l2 + 3u) & ~3u;
    return off;
}

static int find_next_match(struct find_ctx *fc, uint8_t dos_entry[52], uint8_t *u16_name, uint32_t max_chars) {
    struct dirent *de;
    while ((de = readdir(fc->dir)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        if (fc->pattern[0] && fnmatch(fc->pattern, de->d_name, FNM_CASEFOLD) != 0) continue;
        memset(dos_entry, 0, 52);
        char full[512];
        snprintf(full, sizeof(full), "%s/%s", fc->dirpath, de->d_name);
        struct stat st;
        if (stat(full, &st) == 0) {
            dos_entry[11] = S_ISDIR(st.st_mode) ? 0x10 : 0x20;
            uint32_t fsz = (uint32_t)st.st_size;
            memcpy(dos_entry + 28, &fsz, 4);
        }
        uint32_t n = 0;
        for (; de->d_name[n] && n < max_chars; n++) {
            u16_name[n * 2] = (uint8_t)de->d_name[n];
            u16_name[n * 2 + 1] = 0;
        }
        u16_name[n * 2] = 0;
        u16_name[n * 2 + 1] = 0;
        return 1;
    }
    return 0;
}

static void mkdir_p(const char *path) {
    char tmp[256];
    snprintf(tmp, sizeof(tmp), "%s", path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = 0;
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
    mkdir(tmp, 0755);
}

/* NVRAM root; a marker file switches to an empty RAM copy for diagnostics. */
static const char *nv_root = "/persist/nvram/md";

/* Convert MD1 UTF-16LE path (e.g. "Z:\NVRAM\NVD_IMEI\MP0B_001") -> "/persist/nvram/md/NVRAM/..." */
static void md_path_to_linux(const uint8_t *u16, uint32_t u16_bytes, char *out, size_t cap) {
    char ascii[256];
    size_t n = 0;
    for (uint32_t i = 0; i + 1 < u16_bytes && n < sizeof(ascii) - 1; i += 2) {
        uint16_t ch = (uint16_t)(u16[i] | (u16[i + 1] << 8));
        if (ch == 0) break;
        if (ch == '\\') ch = '/';
        if (ch >= 32 && ch < 127) ascii[n++] = (char)ch;
    }
    ascii[n] = 0;
    const char *p = ascii;
    if (p[0] && p[1] == ':') p += 2;
    while (*p == '/') p++;
    snprintf(out, cap, "%s/%s", nv_root, p);
}

/* TLV helpers inside slot->buffer: [u32 pkt_num][u32 len0][data0...][u32 len1][data1...] */
static const uint8_t *tlv_get(const uint8_t *buf, uint32_t idx, uint32_t *out_len) {
    uint32_t cnt = *(const uint32_t *)buf;
    if (idx >= cnt) return NULL;
    uint32_t off = 4;
    for (uint32_t i = 0; i <= idx; i++) {
        if (off + 4 > CCCI_FS_MAX_BUF_SIZE) return NULL;
        uint32_t l = *(const uint32_t *)(buf + off);
        off += 4;
        if (off + l > CCCI_FS_MAX_BUF_SIZE) return NULL;
        if (i == idx) { *out_len = l; return buf + off; }
        off += (l + 3u) & ~3u;
    }
    return NULL;
}

static uint32_t tlv_reply1(uint8_t *buf, int32_t ret) {
    uint32_t *u = (uint32_t *)buf;
    u[0] = 1;
    u[1] = 4;
    u[2] = (uint32_t)ret;
    return 12;
}

static uint32_t tlv_reply2(uint8_t *buf, int32_t ret, const void *d1, uint32_t l1) {
    uint32_t *u = (uint32_t *)buf;
    u[0] = 2;
    u[1] = 4;
    u[2] = (uint32_t)ret;
    u[3] = l1;
    if (l1 && d1) memcpy(buf + 16, d1, l1);
    return 16u + ((l1 + 3u) & ~3u);
}

static FILE *logf = NULL;

static uint32_t handle_slot(struct ccci_fs_slot *slot) {
    uint32_t op = slot->fs_ops;
    uint8_t *b = slot->buffer;
    uint32_t l0 = 0, l1 = 0, l2 = 0;
    uint32_t rlen = 12;

    if (logf) { fprintf(logf, "op=0x%04x\n", op); fflush(logf); }

    if (op == FS_OP_OPEN || op == FS_OP_OPENHINT) {
        const uint8_t *p0 = tlv_get(b, 0, &l0);
        const uint8_t *p1 = tlv_get(b, 1, &l1);
        uint8_t hint[8] = {0};
        if (!p0 || !p1 || l1 < 4) {
            rlen = (op == FS_OP_OPENHINT) ? tlv_reply2(b, FS_GENERAL_FAILURE, hint, 8) : tlv_reply1(b, FS_GENERAL_FAILURE);
            goto done;
        }
        char path[320];
        md_path_to_linux(p0, l0, path, sizeof(path));
        uint32_t flag = *(const uint32_t *)p1;
        int oflag = O_RDWR;
        if (flag & 0x00000100u) oflag = O_RDONLY; /* FS_READ_ONLY */
        if (flag & 0x00010000u) oflag |= O_CREAT; /* FS_CREATE */
        if (flag & 0x00020000u) oflag |= O_CREAT | O_TRUNC; /* FS_CREATE_ALWAYS */
        if (oflag & O_CREAT) {
            char dir[320];
            snprintf(dir, sizeof(dir), "%s", path);
            char *sl = strrchr(dir, '/');
            if (sl) { *sl = 0; mkdir_p(dir); }
        }
        int fd = open(path, oflag, 0644);
        if (logf) { fprintf(logf, "  OPEN(%x) %s flag=0x%x -> fd=%d\n", op, path, flag, fd); fflush(logf); }
        if (fd < 0) {
            rlen = (op == FS_OP_OPENHINT) ? tlv_reply2(b, FS_FILE_NOT_FOUND, hint, 8) : tlv_reply1(b, FS_FILE_NOT_FOUND);
            goto done;
        }
        int h = -1;
        for (int i = 1; i < MAX_HANDLES; i++) if (handles[i] < 0) { handles[i] = fd; h = i; break; }
        if (h < 0) {
            close(fd);
            rlen = (op == FS_OP_OPENHINT) ? tlv_reply2(b, FS_GENERAL_FAILURE, hint, 8) : tlv_reply1(b, FS_GENERAL_FAILURE);
            goto done;
        }
        rlen = (op == FS_OP_OPENHINT) ? tlv_reply2(b, h, hint, 8) : tlv_reply1(b, h);
    } else if (op == FS_OP_FINDFIRST) {
        const uint8_t *p0 = tlv_get(b, 0, &l0);
        const uint8_t *p3 = tlv_get(b, 3, &l2);
        uint32_t max_bytes = (p3 && l2 >= 4) ? *(const uint32_t *)p3 : 64;
        if (max_bytes < 4) max_bytes = 4;
        if (max_bytes > 512) max_bytes = 512;
        uint32_t max_chars = (max_bytes / 2u) - 1u;
        uint8_t dos[52] = {0};
        uint8_t u16[520] = {0};
        uint32_t u16_len = max_bytes;
        char path[320];
        if (!p0) { rlen = tlv_reply3(b, FS_NO_MORE_FILES, dos, 52, u16, 2); goto done; }
        md_path_to_linux(p0, l0, path, sizeof(path));
        if (logf) { fprintf(logf, "  FINDFIRST %s max_bytes=%u\n", path, max_bytes); fflush(logf); }
        char *sl = strrchr(path, '/');
        char dirpath[320], pat[128] = "*";
        snprintf(dirpath, sizeof(dirpath), "%s", nv_root);
        if (sl) {
            *sl = 0;
            snprintf(dirpath, sizeof(dirpath), "%s", path);
            snprintf(pat, sizeof(pat), "%s", sl + 1);
        }
        DIR *d = opendir(dirpath);
        if (!d) { rlen = tlv_reply3(b, FS_NO_MORE_FILES, dos, 52, u16, 2); goto done; }
        int fh = -1;
        for (int i = 1; i < MAX_FINDS; i++) if (!finds[i].dir) { fh = i; break; }
        if (fh < 0) { closedir(d); rlen = tlv_reply3(b, FS_NO_MORE_FILES, dos, 52, u16, 2); goto done; }
        finds[fh].dir = d;
        snprintf(finds[fh].dirpath, sizeof(finds[fh].dirpath), "%s", dirpath);
        snprintf(finds[fh].pattern, sizeof(finds[fh].pattern), "%s", pat);
        if (find_next_match(&finds[fh], dos, u16, max_chars)) {
            uint32_t n = 0;
            while (n < max_chars && (u16[n*2] || u16[n*2+1])) n++;
            u16_len = (n + 1u) * 2u;
            if (u16_len > max_bytes) u16_len = max_bytes;
            rlen = tlv_reply3(b, fh, dos, 52, u16, u16_len);
        } else {
            closedir(d);
            finds[fh].dir = NULL;
            rlen = tlv_reply3(b, FS_NO_MORE_FILES, dos, 52, u16, 2);
        }
    } else if (op == FS_OP_FINDNEXT) {
        const uint8_t *p0 = tlv_get(b, 0, &l0);
        const uint8_t *p1 = tlv_get(b, 1, &l1);
        int fh = (p0 && l0 >= 4) ? *(const int32_t *)p0 : -1;
        uint32_t max_bytes = (p1 && l1 >= 4) ? *(const uint32_t *)p1 : 64;
        if (max_bytes < 4) max_bytes = 4;
        if (max_bytes > 512) max_bytes = 512;
        uint32_t max_chars = (max_bytes / 2u) - 1u;
        uint8_t dos[52] = {0};
        uint8_t u16[520] = {0};
        if (fh > 0 && fh < MAX_FINDS && finds[fh].dir && find_next_match(&finds[fh], dos, u16, max_chars)) {
            uint32_t n = 0;
            while (n < max_chars && (u16[n*2] || u16[n*2+1])) n++;
            uint32_t u16_len = (n + 1u) * 2u;
            if (u16_len > max_bytes) u16_len = max_bytes;
            rlen = tlv_reply3(b, FS_NO_ERROR, dos, 52, u16, u16_len);
        } else {
            rlen = tlv_reply3(b, FS_NO_MORE_FILES, dos, 52, u16, 2);
        }
    } else if (op == FS_OP_FINDCLOSE) {
        const uint8_t *p0 = tlv_get(b, 0, &l0);
        int fh = (p0 && l0 >= 4) ? *(const int32_t *)p0 : -1;
        if (fh > 0 && fh < MAX_FINDS && finds[fh].dir) {
            closedir(finds[fh].dir);
            finds[fh].dir = NULL;
        }
        rlen = tlv_reply1(b, FS_NO_ERROR);
    } else if (op == FS_OP_CLOSE) {
        const uint8_t *p0 = tlv_get(b, 0, &l0);
        int h = (p0 && l0 >= 4) ? *(const int32_t *)p0 : -1;
        if (h > 0 && h < MAX_HANDLES && handles[h] >= 0) { close(handles[h]); handles[h] = -1; }
        rlen = tlv_reply1(b, FS_NO_ERROR);
    } else if (op == FS_OP_CLOSEALL) {
        for (int i = 1; i < MAX_HANDLES; i++) if (handles[i] >= 0) { close(handles[i]); handles[i] = -1; }
        rlen = tlv_reply1(b, FS_NO_ERROR);
    } else if (op == FS_OP_READ) {
        const uint8_t *p0 = tlv_get(b, 0, &l0);
        const uint8_t *p1 = tlv_get(b, 1, &l1);
        int h = (p0 && l0 >= 4) ? *(const int32_t *)p0 : -1;
        uint32_t req = (p1 && l1 >= 4) ? *(const uint32_t *)p1 : 0;
        uint32_t nread = 0;
        if (h <= 0 || h >= MAX_HANDLES || handles[h] < 0) {
            rlen = tlv_reply3(b, FS_GENERAL_FAILURE, &nread, 4, NULL, 0);
            goto done;
        }
        if (req > CCCI_FS_MAX_BUF_SIZE - 64) req = CCCI_FS_MAX_BUF_SIZE - 64;
        static uint8_t rtmp[CCCI_FS_MAX_BUF_SIZE];
        ssize_t n = read(handles[h], rtmp, req);
        if (n < 0) {
            rlen = tlv_reply3(b, FS_GENERAL_FAILURE, &nread, 4, NULL, 0);
        } else {
            nread = (uint32_t)n;
            rlen = tlv_reply3(b, FS_NO_ERROR, &nread, 4, rtmp, nread);
        }
    } else if (op == FS_OP_WRITE) {
        const uint8_t *p0 = tlv_get(b, 0, &l0);
        const uint8_t *p1 = tlv_get(b, 1, &l1);
        const uint8_t *p2 = tlv_get(b, 2, &l2);
        int h = (p0 && l0 >= 4) ? *(const int32_t *)p0 : -1;
        uint32_t wlen = (p2 && l2 >= 4) ? *(const uint32_t *)p2 : l1;
        if (wlen > l1) wlen = l1;
        uint32_t nwr = 0;
        if (h <= 0 || h >= MAX_HANDLES || handles[h] < 0 || !p1) {
            rlen = tlv_reply2(b, FS_GENERAL_FAILURE, &nwr, 4);
            goto done;
        }
        ssize_t n = write(handles[h], p1, wlen);
        if (n < 0) {
            rlen = tlv_reply2(b, FS_GENERAL_FAILURE, &nwr, 4);
        } else {
            nwr = (uint32_t)n;
            rlen = tlv_reply2(b, FS_NO_ERROR, &nwr, 4);
        }
    } else if (op == FS_OP_SEEK) {
        const uint8_t *p0 = tlv_get(b, 0, &l0);
        const uint8_t *p1 = tlv_get(b, 1, &l1);
        const uint8_t *p2 = tlv_get(b, 2, &l2);
        int h = (p0 && l0 >= 4) ? *(const int32_t *)p0 : -1;
        int32_t off = (p1 && l1 >= 4) ? *(const int32_t *)p1 : 0;
        int32_t wh = (p2 && l2 >= 4) ? *(const int32_t *)p2 : 0;
        int whence = wh == 1 ? SEEK_CUR : (wh == 2 ? SEEK_END : SEEK_SET);
        if (h <= 0 || h >= MAX_HANDLES || handles[h] < 0) { rlen = tlv_reply1(b, FS_GENERAL_FAILURE); goto done; }
        off_t r = lseek(handles[h], off, whence);
        rlen = tlv_reply1(b, r < 0 ? FS_GENERAL_FAILURE : (int32_t)r);
    } else if (op == FS_OP_GETFILESIZE) {
        const uint8_t *p0 = tlv_get(b, 0, &l0);
        int h = (p0 && l0 >= 4) ? *(const int32_t *)p0 : -1;
        struct stat st;
        if (h <= 0 || h >= MAX_HANDLES || handles[h] < 0 || fstat(handles[h], &st) < 0) {
            rlen = tlv_reply1(b, FS_GENERAL_FAILURE);
            goto done;
        }
        uint32_t sz = (uint32_t)st.st_size;
        rlen = tlv_reply2(b, FS_NO_ERROR, &sz, 4);
    } else if (op == FS_OP_GETDISKINFO) {
        uint8_t di[84];
        memset(di, 0, sizeof(di));
        /* BytesPerSector=512, SectorsPerCluster=8, TotalClusters=4096, FreeClusters=512 */
        uint32_t *dw = (uint32_t *)(di + 60);
        dw[0] = 512;
        dw[1] = 8;
        dw[2] = 4096;
        dw[3] = 512;
        dw[4] = 512;
        rlen = tlv_reply2(b, FS_NO_ERROR, di, sizeof(di));
    } else if (op == FS_OP_GETDRIVE) {
        rlen = tlv_reply1(b, 'Z');
    } else if (op == FS_OP_GETCLUSTERSIZE) {
        rlen = tlv_reply1(b, 4096);
    } else if (op == FS_OP_CREATEDIR) {
        const uint8_t *p0 = tlv_get(b, 0, &l0);
        char path[320];
        if (!p0) { rlen = tlv_reply1(b, FS_GENERAL_FAILURE); goto done; }
        md_path_to_linux(p0, l0, path, sizeof(path));
        mkdir_p(path);
        rlen = tlv_reply1(b, FS_NO_ERROR);
    } else if (op == FS_OP_DELETE) {
        const uint8_t *p0 = tlv_get(b, 0, &l0);
        char path[320];
        if (!p0) { rlen = tlv_reply1(b, FS_GENERAL_FAILURE); goto done; }
        md_path_to_linux(p0, l0, path, sizeof(path));
        rlen = tlv_reply1(b, unlink(path) == 0 ? FS_NO_ERROR : FS_FILE_NOT_FOUND);
    } else if (op == FS_OP_REMOVEDIR) {
        const uint8_t *p0 = tlv_get(b, 0, &l0);
        char path[320];
        if (!p0) { rlen = tlv_reply1(b, FS_GENERAL_FAILURE); goto done; }
        md_path_to_linux(p0, l0, path, sizeof(path));
        rlen = tlv_reply1(b, rmdir(path) == 0 ? FS_NO_ERROR : FS_PATH_NOT_FOUND);
    } else if (op == FS_OP_RENAME || op == FS_OP_MOVE) {
        const uint8_t *p0 = tlv_get(b, 0, &l0);
        const uint8_t *p1 = tlv_get(b, 1, &l1);
        char src[320], dst[320];
        if (!p0 || !p1) { rlen = tlv_reply1(b, FS_GENERAL_FAILURE); goto done; }
        md_path_to_linux(p0, l0, src, sizeof(src));
        md_path_to_linux(p1, l1, dst, sizeof(dst));
        rlen = tlv_reply1(b, rename(src, dst) == 0 ? FS_NO_ERROR : FS_GENERAL_FAILURE);
    } else if (op == FS_OP_GETATTR) {
        const uint8_t *p0 = tlv_get(b, 0, &l0);
        char path[320];
        struct stat st;
        if (!p0) { rlen = tlv_reply1(b, FS_GENERAL_FAILURE); goto done; }
        md_path_to_linux(p0, l0, path, sizeof(path));
        if (stat(path, &st) < 0) { rlen = tlv_reply1(b, FS_FILE_NOT_FOUND); goto done; }
        rlen = tlv_reply1(b, S_ISDIR(st.st_mode) ? 0x10 : 0x20);
    } else if (op == FS_OP_SHUTDOWN) {
        sync();
        rlen = tlv_reply1(b, FS_NO_ERROR);
    } else {
        rlen = tlv_reply1(b, FS_NO_ERROR);
    }

done:
    /* Stock ccci_fsd sets top 16 bits to 0xFFFF (FS_API_RESP_ID) before SEND */
    slot->fs_ops = FS_API_RESP_ID | (op & 0xFFFFu);
    __sync_synchronize();
    return rlen;
}

int main(void) {
    for (int i = 0; i < MAX_HANDLES; i++) handles[i] = -1;
    if (access("/system/etc/md1_fsd_empty_nvram", F_OK) == 0) {
        nv_root = "/tmp/nvram-empty/md";
    }
    mkdir_p(nv_root);
    logf = fopen("/persist/md1_fsd.log", "w");
    if (!logf) logf = fopen("/tmp/md1_fsd.log", "w");
    int fd = open("/dev/ccci_fs", O_RDWR);
    if (fd < 0) return 1;
    size_t msz = sizeof(struct ccci_fs_slot) * CCCI_FS_MAX_BUFFERS;
    size_t map_len = (msz + 4095u) & ~4095u;
    struct ccci_fs_slot *slots = mmap(NULL, map_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (slots == MAP_FAILED) return 1;

    for (;;) {
        int idx = ioctl(fd, CCCI_FS_IOCTL_GET_INDEX);
        if (idx < 0) {
            if (errno == EINTR) continue;
            usleep(50000);
            continue;
        }
        if (idx < CCCI_FS_MAX_BUFFERS) {
            struct {
                uint32_t length;
                uint32_t index;
            } sm;
            sm.length = handle_slot(&slots[idx]);
            sm.index = (uint32_t)idx;
            ioctl(fd, CCCI_FS_IOCTL_SEND, &sm);
        }
    }
    return 0;
}
