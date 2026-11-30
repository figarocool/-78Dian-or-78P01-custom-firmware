/*
 * Native ARMv7 Dual-Mode PSP XMB + Portrait Phone UI for MUCH Snail 78P01 (Linux 6.18.37)
 * - Full Sony PSP manual Settings menu with interactive submenus:
 *     Connessione USB, Video, Foto, Sistema (Auto-rotazione ON/OFF, Info, Riavvia),
 *     Tema (6 live PSP color themes), Data e Ora (live adjustable clock),
 *     Risparmio energetico, Audio, Sicurezza, Rete Wi-Fi, Bluetooth.
 * - Live hardware integrations:
 *     - MT6592 GPIO 14-button gamepad + WDT disarm (0x10007000)
 *     - PMIC MT6322 VGP1 2.8V power-on (0x1000d000) + PERICFG I2C clock ungate (0x10003010)
 *     - FT5336 touchscreen (I2C0 @ 0x38, I2C_RDWR)
 *     - FAN5405 charger status (I2C1 @ 0x6A, I2C_RDWR) -> live charging indicator on battery icon
 *     - MPU6050 accelerometer (I2C2 @ 0x68, I2C_RDWR) -> automatic landscape/portrait switch
 */
#include <stdint.h>

#define PW 720
#define PH 1280

void *memcpy(void *dst, const void *src, unsigned int n) {
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    while (n--) *d++ = *s++;
    return dst;
}
void *memset(void *dst, int c, unsigned int n) {
    unsigned char *d = (unsigned char *)dst;
    while (n--) *d++ = (unsigned char)c;
    return dst;
}
#define LW 1280
#define LH 720
#define FB_BYTES (PW * PH * 2)

/* ARM Linux EABI syscalls */
static inline long sc1(long n, long a) {
    register long r7 __asm__("r7") = n;
    register long r0 __asm__("r0") = a;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r7) : "memory");
    return r0;
}
static inline long sc3(long n, long a, long b, long c) {
    register long r7 __asm__("r7") = n;
    register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b;
    register long r2 __asm__("r2") = c;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory");
    return r0;
}
static inline long sc4(long n, long a, long b, long c, long d) {
    register long r7 __asm__("r7") = n;
    register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b;
    register long r2 __asm__("r2") = c;
    register long r3 __asm__("r3") = d;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r3), "r"(r7) : "memory");
    return r0;
}
static inline long sc5(long n, long a, long b, long c, long d, long e) {
    register long r7 __asm__("r7") = n;
    register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b;
    register long r2 __asm__("r2") = c;
    register long r3 __asm__("r3") = d;
    register long r4 __asm__("r4") = e;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r3), "r"(r4), "r"(r7) : "memory");
    return r0;
}
static inline long sc6(long n, long a, long b, long c, long d, long e, long f) {
    register long r7 __asm__("r7") = n;
    register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b;
    register long r2 __asm__("r2") = c;
    register long r3 __asm__("r3") = d;
    register long r4 __asm__("r4") = e;
    register long r5 __asm__("r5") = f;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r3), "r"(r4), "r"(r5), "r"(r7) : "memory");
    return r0;
}
static void sleep_ms(int ms) {
    long ts[2] = { ms / 1000, (ms % 1000) * 1000000L };
    sc3(162, (long)ts, 0, 0);
}
static void do_reboot(void) {
    sc4(88, 0xfee1deadL, 672274793L, 0x01234567L, 0);
}

static volatile uint8_t *gpio_base = (volatile uint8_t *)0;
static volatile uint32_t *wdt_base = (volatile uint32_t *)0;

static inline int gpio_read_raw(int pin) {
    uint32_t off = 0x500 + ((pin >> 4) << 4);
    uint32_t val = *(volatile uint32_t *)(gpio_base + off);
    return (int)((val >> (pin & 15)) & 1);
}
static uint8_t idle_gpio[200];
static uint8_t prev_gpio[200];

static const int gpins_78p01[14] = { 3, 5, 6, 11, 74, 81, 82, 83, 92, 114, 117, 118, 167, 168 };

static void init_gpio_baseline(void) {
    if (!gpio_base) return;
    /* Do NOT touch pull registers (0x100/0x200 differ on MT6592 high pins); sample clean idle state */
    for (int p = 0; p < 200; p++) {
        uint8_t v = (uint8_t)gpio_read_raw(p);
        idle_gpio[p] = v;
        prev_gpio[p] = v;
    }
}
static void wdt_disarm_and_kick(void) {
    if (!wdt_base) return;
    wdt_base[0] = 0x22000000u;
    wdt_base[2] = 0x1971u;
}

static uint16_t bg_land[PW * PH];
static uint16_t bg_port[PW * PH];
static uint16_t frame_buf[PW * PH];

static int is_portrait = 1; /* Default at boot: PSP Phone mode! */
static int orient_mode = 0; /* 0=MANUALE (default, no auto-switch), 1=AUTO (SENSORE) */
static int mpu_ok = 0;
static int touch_ok = 0;
static int chg_state = 0; /* 0=unknown/ready, 1=charging, 2=full */
static volatile uint32_t *i2c0_mmio = (volatile uint32_t *)0;
static volatile uint32_t *i2c1_mmio = (volatile uint32_t *)0;
static volatile uint32_t *i2c2_mmio = (volatile uint32_t *)0;
static int i2c0_err = 0, i2c2_err = 0;
static int last_ax = 0, last_ay = 0;
static int last_tx = -1, last_ty = -1;

/* Live user-configurable unified PSP + Phone settings */
static int cur_theme = 0; /* 0..12 shared by PSP Phone and PSP XMB! */
static void cfg_save(void);
static const char *orient_mode_str(void) {
    return orient_mode ? "AUTO (SENSORE)" : "MANUALE (SOLO CLICK)";
}
static void cycle_orient_mode(void) {
    orient_mode = !orient_mode;
}
static int clk_day = 30, clk_mon = 11, clk_hour = 4, clk_min = 5, clk_sec = 0;
static int p_bat_pct = 1;
static int hw_bat_pct = -1;
static void toggle_battery_percent(void) {
    p_bat_pct = !p_bat_pct;
    cfg_save();
}
static int opt_tones = 1;
static int opt_airplane = 0;
/* Shared Phone state (editable live from BOTH PSP Phone Settings AND PSP XMB Settings!) */
static int p_wallpaper = 0;       /* 0..5 */
static int p_profile = 0;         /* 0..7 */
static int p_call_line = 0;       /* 0..3 */
static const char *const p_profiles[8] = {
    "NORMALE", "RIUNIONE", "IN AUTO", "ESTERNO", "VIVAVOCE", "CASA", "UFFICIO", "SILENZIOSO"
};
static const char *const p_lines[4] = { "CHIEDI", "SIM 1", "SIM 2", "VOIP" };
static const char *const p_wp_names[6] = {
    "DAL TEMA", "AURORA COSMICA", "TRAMONTO OCEANO", "NOTTE STELLATA", "GRIGLIA CYBER", "CRISTALLO BLU"
};
static int opt_usb_dual = 1;
static int opt_usb_auto = 1;
static int usb_active = 0;
static int diag_active;
static void mount_storage(void);
static int phone_settings_open = 0;
static int phone_set_sel = 0;
static int emmc_mounted = 0;
static int sd_mounted = 0;

static void write_file_str(const char *path, const char *val) {
    int fd = (int)sc3(5, (long)path, 01101 /* O_WRONLY|O_CREAT|O_TRUNC */, 0644);
    if (fd < 0) fd = (int)sc3(5, (long)path, 1 /* O_WRONLY */, 0);
    if (fd < 0) return;
    long n = 0; while (val[n]) n++;
    sc3(4, fd, (long)val, n);
    sc1(6, fd);
}

static void find_first_udc(char *out, int cap) {
    out[0] = 0;
    int dfd = (int)sc3(5, (long)"/sys/class/udc", 0200000, 0);
    if (dfd < 0) return;
    uint8_t buf[512];
    long n = sc3(217, dfd, (long)buf, sizeof(buf));
    long pos = 0;
    while (pos < n) {
        struct linux_dirent64_u {
            uint64_t d_ino; int64_t d_off; uint16_t d_reclen; uint8_t d_type; char d_name[];
        } *de = (struct linux_dirent64_u *)(buf + pos);
        if (de->d_name[0] != '.') {
            int k = 0; while (de->d_name[k] && k < cap - 1) { out[k] = de->d_name[k]; k++; }
            out[k] = 0; break;
        }
        pos += de->d_reclen;
    }
    sc1(6, dfd);
}

static void usb_mass_storage_toggle(void) {
    if (diag_active) return;
    if (usb_active) {
        write_file_str("/sys/kernel/config/usb_gadget/g1/UDC", "\n");
        write_file_str("/sys/kernel/config/usb_gadget/g1/functions/mass_storage.0/lun.0/file", "\n");
        write_file_str("/sys/kernel/config/usb_gadget/g1/functions/mass_storage.0/lun.1/file", "\n");
        usb_active = 0;
        /* Automatically remount internal storage & MicroSD so copied ISO/MP3/photos appear immediately! */
        mount_storage();
        return;
    }
    /* Unmount storage cleanly before exposing raw block devices over USB */
    if (emmc_mounted) { sc3(52, (long)"/mnt/internal", 0, 0); emmc_mounted = 0; } /* __NR_umount2 = 52 */
    if (sd_mounted)   { sc3(52, (long)"/mnt/sdcard",   0, 0); sd_mounted = 0; }

    sc5(21, (long)"configfs", (long)"/sys/kernel/config", (long)"configfs", 0, 0);
    sc3(39, (long)"/sys/kernel/config/usb_gadget/g1", 0755, 0);
    write_file_str("/sys/kernel/config/usb_gadget/g1/idVendor", "0x1d6b\n");
    write_file_str("/sys/kernel/config/usb_gadget/g1/idProduct", "0x0104\n");
    sc3(39, (long)"/sys/kernel/config/usb_gadget/g1/strings/0x409", 0755, 0);
    write_file_str("/sys/kernel/config/usb_gadget/g1/strings/0x409/manufacturer", "MUCH\n");
    write_file_str("/sys/kernel/config/usb_gadget/g1/strings/0x409/product", "78P01 PSP\n");
    sc3(39, (long)"/sys/kernel/config/usb_gadget/g1/configs/c.1", 0755, 0);
    sc3(39, (long)"/sys/kernel/config/usb_gadget/g1/functions/mass_storage.0", 0755, 0);
    sc3(39, (long)"/sys/kernel/config/usb_gadget/g1/functions/mass_storage.0/lun.0", 0755, 0);
    write_file_str("/sys/kernel/config/usb_gadget/g1/functions/mass_storage.0/lun.0/removable", "1\n");
    write_file_str("/sys/kernel/config/usb_gadget/g1/functions/mass_storage.0/lun.0/file", "/dev/mmcblk0p8\n");

    if (opt_usb_dual) {
        sc3(39, (long)"/sys/kernel/config/usb_gadget/g1/functions/mass_storage.0/lun.1", 0755, 0);
        write_file_str("/sys/kernel/config/usb_gadget/g1/functions/mass_storage.0/lun.1/removable", "1\n");
        write_file_str("/sys/kernel/config/usb_gadget/g1/functions/mass_storage.0/lun.1/file", "/dev/mmcblk1p1\n");
    }

    /* __NR_symlink = 83 */
    sc3(83, (long)"/sys/kernel/config/usb_gadget/g1/functions/mass_storage.0",
            (long)"/sys/kernel/config/usb_gadget/g1/configs/c.1/mass_storage.0", 0);

    char udc[64];
    find_first_udc(udc, sizeof(udc));
    if (udc[0]) {
        write_file_str("/sys/kernel/config/usb_gadget/g1/UDC", udc);
        usb_active = 1;
    }
}

/* Real PSP directory browser via Linux getdents64 (__NR_getdents64 = 217) */
struct linux_dirent64_u {
    uint64_t d_ino;
    int64_t  d_off;
    uint16_t d_reclen;
    uint8_t  d_type;
    char     d_name[];
};
#define MAX_FILES 16
static char file_list[MAX_FILES][36];
static char file_paths[MAX_FILES][128];
static int file_count = 0;
static const char *file_hint = "";
static const char *launch_msg = "";

static void str_cat_path(char *dst, int cap, const char *dir, const char *name) {
    int i = 0;
    while (*dir && i < cap - 2) dst[i++] = *dir++;
    if (i > 0 && dst[i - 1] != '/' && i < cap - 2) dst[i++] = '/';
    while (*name && i < cap - 1) dst[i++] = *name++;
    dst[i] = 0;
}

static int system_mounted = 0;
static int persist_mounted = 0;

static void mount_storage(void) {
    sc3(39, (long)"/tmp", 0777, 0);
    sc5(21, (long)"tmpfs", (long)"/tmp", (long)"tmpfs", 0, 0);
    sc3(39, (long)"/system", 0755, 0);
    sc3(39, (long)"/persist", 0755, 0);
    sc3(39, (long)"/cache", 0755, 0);
    sc3(39, (long)"/mnt", 0755, 0);
    sc3(39, (long)"/mnt/internal", 0755, 0);
    sc3(39, (long)"/mnt/sdcard", 0755, 0);

    if (!system_mounted) {
        if (sc5(21, (long)"/dev/mmcblk0p5", (long)"/system", (long)"ext4", 1 /* MS_RDONLY */, 0) == 0) {
            system_mounted = 1;
            write_file_str("/sys/class/misc/mt6592_ccci/firmware_stage", "1");
            /* Auto-load MT6592 CONNSYS internal Wi-Fi driver (wlan_mt.ko -> wlan0) */
            int wfd = (int)sc3(5, (long)"/system/lib/modules/wlan_mt.ko", 0, 0);
            if (wfd >= 0) {
                sc3(379 /* __NR_finit_module */, wfd, (long)"", 0);
                sc1(6, wfd);
            }
        }
    }
    if (!persist_mounted) {
        if (sc5(21, (long)"/dev/mmcblk0p6", (long)"/persist", (long)"ext4", 0, 0) == 0)
            persist_mounted = 1;
    }
    sc5(21, (long)"/dev/mmcblk0p7", (long)"/cache", (long)"ext4", 0, 0);

    if (!emmc_mounted) {
        if (sc5(21, (long)"/dev/mmcblk0p8", (long)"/mnt/internal", (long)"ext4",  0, 0) == 0 ||
            sc5(21, (long)"/dev/mmcblk0p8", (long)"/mnt/internal", (long)"exfat", 0, 0) == 0 ||
            sc5(21, (long)"/dev/mmcblk0p8", (long)"/mnt/internal", (long)"vfat",  0, 0) == 0) {
            emmc_mounted = 1;
            sc3(39, (long)"/mnt/internal/ISO", 0775, 0);
            sc3(39, (long)"/mnt/internal/PSP", 0775, 0);
            sc3(39, (long)"/mnt/internal/PSP/GAME", 0775, 0);
            sc3(39, (long)"/mnt/internal/PICTURE", 0775, 0);
            sc3(39, (long)"/mnt/internal/MUSIC", 0775, 0);
            sc3(39, (long)"/mnt/internal/VIDEO", 0775, 0);
            sc3(39, (long)"/mnt/internal/WhatsApp", 0775, 0);
        }
    }
    if (!sd_mounted) {
        if (sc5(21, (long)"/dev/mmcblk1p1", (long)"/mnt/sdcard", (long)"vfat",  0, 0) == 0 ||
            sc5(21, (long)"/dev/mmcblk1p1", (long)"/mnt/sdcard", (long)"exfat", 0, 0) == 0 ||
            sc5(21, (long)"/dev/mmcblk1p1", (long)"/mnt/sdcard", (long)"ntfs3", 0, 0) == 0 ||
            sc5(21, (long)"/dev/mmcblk1p1", (long)"/mnt/sdcard", (long)"ext4",  0, 0) == 0 ||
            sc5(21, (long)"/dev/mmcblk1",   (long)"/mnt/sdcard", (long)"vfat",  0, 0) == 0 ||
            sc5(21, (long)"/dev/mmcblk1",   (long)"/mnt/sdcard", (long)"exfat", 0, 0) == 0) {
            sd_mounted = 1;
        }
    }
}

/* Native PBPx (magic "PBPX") & PPSSPP launcher: see game_session.h */
static int g_fbfd = -1;
static uint16_t *g_fb = (uint16_t *)0;
static void gs_session(int fbfd, uint16_t *fb, const char *exe, const char *game);
static void exec_and_wait(const char *exe, const char *arg1) {
    gs_session(g_fbfd, g_fb, exe, arg1);
}

static void launch_game_file(const char *path) {
    int fd = (int)sc3(5, (long)path, 0, 0);
    if (fd < 0) { launch_msg = "IMPOSSIBILE APRIRE FILE"; return; }
    uint8_t hdr[72];
    long n = sc3(3, fd, (long)hdr, 72);
    if (n == 72 && hdr[0] == 'P' && hdr[1] == 'B' && hdr[2] == 'P' && hdr[3] == 'X') {
        uint32_t off = *(uint32_t *)(hdr + 64);
        uint32_t sz  = *(uint32_t *)(hdr + 68);
        sc3(19, fd, (long)off, 0);
        int ofd = (int)sc3(5, (long)"/tmp/run.elf", 01101 /* O_WRONLY|O_CREAT|O_TRUNC */, 0755);
        if (ofd >= 0) {
            uint8_t buf[2048];
            uint32_t rem = sz;
            while (rem > 0) {
                long chunk = rem > sizeof(buf) ? (long)sizeof(buf) : (long)rem;
                long r = sc3(3, fd, (long)buf, chunk);
                if (r <= 0) break;
                sc3(4, ofd, (long)buf, r);
                rem -= (uint32_t)r;
            }
            sc1(6, ofd);
            sc1(6, fd);
            launch_msg = "";
            exec_and_wait("/tmp/run.elf", (const char *)0);
            init_gpio_baseline(); /* refresh button baseline on return */
            return;
        }
    }
    sc1(6, fd);

    /* Standard PSP ISO/CSO/EBOOT.PBP -> try launching PPSSPP from /system or storage */
    static const char *ppsspp_bins[4] = {
        "/system/ppsspp/PPSSPPSDL", /* bundled in the firmware (tools/build_firmware.py) */
        "/mnt/internal/PSP/PPSSPPSDL",
        "/mnt/sdcard/PSP/PPSSPPSDL",
        "/mnt/sdcard/system/ppsspp/PPSSPPSDL"
    };
    for (int i = 0; i < 4; i++) {
        int tfd = (int)sc3(5, (long)ppsspp_bins[i], 0, 0);
        if (tfd >= 0) {
            sc1(6, tfd);
            launch_msg = "";
            exec_and_wait(ppsspp_bins[i], path);
            init_gpio_baseline();
            return;
        }
    }
    launch_msg = "EMULATORE PSP NON TROVATO";
}

static void scan_dir_append(const char *path) {
    int dfd = (int)sc3(5, (long)path, 0200000 /* O_RDONLY|O_DIRECTORY */, 0);
    if (dfd < 0) return;
    uint8_t buf[1024];
    for (;;) {
        long n = sc3(217, dfd, (long)buf, sizeof(buf));
        if (n <= 0) break;
        long pos = 0;
        while (pos < n && file_count < MAX_FILES) {
            struct linux_dirent64_u *de = (struct linux_dirent64_u *)(buf + pos);
            const char *nm = de->d_name;
            if (!(nm[0] == '.' && (nm[1] == 0 || (nm[1] == '.' && nm[2] == 0)))) {
                char full[128], eboot[128];
                str_cat_path(full, 128, path, nm);
                /* If this entry is a PSP game folder containing EBOOT.PBP, resolve to EBOOT.PBP! */
                str_cat_path(eboot, 128, full, "EBOOT.PBP");
                int efd = (int)sc3(5, (long)eboot, 0, 0);
                if (efd >= 0) {
                    sc1(6, efd);
                    int k = 0; while (nm[k] && k < 34) { file_list[file_count][k] = nm[k]; k++; }
                    file_list[file_count][k] = 0;
                    k = 0; while (eboot[k] && k < 127) { file_paths[file_count][k] = eboot[k]; k++; }
                    file_paths[file_count][k] = 0;
                } else {
                    int k = 0; while (nm[k] && k < 34) { file_list[file_count][k] = nm[k]; k++; }
                    file_list[file_count][k] = 0;
                    k = 0; while (full[k] && k < 127) { file_paths[file_count][k] = full[k]; k++; }
                    file_paths[file_count][k] = 0;
                }
                file_count++;
            }
            pos += de->d_reclen;
        }
    }
    sc1(6, dfd);
}

static void load_psp_files_for_selection(int cat, int item) {
    mount_storage();
    file_count = 0;
    launch_msg = "";
    if (cat == 4 && item == 0) { /* GIOCO -> Memory Stick (Interna + built-in PBPx demos) */
        file_hint = "CARTELLA: /ISO O /PSP/GAME";
        scan_dir_append("/PSP/GAME");
        scan_dir_append("/mnt/internal/media/0/ISO");
        scan_dir_append("/mnt/internal/media/0/PSP/GAME");
        scan_dir_append("/mnt/internal/ISO");
        scan_dir_append("/mnt/internal/PSP/GAME");
    } else if (cat == 4 && item == 1) { /* GIOCO -> microSD */
        file_hint = "MICROSD: /ISO O /PSP/GAME";
        scan_dir_append("/mnt/sdcard/ISO");
        scan_dir_append("/mnt/sdcard/PSP/GAME");
    } else if (cat == 4 && item == 2) { /* GIOCO -> SAVEDATA */
        file_hint = "CARTELLA: /PSP/SAVEDATA";
        scan_dir_append("/mnt/internal/media/0/PSP/SAVEDATA");
        scan_dir_append("/mnt/sdcard/PSP/SAVEDATA");
    } else if (cat == 1) { /* FOTO */
        file_hint = item == 0 ? "INTERNA: /PICTURE O /DCIM" : "MICROSD: /PICTURE O /DCIM";
        if (item == 0) { scan_dir_append("/mnt/internal/media/0/PICTURE"); scan_dir_append("/mnt/internal/media/0/DCIM"); }
        else { scan_dir_append("/mnt/sdcard/PICTURE"); scan_dir_append("/mnt/sdcard/DCIM"); }
    } else if (cat == 2) { /* MUSICA */
        file_hint = item == 0 ? "INTERNA: /MUSIC" : "MICROSD: /MUSIC";
        if (item == 0) { scan_dir_append("/mnt/internal/media/0/MUSIC"); scan_dir_append("/mnt/internal/media/0/Music"); }
        else { scan_dir_append("/mnt/sdcard/MUSIC"); scan_dir_append("/mnt/sdcard/Music"); }
    } else if (cat == 3) { /* VIDEO */
        file_hint = item == 0 ? "INTERNA: /VIDEO" : "MICROSD: /VIDEO";
        if (item == 0) { scan_dir_append("/mnt/internal/media/0/VIDEO"); scan_dir_append("/mnt/internal/media/0/Movies"); }
        else { scan_dir_append("/mnt/sdcard/VIDEO"); scan_dir_append("/mnt/sdcard/Movies"); }
    }
}

/* Enable MT6322/MT6323 LDO VGP1 (2.8V) via PMIC_WRAP (0x1000d000) to power FT5336 touch */
static void pmic_enable_vgp1(int mfd) {
    long pwa = sc6(192, 0, 4096, 3, 1, mfd, 0x1000d);
    if (pwa < 0 && pwa > -4096) return;
    volatile uint32_t *pw = (volatile uint32_t *)pwa;
    for (int t = 0; t < 10000; t++) if (((pw[0xa0/4] >> 16) & 7) == 0) break;
    pw[0x9c/4] = (1u << 31) | ((0x0530u >> 1) << 16) | 0x00A0u;
    for (int t = 0; t < 10000; t++) if (((pw[0xa0/4] >> 16) & 7) == 0) break;
    pw[0x9c/4] = (1u << 31) | ((0x050Au >> 1) << 16) | 0x8000u;
    for (int t = 0; t < 10000; t++) if (((pw[0xa0/4] >> 16) & 7) == 0) break;
}

/* Direct MT6592 I2C PIO driver (FIFO mode, zero AP_DMA dependency!) */
static int mtk_i2c_pio_write(volatile uint32_t *base, uint8_t addr, const uint8_t *buf, int len) {
    if (!base) return -19;
    base[0x50/4] = 1;      /* SOFTRESET */
    base[0x38/4] = 1;      /* FIFO_ADDR_CLR */
    base[0x08/4] = 0;      /* INTR_MASK = 0 (poll) */
    base[0x0C/4] = 0xFF;   /* INTR_STAT clear */
    base[0x40/4] = 0x00;   /* IO_CONFIG */
    base[0x20/4] = 0x1020; /* TIMING (~100 kHz) */
    base[0x10/4] = 0x0028; /* CONTROL: ACKERR_DET_EN | CLK_EXT_EN, DMA_EN=0 */
    base[0x04/4] = (uint32_t)(addr << 1);
    base[0x14/4] = (uint32_t)len;
    base[0x18/4] = 1;
    base[0x1C/4] = 2;
    for (int i = 0; i < len; i++) base[0x00/4] = buf[i];
    base[0x24/4] = 1;      /* START */
    for (int t = 0; t < 25000; t++) {
        uint32_t st = base[0x0C/4];
        if (st & 0x03) {
            base[0x0C/4] = 0xFF;
            return (st & 0x02) ? -6 : 0;
        }
    }
    return -110;
}

static int mtk_i2c_pio_read(volatile uint32_t *base, uint8_t addr, uint8_t *buf, int len) {
    if (!base) return -19;
    base[0x50/4] = 1;
    base[0x38/4] = 1;
    base[0x08/4] = 0;
    base[0x0C/4] = 0xFF;
    base[0x40/4] = 0x00;
    base[0x20/4] = 0x1020;
    base[0x10/4] = 0x0028;
    base[0x04/4] = (uint32_t)((addr << 1) | 1);
    base[0x14/4] = (uint32_t)len;
    base[0x18/4] = 1;
    base[0x1C/4] = 2;
    base[0x24/4] = 1;
    for (int t = 0; t < 25000; t++) {
        uint32_t st = base[0x0C/4];
        if (st & 0x03) {
            base[0x0C/4] = 0xFF;
            if (st & 0x02) return -6;
            for (int i = 0; i < len; i++) buf[i] = (uint8_t)(base[0x00/4] & 0xFF);
            return 0;
        }
    }
    return -110;
}

static int mtk_i2c_read_regs(volatile uint32_t *base, uint8_t addr, uint8_t reg, uint8_t *out, int len) {
    int r = mtk_i2c_pio_write(base, addr, &reg, 1);
    if (r < 0) return r;
    return mtk_i2c_pio_read(base, addr, out, len);
}

static int ft5336_read(int *tx, int *ty) {
    if (!i2c0_mmio) return 0;
    uint8_t buf[5];
    int r = mtk_i2c_read_regs(i2c0_mmio, 0x38, 0x02, buf, 5);
    if (r < 0) { i2c0_err = r; return 0; }
    i2c0_err = 0; touch_ok = 1;
    int pts = buf[0] & 0x0F;
    if (pts <= 0 || pts > 5) return 0;
    *tx = ((buf[1] & 0x0F) << 8) | buf[2];
    *ty = ((buf[3] & 0x0F) << 8) | buf[4];
    last_tx = *tx; last_ty = *ty;
    return 1;
}

static int mpu6050_init_i2c(void) {
    if (!i2c2_mmio) return 0;
    uint8_t w1[2] = { 0x6B, 0x00 }; /* PWR_MGMT_1: wake */
    uint8_t w2[2] = { 0x6C, 0x00 }; /* PWR_MGMT_2: enable all accel axes */
    uint8_t w3[2] = { 0x1C, 0x00 }; /* ACCEL_CONFIG: +/- 2g */
    if (mtk_i2c_pio_write(i2c2_mmio, 0x68, w1, 2) < 0) return 0;
    mtk_i2c_pio_write(i2c2_mmio, 0x68, w2, 2);
    mtk_i2c_pio_write(i2c2_mmio, 0x68, w3, 2);
    return 1;
}
static int mpu6050_read_accel(int *ax, int *ay) {
    if (!i2c2_mmio) return -1;
    uint8_t b[4];
    int r = mtk_i2c_read_regs(i2c2_mmio, 0x68, 0x3B, b, 4);
    if (r < 0) { i2c2_err = r; return -1; }
    i2c2_err = 0;
    *ax = (int)(int16_t)((b[0] << 8) | b[1]);
    *ay = (int)(int16_t)((b[2] << 8) | b[3]);
    return 0;
}

static void fan5405_poll_charger(void) {
    if (!i2c1_mmio) return;
    uint8_t st = 0;
    if (mtk_i2c_read_regs(i2c1_mmio, 0x6A, 0x00, &st, 1) == 0) {
        int s = (st >> 4) & 3;
        chg_state = (s == 1) ? 1 : ((s == 2) ? 2 : 0);
    }
}

static inline uint16_t rgb565(int r, int g, int b) {
    if (r < 0) r = 0; else if (r > 255) r = 255;
    if (g < 0) g = 0; else if (g > 255) g = 255;
    if (b < 0) b = 0; else if (b > 255) b = 255;
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}
static inline void putpx_mode(uint16_t *dst, int x, int y, uint16_t c, int port) {
    if (port) {
        if ((unsigned)x >= PW || (unsigned)y >= PH) return;
        dst[x + y * PW] = c;
    } else {
        if ((unsigned)x >= LW || (unsigned)y >= LH) return;
        dst[(PW - 1 - y) + x * PW] = c;
    }
}
static inline void blendpx_mode(uint16_t *dst, int x, int y, int r, int g, int b, int a, int port) {
    int idx;
    if (port) {
        if ((unsigned)x >= PW || (unsigned)y >= PH) return;
        idx = x + y * PW;
    } else {
        if ((unsigned)x >= LW || (unsigned)y >= LH) return;
        idx = (PW - 1 - y) + x * PW;
    }
    if (a >= 255) { dst[idx] = rgb565(r, g, b); return; }
    uint16_t bg = dst[idx];
    int br = ((bg >> 11) & 31) << 3;
    int bgc = ((bg >> 5) & 63) << 2;
    int bb = (bg & 31) << 3;
    int ia = 255 - a;
    dst[idx] = rgb565((r * a + br * ia) >> 8, (g * a + bgc * ia) >> 8, (b * a + bb * ia) >> 8);
}
static void fill_rect(uint16_t *dst, int x, int y, int w, int h, int r, int g, int b, int a) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            blendpx_mode(dst, x + i, y + j, r, g, b, a, is_portrait);
}
static void fill_vgrad(uint16_t *dst, int x, int y, int w, int h,
                       int r1, int g1, int b1, int r2, int g2, int b2, int a) {
    if (h <= 0) return;
    for (int j = 0; j < h; j++) {
        int r = r1 + (r2 - r1) * j / h;
        int g = g1 + (g2 - g1) * j / h;
        int b = b1 + (b2 - b1) * j / h;
        for (int i = 0; i < w; i++)
            blendpx_mode(dst, x + i, y + j, r, g, b, a, is_portrait);
    }
}
static void draw_border(uint16_t *dst, int x, int y, int w, int h, int t, int r, int g, int b, int a) {
    fill_rect(dst, x, y, w, t, r, g, b, a);
    fill_rect(dst, x, y + h - t, w, t, r, g, b, a);
    fill_rect(dst, x, y, t, h, r, g, b, a);
    fill_rect(dst, x + w - t, y, t, h, r, g, b, a);
}
static void draw_circle(uint16_t *dst, int cx, int cy, int rad, int thick, int r, int g, int b, int a) {
    int r2_out = rad * rad;
    int r2_in = (rad - thick) * (rad - thick);
    for (int dy = -rad; dy <= rad; dy++)
        for (int dx = -rad; dx <= rad; dx++) {
            int d2 = dx * dx + dy * dy;
            if (d2 <= r2_out && d2 >= r2_in)
                blendpx_mode(dst, cx + dx, cy + dy, r, g, b, a, is_portrait);
        }
}

static int16_t sin_tab[256];
static void init_sin(void) {
    for (int i = 0; i < 64; i++) {
        int x = i;
        int v = (x * (128 - x) * 256) / 4096;
        int v2 = (v * 3 + (v * v) / 256) / 4;
        sin_tab[i] = (int16_t)v2;
        sin_tab[127 - i] = (int16_t)v2;
        sin_tab[128 + i] = (int16_t)(-v2);
        sin_tab[255 - i] = (int16_t)(-v2);
    }
}
static inline int fast_sin(int idx) { return sin_tab[idx & 255]; }

static const uint8_t font5x7[][7] = {
    [' ' - 32] = {0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    ['!' - 32] = {0x04,0x04,0x04,0x04,0x04,0x00,0x04},
    ['%' - 32] = {0x19,0x19,0x02,0x04,0x08,0x13,0x13},
    ['(' - 32] = {0x02,0x04,0x08,0x08,0x08,0x04,0x02},
    [')' - 32] = {0x08,0x04,0x02,0x02,0x02,0x04,0x08},
    ['+' - 32] = {0x00,0x04,0x04,0x1f,0x04,0x04,0x00},
    ['-' - 32] = {0x00,0x00,0x00,0x1f,0x00,0x00,0x00},
    ['.' - 32] = {0x00,0x00,0x00,0x00,0x00,0x0c,0x0c},
    ['/' - 32] = {0x01,0x02,0x04,0x08,0x10,0x00,0x00},
    [':' - 32] = {0x00,0x0c,0x0c,0x00,0x0c,0x0c,0x00},
    ['<' - 32] = {0x02,0x04,0x08,0x10,0x08,0x04,0x02},
    ['>' - 32] = {0x10,0x08,0x04,0x02,0x04,0x08,0x10},
    ['0' - 32] = {0x0e,0x11,0x13,0x15,0x19,0x11,0x0e},
    ['1' - 32] = {0x04,0x0c,0x04,0x04,0x04,0x04,0x0e},
    ['2' - 32] = {0x0e,0x11,0x01,0x06,0x08,0x10,0x1f},
    ['3' - 32] = {0x1e,0x01,0x01,0x0e,0x01,0x01,0x1e},
    ['4' - 32] = {0x02,0x06,0x0a,0x12,0x1f,0x02,0x02},
    ['5' - 32] = {0x1f,0x10,0x1e,0x01,0x01,0x11,0x0e},
    ['6' - 32] = {0x0e,0x10,0x1e,0x11,0x11,0x11,0x0e},
    ['7' - 32] = {0x1f,0x01,0x02,0x04,0x08,0x08,0x08},
    ['8' - 32] = {0x0e,0x11,0x11,0x0e,0x11,0x11,0x0e},
    ['9' - 32] = {0x0e,0x11,0x11,0x0f,0x01,0x02,0x0c},
    ['A' - 32] = {0x0e,0x11,0x11,0x1f,0x11,0x11,0x11},
    ['B' - 32] = {0x1e,0x11,0x11,0x1e,0x11,0x11,0x1e},
    ['C' - 32] = {0x0e,0x11,0x10,0x10,0x10,0x11,0x0e},
    ['D' - 32] = {0x1c,0x12,0x11,0x11,0x11,0x12,0x1c},
    ['E' - 32] = {0x1f,0x10,0x10,0x1e,0x10,0x10,0x1f},
    ['F' - 32] = {0x1f,0x10,0x10,0x1e,0x10,0x10,0x10},
    ['G' - 32] = {0x0e,0x11,0x10,0x17,0x11,0x11,0x0f},
    ['H' - 32] = {0x11,0x11,0x11,0x1f,0x11,0x11,0x11},
    ['I' - 32] = {0x0e,0x04,0x04,0x04,0x04,0x04,0x0e},
    ['J' - 32] = {0x07,0x02,0x02,0x02,0x12,0x12,0x0c},
    ['K' - 32] = {0x11,0x12,0x14,0x18,0x14,0x12,0x11},
    ['L' - 32] = {0x10,0x10,0x10,0x10,0x10,0x10,0x1f},
    ['M' - 32] = {0x11,0x1b,0x15,0x15,0x11,0x11,0x11},
    ['N' - 32] = {0x11,0x19,0x15,0x13,0x11,0x11,0x11},
    ['O' - 32] = {0x0e,0x11,0x11,0x11,0x11,0x11,0x0e},
    ['P' - 32] = {0x1e,0x11,0x11,0x1e,0x10,0x10,0x10},
    ['Q' - 32] = {0x0e,0x11,0x11,0x11,0x15,0x12,0x0d},
    ['R' - 32] = {0x1e,0x11,0x11,0x1e,0x14,0x12,0x11},
    ['S' - 32] = {0x0f,0x10,0x10,0x0e,0x01,0x01,0x1e},
    ['T' - 32] = {0x1f,0x04,0x04,0x04,0x04,0x04,0x04},
    ['U' - 32] = {0x11,0x11,0x11,0x11,0x11,0x11,0x0e},
    ['V' - 32] = {0x11,0x11,0x11,0x11,0x11,0x0a,0x04},
    ['W' - 32] = {0x11,0x11,0x11,0x15,0x15,0x1b,0x11},
    ['X' - 32] = {0x11,0x11,0x0a,0x04,0x0a,0x11,0x11},
    ['?' - 32] = {0x0e,0x11,0x01,0x02,0x04,0x00,0x04},
    ['Y' - 32] = {0x11,0x11,0x0a,0x04,0x04,0x04,0x04},
    ['Z' - 32] = {0x1f,0x01,0x02,0x04,0x08,0x10,0x1f},
};

static void draw_text(uint16_t *dst, int x, int y, const char *s, int scale, int r, int g, int b, int a) {
    while (*s) {
        char c = *s++;
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c >= 32 && c <= 'Z') {
            const uint8_t *gl = font5x7[c - 32];
            for (int row = 0; row < 7; row++) {
                uint8_t bits = gl[row];
                for (int col = 0; col < 5; col++) {
                    if (bits & (1 << (4 - col))) {
                        fill_rect(dst, x + col * scale + 2, y + row * scale + 2, scale, scale, 0, 22, 48, a / 2);
                        fill_rect(dst, x + col * scale, y + row * scale, scale, scale, r, g, b, a);
                    }
                }
            }
        }
        x += 6 * scale;
    }
}
static void draw_2d(uint16_t *dst, int x, int y, int v, int scale, int r, int g, int b, int a) {
    char s[3] = { (char)('0' + (v / 10) % 10), (char)('0' + v % 10), 0 };
    draw_text(dst, x, y, s, scale, r, g, b, a);
}
static void draw_clock(uint16_t *dst, int x, int y, int scale) {
    draw_2d(dst, x, y, clk_day, scale, 240, 250, 255, 245);
    draw_text(dst, x + 12*scale, y, "/", scale, 240, 250, 255, 245);
    draw_2d(dst, x + 18*scale, y, clk_mon, scale, 240, 250, 255, 245);
    draw_2d(dst, x + 36*scale, y, clk_hour, scale, 240, 250, 255, 245);
    draw_text(dst, x + 48*scale, y, ":", scale, 240, 250, 255, 245);
    draw_2d(dst, x + 54*scale, y, clk_min, scale, 240, 250, 255, 245);
}

static const char *battery_percent_text(void) {
    static char label[4];
    int pct = hw_bat_pct;
    if (pct < 0) return "--%";
    if (pct == 100) return "100%";
    char *out = label;
    if (pct >= 10) *out++ = '0' + pct / 10;
    *out++ = '0' + pct % 10;
    *out++ = '%';
    *out = 0;
    return label;
}

static void draw_battery(uint16_t *dst, int x, int y, int tick) {
    draw_border(dst, x, y, 50, 22, 2, 235, 248, 255, 240);
    fill_rect(dst, x + 50, y + 6, 5, 10, 235, 248, 255, 240);
    int br = chg_state == 1 ? 255 : 130;
    int bg = chg_state == 1 ? 220 : 235;
    int bb = chg_state == 1 ? 80  : 170;
    int bars = (chg_state == 1) ? (((tick >> 4) % 3) + 1) : (hw_bat_pct * 3 + 99) / 100;
    if (bars >= 1) fill_rect(dst, x + 4,  y + 4, 11, 14, br, bg, bb, 240);
    if (bars >= 2) fill_rect(dst, x + 18, y + 4, 11, 14, br, bg, bb, 240);
    if (bars >= 3) fill_rect(dst, x + 32, y + 4, 11, 14, br, bg, bb, 240);
    if (p_bat_pct) draw_text(dst, x - 54, y + 4, battery_percent_text(), 2, 240, 250, 255, 245);
    else if (chg_state == 1) draw_text(dst, x - 54, y + 4, "CHG", 2, 255, 230, 100, 240);
}

/* Unified 13 Themes (6 Classic PSP Colors + 7 Iconic Themes) shared identically by PSP Phone & PSP XMB */
#define NUM_THEMES 13
typedef struct {
    const char *name;
    uint8_t bg_r, bg_g, bg_b;
    uint8_t desk_r, desk_g, desk_b;
    uint8_t title_r, title_g, title_b;
    uint8_t t_fg_r, t_fg_g, t_fg_b;
    uint8_t hi_r, hi_g, hi_b;
    uint8_t hi_fg_r, hi_fg_g, hi_fg_b;
    uint8_t soft_r, soft_g, soft_b;
    uint8_t txt_r, txt_g, txt_b;
    uint8_t acc_r, acc_g, acc_b;
} unified_theme_t;

static const unified_theme_t themes[NUM_THEMES] = {
    /* 6 Classic PSP XMB colors (now also available in PSP Phone!) */
    {"BLU CLASSICO PSP",  0x05,0x20,0x54, 0x08,0x68,0xAB, 0x0A,0x2E,0x66, 0xFF,0xFF,0xFF, 0x16,0x8A,0xCC, 0xFF,0xFF,0xFF, 0x08,0x24,0x4C, 0xDC,0xF2,0xFF, 0x38,0xC0,0xFF},
    {"ROSSO RUBINO",      0x40,0x0A,0x10, 0x94,0x14,0x22, 0x52,0x0E,0x18, 0xFF,0xFF,0xFF, 0xC6,0x2A,0x38, 0xFF,0xFF,0xFF, 0x3C,0x0A,0x12, 0xFF,0xDC,0xE0, 0xFF,0x5A,0x68},
    {"VERDE SMERALDO",    0x08,0x3A,0x22, 0x12,0x80,0x48, 0x0A,0x48,0x2A, 0xFF,0xFF,0xFF, 0x24,0xAC,0x68, 0xFF,0xFF,0xFF, 0x08,0x34,0x1E, 0xD8,0xFF,0xE8, 0x48,0xE8,0x96},
    {"VIOLA NOTTE",       0x24,0x0E,0x4C, 0x56,0x22,0x98, 0x30,0x14,0x60, 0xFF,0xFF,0xFF, 0x7C,0x3E,0xC4, 0xFF,0xFF,0xFF, 0x22,0x0E,0x44, 0xEC,0xDC,0xFF, 0xB8,0x78,0xFF},
    {"NERO CARBONIO",     0x0C,0x0E,0x12, 0x20,0x26,0x2E, 0x14,0x18,0x1E, 0xF0,0xF4,0xF8, 0x38,0x44,0x54, 0xFF,0xFF,0xFF, 0x10,0x14,0x18, 0xD8,0xE0,0xE8, 0x80,0xA8,0xC8},
    {"ORO TRAMONTO",      0x42,0x22,0x08, 0x9C,0x56,0x10, 0x54,0x2C,0x0C, 0xFF,0xF8,0xE0, 0xCC,0x86,0x22, 0xFF,0xFF,0xFF, 0x3C,0x20,0x08, 0xFF,0xEC,0xC8, 0xFF,0xC4,0x48},
    /* 7 Iconic Themes */
    {"WINTER NIGHT",      0x15,0x18,0x39, 0x20,0x21,0x55, 0x19,0x1B,0x2F, 0xFF,0xFF,0xFF, 0x4A,0x90,0xE2, 0xFF,0xFF,0xFF, 0x19,0x24,0x44, 0xD8,0xE8,0xFA, 0x4A,0x90,0xE2},
    {"LAYER",             0xED,0xDE,0xD1, 0xB4,0x89,0x7E, 0xDA,0xDA,0xDA, 0x1A,0x1A,0x1A, 0xC9,0x8C,0x88, 0xFF,0xFF,0xFF, 0xBC,0xBC,0xBC, 0x3F,0x22,0x38, 0xC9,0x8C,0x88},
    {"FROSTY",            0xD0,0xE3,0xDC, 0xB8,0xD0,0xCA, 0xEC,0xF4,0xF9, 0x21,0x21,0x21, 0x64,0x76,0x86, 0xFF,0xFF,0xFF, 0xC8,0xD8,0xE5, 0x2E,0x38,0x40, 0x70,0x88,0x9C},
    {"WINDOWS XP",        0x3A,0x6E,0xA5, 0x0A,0x54,0xD8, 0x0A,0x54,0xD8, 0xFF,0xFF,0xFF, 0x31,0x6A,0xC5, 0xFF,0xFF,0xFF, 0x38,0x98,0x30, 0xF0,0xF6,0xFF, 0x38,0x98,0x30},
    {"WINDOWS VISTA",     0x0C,0x18,0x24, 0x14,0x26,0x38, 0x10,0x22,0x34, 0xE8,0xF8,0xFF, 0x20,0xA8,0xE8, 0xFF,0xFF,0xFF, 0x10,0x22,0x34, 0xD8,0xF0,0xFF, 0x20,0xB8,0xF8},
    {"RITORNO AL FUTURO", 0x10,0x0C,0x28, 0x18,0x12,0x3A, 0x18,0x14,0x3C, 0xFF,0xE8,0xA0, 0xFF,0x80,0x18, 0xFF,0xFF,0xFF, 0x14,0x10,0x32, 0xFF,0xF0,0xD0, 0xFF,0x80,0x18},
    {"MATRIX",            0x02,0x0A,0x04, 0x04,0x14,0x08, 0x04,0x18,0x0A, 0x70,0xFF,0x90, 0x18,0xB8,0x48, 0xE8,0xFF,0xEC, 0x04,0x16,0x08, 0x70,0xFF,0x90, 0x18,0xB8,0x48},
};

static void build_land_bg(void) {
    const unified_theme_t *th = &themes[cur_theme];
    int r3 = (th->desk_r * 3 + th->acc_r) / 4;
    int g3 = (th->desk_g * 3 + th->acc_g) / 4;
    int b3 = (th->desk_b * 3 + th->acc_b) / 4;
    for (int y = 0; y < LH; y++) {
        for (int x = 0; x < LW; x++) {
            int t = (y * 195 + x * 60) / LH;
            if (t > 255) t = 255;
            int r, g, b;
            if (t < 150) {
                r = th->bg_r + (th->desk_r - th->bg_r) * t / 150;
                g = th->bg_g + (th->desk_g - th->bg_g) * t / 150;
                b = th->bg_b + (th->desk_b - th->bg_b) * t / 150;
            } else {
                int u = t - 150;
                r = th->desk_r + (r3 - th->desk_r) * u / 105;
                g = th->desk_g + (g3 - th->desk_g) * u / 105;
                b = th->desk_b + (b3 - th->desk_b) * u / 105;
            }
            putpx_mode(bg_land, x, y, rgb565(r, g, b), 0);
        }
    }
}

static void build_port_bg(void) {
    for (int y = 0; y < PH; y++) {
        for (int x = 0; x < PW; x++) {
            int t = (y * 220 + x * 35) / PH;
            if (t > 255) t = 255;
            int r, g, b;
            if (t < 125) {
                r = 6  + (7  - 6)  * t / 125;
                g = 16 + (63 - 16) * t / 125;
                b = 37 + (120 - 37) * t / 125;
            } else if (t < 185) {
                int u = t - 125;
                r = 7   + (8   - 7)   * u / 60;
                g = 63  + (137 - 63)  * u / 60;
                b = 120 + (189 - 120) * u / 60;
            } else {
                int u = t - 185;
                r = 8   + (3  - 8)   * u / 70;
                g = 137 + (24 - 137) * u / 70;
                b = 189 + (51 - 189) * u / 70;
            }
            int dx = x - 72, dy = y - 768;
            int d2 = (dx * dx + dy * dy) >> 9;
            if (d2 < 240) { int glow = (240 - d2) * 90 / 240; g += glow; b += glow; }
            putpx_mode(bg_port, x, y, rgb565(r, g, b), 1);
        }
    }
}

static void draw_psp_icon(uint16_t *dst, int idx, int cx, int cy, int active) {
    int a = active ? 255 : 150;
    int r = active ? 255 : 210, g = active ? 255 : 230, b = 255;
    if (active) {
        draw_circle(dst, cx, cy, 48, 48, 200, 240, 255, 36);
        draw_circle(dst, cx, cy, 38, 38, 225, 248, 255, 30);
    }
    switch (idx) {
    case 0:
        fill_rect(dst, cx - 28, cy - 12, 56, 34, r, g, b, a);
        fill_rect(dst, cx - 24, cy - 8, 48, 26, 20, 50, 80, active ? 170 : 110);
        fill_rect(dst, cx - 14, cy - 22, 28, 10, r, g, b, a);
        fill_rect(dst, cx - 10, cy - 18, 20, 6, 20, 50, 80, 190);
        fill_rect(dst, cx - 6, cy - 2, 12, 10, r, g, b, a);
        break;
    case 1:
        fill_rect(dst, cx - 30, cy - 16, 60, 38, r, g, b, a);
        fill_rect(dst, cx - 12, cy - 24, 24, 8, r, g, b, a);
        draw_circle(dst, cx, cy + 3, 14, 14, 20, 50, 80, 200);
        draw_circle(dst, cx, cy + 3, 9, 4, r, g, b, a);
        break;
    case 2:
        draw_circle(dst, cx - 14, cy + 16, 9, 9, r, g, b, a);
        draw_circle(dst, cx + 14, cy + 12, 9, 9, r, g, b, a);
        fill_rect(dst, cx - 8, cy - 22, 5, 38, r, g, b, a);
        fill_rect(dst, cx + 20, cy - 26, 5, 38, r, g, b, a);
        fill_rect(dst, cx - 8, cy - 26, 33, 8, r, g, b, a);
        fill_rect(dst, cx - 8, cy - 15, 33, 5, r, g, b, a);
        break;
    case 3:
        fill_rect(dst, cx - 28, cy - 22, 56, 44, r, g, b, a);
        fill_rect(dst, cx - 16, cy - 16, 32, 32, 20, 50, 80, 180);
        for (int i = 0; i < 16; i++) {
            int hh = (16 - i) * 10 / 16;
            fill_rect(dst, cx - 6 + i, cy - hh, 1, hh * 2 + 1, r, g, b, a);
        }
        break;
    case 4:
        draw_circle(dst, cx - 22, cy, 18, 18, r, g, b, a);
        draw_circle(dst, cx + 22, cy, 18, 18, r, g, b, a);
        fill_rect(dst, cx - 22, cy - 18, 44, 36, r, g, b, a);
        fill_rect(dst, cx - 30, cy - 3, 16, 6, 20, 50, 80, 210);
        fill_rect(dst, cx - 25, cy - 8, 6, 16, 20, 50, 80, 210);
        fill_rect(dst, cx + 20, cy - 10, 5, 5, 20, 50, 80, 210);
        fill_rect(dst, cx + 20, cy + 5,  5, 5, 20, 50, 80, 210);
        fill_rect(dst, cx + 13, cy - 2,  5, 5, 20, 50, 80, 210);
        fill_rect(dst, cx + 27, cy - 2,  5, 5, 20, 50, 80, 210);
        break;
    case 5:
        draw_circle(dst, cx, cy, 26, 4, r, g, b, a);
        draw_circle(dst, cx, cy, 15, 3, r, g, b, a);
        fill_rect(dst, cx - 26, cy - 2, 52, 4, r, g, b, a);
        fill_rect(dst, cx - 2, cy - 26, 4, 52, r, g, b, a);
        break;
    case 6: /* SWITCH PHONE icon in authentic PSP XMB style */
        fill_rect(dst, cx - 18, cy - 28, 36, 56, r, g, b, a);
        fill_rect(dst, cx - 13, cy - 20, 26, 34, 20, 50, 80, active ? 200 : 130);
        fill_rect(dst, cx - 5,  cy - 24, 10, 3,  20, 50, 80, 190);
        draw_circle(dst, cx, cy + 20, 4, 4, 20, 50, 80, 210);
        break;
    }
}

/* Complete Sony PSP manual Settings & XMB categories + SWITCH PHONE */
#define NUM_CATS 7
typedef struct {
    const char *name;
    int count;
    const char *items[12];
    const char *sub[12];
} Category;

static const Category cats[NUM_CATS] = {
    {
        "IMPOSTAZIONI", 12,
        {
            "CONNESSIONE USB",
            "IMPOSTAZIONI DEL TEMA",
            "IMPOSTAZIONI TELEFONO",
            "IMPOSTAZIONI DEL SISTEMA",
            "IMPOSTAZIONI DATA E ORA",
            "RISPARMIO ENERGETICO",
            "IMPOSTAZIONI DELL AUDIO",
            "IMPOSTAZIONI VIDEO",
            "IMPOSTAZIONI DI RETE",
            "IMPOSTAZIONI BLUETOOTH",
            "INFORMAZIONI SISTEMA",
            "RIAVVIA DISPOSITIVO"
        },
        {
            "DOPPIA UNITA EMMC + MICROSD",
            "SCEGLI COLORE SFONDO PSP",
            "MOD. AEREO, SUONERIA, SIM",
            "AUTO-ROTAZIONE E SISTEMA",
            "REGOLA ORA E DATA DAL VIVO",
            "STATO BATTERIA E SCHERMO",
            "TONI TASTI E VOLUME",
            "SCHERMO FL11280 720X1280",
            "WI-FI (MT6592 / USB OTG)",
            "BLUETOOTH (MT6592 CONNSYS)",
            "78P01 MT6592 LINUX 6.18.37",
            "RIAVVIO HARDWARE PULITO"
        }
    },
    {"FOTO",   2, {"MEMORIA INTERNA", "SCHEDA MICROSD"}, {"GALLERIA INTERNA", "FOTO SU MICROSD"}},
    {"MUSICA", 2, {"BRANI INTERNI", "SCHEDA MICROSD"},   {"LETTORE MUSICA", "BRANI SU MICROSD"}},
    {"VIDEO",  2, {"FILMATI INTERNI", "SCHEDA MICROSD"}, {"VIDEO INTERNI", "VIDEO SU MICROSD"}},
    {"GIOCO",  3, {"MEMORY STICK (INTERNA)", "SCHEDA MICROSD", "UTILITA DATI SALVATI"},
                  {"MEMORIA INTERNA EMMC", "SCHEDA ESTERNA SD", "GESTIONE SALVATAGGI"}},
    {"RETE",   2, {"BROWSER PER INTERNET", "RETE USB GADGET"}, {"NAVIGAZIONE WEB", "RETE VIA CAVO USB"}},
    {"SWITCH PHONE", 1, {"TORNA A PSP PHONE"}, {"PASSA ALLA MODALITA TELEFONO"}},
};

static int cur_cat = 0;   /* Start on IMPOSTAZIONI or GIOCO; let's start on GIOCO (4) */
static int cur_item = 0;
static int anim_cat_x = 4 * 256;
static int anim_item_y = 0;
static int phone_sel = 2;

/* Interactive PSP right-side submenu panel (0=closed, 1=open) */
static int sub_open = 0;
static int sub_sel = 0;

/*
 * fb0 is the fbdev emulation of simpledrm: the display shows it only after a
 * mode set, which writes through mmap never trigger. A pan does it (also used
 * to take the screen back from PPSSPP, see game_session.h).
 */
static void fb_take_display(int fd) {
    struct { uint32_t w[40]; } var; /* struct fb_var_screeninfo, 160 bytes */
    if (fd < 0 || sc3(54, fd, 0x4600 /* FBIOGET_VSCREENINFO */, (long)&var) != 0) return;
    var.w[5] = 0; /* yoffset */
    sc3(54, fd, 0x4606 /* FBIOPAN_DISPLAY */, (long)&var);
}

static void blit_fb(int fd, uint16_t *fb) {
    uint32_t *d32 = (uint32_t *)frame_buf;
    if (fb) {
        uint32_t *fb32 = (uint32_t *)fb;
        for (int i = 0; i < (PW * PH) / 2; i++) fb32[i] = d32[i];
    } else {
        sc3(19, fd, 0, 0);
        const char *p = (const char *)frame_buf;
        long rem = FB_BYTES;
        while (rem > 0) {
            long w = sc3(4, fd, (long)p, rem);
            if (w <= 0) break;
            p += w; rem -= w;
        }
    }
}

#include "mt6592_audio.h"
#include "mt6592_hw.h"
#include "mt6592_net.h"
#include "usb_diagnostics.h"
#include "game_session.h"

static void render_submenu_panel(void) {
    /* Authentic PSP right-side slide-in settings drawer using unified theme colors */
    const unified_theme_t *th = &themes[cur_theme];
    int px = 610, py = 96, pw = LW - px - 24, ph = LH - 148;
    fill_rect(frame_buf, px, py, pw, ph, th->title_r, th->title_g, th->title_b, 238);
    draw_border(frame_buf, px, py, pw, ph, 2, th->acc_r, th->acc_g, th->acc_b, 235);
    draw_text(frame_buf, px + 28, py + 24, cats[cur_cat].items[cur_item], 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    fill_rect(frame_buf, px + 24, py + 60, pw - 48, 2, th->acc_r, th->acc_g, th->acc_b, 180);

    if (cur_cat == 0 && cur_item == 1) {
        /* Live unified Theme selector (all 13 themes identical to PSP Phone, scrollable!) */
        int start = sub_sel > 6 ? sub_sel - 6 : 0;
        for (int i = start; i < NUM_THEMES && i < start + 7; i++) {
            int y = py + 78 + (i - start) * 58;
            if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 6, pw - 40, 44, th->hi_r, th->hi_g, th->hi_b, 120);
            fill_rect(frame_buf, px + 32, y + 2, 28, 28, themes[i].bg_r, themes[i].bg_g, themes[i].bg_b, 255);
            fill_rect(frame_buf, px + 44, y + 10, 14, 14, themes[i].hi_r, themes[i].hi_g, themes[i].hi_b, 255);
            draw_border(frame_buf, px + 32, y + 2, 28, 28, 2, themes[i].acc_r, themes[i].acc_g, themes[i].acc_b, 240);
            draw_text(frame_buf, px + 76, y + 6, themes[i].name, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, i == sub_sel ? 255 : 195);
            if (i == cur_theme) draw_text(frame_buf, px + pw - 110, y + 6, "ATTIVO", 2, th->acc_r, th->acc_g, th->acc_b, 255);
        }
        draw_text(frame_buf, px + 28, py + ph - 40, "X:APPLICA TEMA (13)   O:INDIETRO", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
    } else if (cur_cat == 0 && cur_item == 2) {
        /* Impostazioni Telefono (modificabili live anche dalla PSP XMB!) */
        const char *opts[6] = {
            opt_airplane ? "MODALITA AEREO: ON" : "MODALITA AEREO: OFF",
            opt_tones    ? "SUONERIA / TONI: ON" : "SUONERIA / TONI: OFF",
            "PROFILO PHONE:",
            "SFONDO PHONE:",
            "LINEA CHIAMATA:",
            orient_mode  ? "ROTAZIONE: AUTO (SENSORE)" : "ROTAZIONE: MANUALE"
        };
        const char *vals[6] = { "", "", p_profiles[p_profile], p_wp_names[p_wallpaper], p_lines[p_call_line], "" };
        for (int i = 0; i < 6; i++) {
            int y = py + 82 + i * 62;
            if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 8, pw - 40, 48, th->hi_r, th->hi_g, th->hi_b, 120);
            draw_text(frame_buf, px + 34, y + 4, opts[i], 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, i == sub_sel ? 255 : 200);
            if (vals[i][0]) draw_text(frame_buf, px + 290, y + 4, vals[i], 2, th->acc_r, th->acc_g, th->acc_b, 255);
        }
        draw_text(frame_buf, px + 28, py + ph - 40, "X:CAMBIA   O:INDIETRO", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
    } else if (cur_cat == 0 && cur_item == 3) {
        /* Impostazioni del sistema */
        const char *opts[3] = {
            orient_mode ? "ROTAZIONE: AUTO (SENSORE)" : "ROTAZIONE: MANUALE",
            "NOME SISTEMA: PSP PHONE",
            "RIAVVIA ORA"
        };
        for (int i = 0; i < 3; i++) {
            int y = py + 96 + i * 74;
            if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 10, pw - 40, 52, th->hi_r, th->hi_g, th->hi_b, 120);
            draw_text(frame_buf, px + 36, y + 6, opts[i], 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, i == sub_sel ? 255 : 195);
        }
        draw_text(frame_buf, px + 28, py + ph - 40, "X:CAMBIA/ESEGUI   O:INDIETRO", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
    } else if (cur_cat == 0 && cur_item == 4) {
        /* Data e Ora live adjustment */
        const char *lbl[4] = {"ORA (+1)", "MINUTI (+5)", "GIORNO (+1)", "MESE (+1)"};
        int vals[4] = {clk_hour, clk_min, clk_day, clk_mon};
        for (int i = 0; i < 4; i++) {
            int y = py + 92 + i * 70;
            if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 10, pw - 40, 50, 200, 240, 255, 55);
            draw_text(frame_buf, px + 36, y + 6, lbl[i], 3, 255, 255, 255, i == sub_sel ? 255 : 185);
            draw_2d(frame_buf, px + pw - 96, y + 6, vals[i], 3, 255, 240, 140, 255);
        }
        draw_text(frame_buf, px + 28, py + ph - 40, "X:INCREMENTA   O:INDIETRO", 2, 185, 232, 255, 220);
    } else if (cur_cat == 0 && cur_item == 0) {
        /* Connessione USB */
        draw_text(frame_buf, px + 28, py + 92,  usb_active ? "STATO: PENNA USB ATTIVA!" : "STATO: DISCONNESSA", 3,
                  usb_active ? 140 : 255, usb_active ? 255 : 255, usb_active ? 170 : 255, 255);
        draw_text(frame_buf, px + 28, py + 150, opt_usb_dual ? "MODALITA: DOPPIA UNITA (2 LUN)" : "MODALITA: SOLO INTERNA", 2, 220, 244, 255, 240);
        draw_text(frame_buf, px + 28, py + 190, "LUN 0: MEMORIA INTERNA (MMCBLK0P8)", 2, 210, 240, 255, 230);
        draw_text(frame_buf, px + 28, py + 224, "LUN 1: SCHEDA MICROSD (MMCBLK1P1)", 2, 210, 240, 255, 230);
        draw_text(frame_buf, px + 28, py + 272, chg_state == 1 ? "CAVO USB: IN RICARICA" : "CAVO USB: PRONTO", 2, 160, 255, 190, 240);
        draw_text(frame_buf, px + 28, py + ph - 40, usb_active ? "X:SCOLLEGA USB   O:INDIETRO" : "X:ATTIVA PENNA USB   O:INDIETRO", 2, 185, 232, 255, 220);
    } else if (cur_cat == 0 && cur_item == 5) {
        /* Risparmio Energetico: Luminosita LCD reale (DISP_BLS) + Vibrazione (MT6322 VIBR) */
        static const char *const bstr[5] = {"LUMINOSITA: 20%", "LUMINOSITA: 40%", "LUMINOSITA: 60%", "LUMINOSITA: 80%", "LUMINOSITA: 100%"};
        const char *popts[4] = { bstr[hw_bls_level % 5], opt_vibrate ? "VIBRAZIONE: ON" : "VIBRAZIONE: OFF", p_bat_pct ? "MOSTRA %: ON" : "MOSTRA %: OFF", "RICALIBRA INDICATORE" };
        for (int i = 0; i < 4; i++) {
            int y = py + 86 + i * 54;
            if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 10, pw - 40, 52, th->hi_r, th->hi_g, th->hi_b, 120);
            draw_text(frame_buf, px + 36, y + 6, popts[i], 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, i == sub_sel ? 255 : 195);
        }
        draw_text(frame_buf, px + 28, py + 320, "CARICA STIMATA", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
        draw_text(frame_buf, px + 240, py + 320, battery_percent_text(), 2, th->acc_r, th->acc_g, th->acc_b, 255);
        draw_text(frame_buf, px + 28, py + ph - 40, "X:CAMBIA   O:INDIETRO", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
    } else if (cur_cat == 0 && cur_item == 6) {
        /* Audio (MT6592 AFE + MT6322 + GPIO119 Ext Amp) */
        const char *aopts[4] = {
            opt_tones ? "TONI TASTI: ON" : "TONI TASTI: OFF",
            audio_spk_on ? "USCITA: SPEAKER" : "USCITA: SOLO CUFFIE",
            "VOLUME HW (0..7):",
            "TEST AUDIO (MELODIA)"
        };
        for (int i = 0; i < 4; i++) {
            int y = py + 84 + i * 64;
            if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 8, pw - 40, 48, th->hi_r, th->hi_g, th->hi_b, 120);
            draw_text(frame_buf, px + 34, y + 4, aopts[i], 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, i == sub_sel ? 255 : 200);
            if (i == 2) draw_2d(frame_buf, px + 320, y + 4, audio_vol, 2, th->acc_r, th->acc_g, th->acc_b, 255);
        }
        draw_text(frame_buf, px + 28, py + 356, audio_dma_running ? "AUDIO ALSA: IN RIPRODUZIONE" : "AUDIO ALSA: PRONTO", 2, th->acc_r, th->acc_g, th->acc_b, 240);
        draw_text(frame_buf, px + 28, py + ph - 40, "X:CAMBIA / SUONA   O:INDIETRO", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
    } else if (cur_cat == 0 && cur_item == 8) {
        /* Impostazioni di Rete: DHCP / Statico (Normale) + IPv4 / IPv6 */
        static const char *const vnames[3] = {"PROTOCOLLO: SOLO IPV4", "PROTOCOLLO: SOLO IPV6", "PROTOCOLLO: IPV4 + IPV6"};
        static const char *const pnames[3] = {"IP STATICO: 192.168.7.2", "IP STATICO: 192.168.1.50", "IP STATICO: 10.0.0.50"};
        const char *nopts[4] = {
            net_mode == 0 ? "MODALITA: DHCP (AUTO)" : "MODALITA: STATICO (NORMALE)",
            vnames[net_ip_ver % 3],
            pnames[net_static_preset % 3],
            "APPLICA E CONNETTI ORA"
        };
        for (int i = 0; i < 4; i++) {
            int y = py + 76 + i * 56;
            if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 6, pw - 40, 44, th->hi_r, th->hi_g, th->hi_b, 120);
            draw_text(frame_buf, px + 34, y + 4, nopts[i], 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, i == sub_sel ? 255 : 200);
        }
        draw_text(frame_buf, px + 28, py + 312, net_status, 2, th->acc_r, th->acc_g, th->acc_b, 255);
        draw_text(frame_buf, px + 28, py + 348, "IPV4:", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
        draw_text(frame_buf, px + 110, py + 348, net_ipv4_str, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        draw_text(frame_buf, px + 28, py + 382, "IPV6:", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
        draw_text(frame_buf, px + 110, py + 382, net_ipv6_str, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        draw_text(frame_buf, px + 28, py + ph - 40, "X:CAMBIA / APPLICA   O:INDIETRO", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
    } else if (cur_cat == 0 && cur_item == 10) {
        /* Info sistema */
        draw_text(frame_buf, px + 28, py + 92,  "DISPOSITIVO: MUCH SNAIL 78P01", 2, 230, 248, 255, 255);
        draw_text(frame_buf, px + 28, py + 128, "CPU: MT6592 8X CORTEX-A7 ARMV7", 2, 230, 248, 255, 255);
        draw_text(frame_buf, px + 28, py + 164, "KERNEL: LINUX 6.18.37 MAINLINE", 2, 230, 248, 255, 255);
        draw_text(frame_buf, px + 28, py + 200, "RAM: 2048 MB   DISPLAY: 720X1280", 2, 230, 248, 255, 255);
        draw_text(frame_buf, px + 28, py + 244, touch_ok ? "TOUCH FT5336: OK (I2C0)" : "TOUCH FT5336: ATTESA", 2, 160, 255, 190, 255);
        draw_text(frame_buf, px + 28, py + 280, mpu_ok   ? "ACCEL MPU6050: OK (I2C2)" : "ACCEL MPU6050: ATTESA", 2, 160, 255, 190, 255);
        draw_text(frame_buf, px + 28, py + 316, chg_state == 1 ? "CHARGER FAN5405: IN CARICA" : "CHARGER FAN5405: OK", 2, 160, 255, 190, 255);
        draw_text(frame_buf, px + 28, py + 352, emmc_mounted ? "EMMC INTERNA: MONTATA" : "EMMC INTERNA: NON MONTATA", 2, 160, 255, 190, 255);
        draw_text(frame_buf, px + 28, py + 388, sd_mounted ? "SCHEDA MICROSD: MONTATA" : "SCHEDA MICROSD: ASSENTE", 2, 160, 255, 190, 255);
        draw_text(frame_buf, px + 28, py + ph - 40, "O:INDIETRO", 2, 185, 232, 255, 220);
    } else if (cur_cat == 0 && cur_item == 11) {
        draw_text(frame_buf, px + 28, py + 120, "PREMI X PER RIAVVIARE ORA", 3, 255, 235, 140, 255);
        draw_text(frame_buf, px + 28, py + ph - 40, "X:RIAVVIA   O:ANNULLA", 2, 185, 232, 255, 220);
    } else if (cur_cat >= 1 && cur_cat <= 4) {
        /* Real PSP folder file list (FOTO / MUSICA / VIDEO / GIOCO) */
        draw_text(frame_buf, px + 28, py + 76, file_hint, 2, 185, 230, 255, 220);
        if (file_count == 0) {
            draw_text(frame_buf, px + 28, py + 140, "NESSUN FILE TROVATO.", 3, 255, 240, 170, 255);
            draw_text(frame_buf, px + 28, py + 190, "COPIA ISO/EBOOT/FOTO/MP3 NELLE", 2, 210, 240, 255, 230);
            draw_text(frame_buf, px + 28, py + 220, "CARTELLE PSP DELLA MEMORIA O SD.", 2, 210, 240, 255, 230);
        } else {
            int start = sub_sel > 5 ? sub_sel - 5 : 0;
            for (int i = start; i < file_count && i < start + 7; i++) {
                int y = py + 114 + (i - start) * 52;
                if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 6, pw - 40, 40, 200, 240, 255, 55);
                draw_text(frame_buf, px + 34, y + 4, file_list[i], 2, 255, 255, 255, i == sub_sel ? 255 : 195);
            }
        }
        if (launch_msg[0]) draw_text(frame_buf, px + 28, py + ph - 72, launch_msg, 2, 255, 220, 120, 255);
        draw_text(frame_buf, px + 28, py + ph - 40, "X:AVVIA   O:INDIETRO", 2, 185, 232, 255, 220);
    } else {
        draw_text(frame_buf, px + 28, py + 100, cats[cur_cat].sub[cur_item], 2, 230, 248, 255, 255);
        if (cur_cat == 0 && (cur_item == 7 || cur_item == 8)) {
            draw_text(frame_buf, px + 28, py + 150, "CHIP MTK CONNSYS: DRIVER 6.18 NON", 2, 255, 220, 150, 240);
            draw_text(frame_buf, px + 28, py + 184, "ANCORA DISPONIBILE. USA USB OTG.", 2, 255, 220, 150, 240);
        }
        draw_text(frame_buf, px + 28, py + ph - 40, "O:INDIETRO", 2, 185, 232, 255, 220);
    }
}

static void render_xmb_landscape(int fd, uint16_t *fb, int tick) {
    const unified_theme_t *th = &themes[cur_theme];
    uint32_t *d32 = (uint32_t *)frame_buf;
    const uint32_t *s32 = (const uint32_t *)bg_land;
    for (int i = 0; i < (PW * PH) / 2; i++) d32[i] = s32[i];

    anim_cat_x  += ((cur_cat  * 256) - anim_cat_x)  / 3;
    anim_item_y += ((cur_item * 256) - anim_item_y) / 3;

    /* XMB wave colored with the active unified theme's accent! */
    for (int layer = 0; layer < 18; layer++) {
        int alpha = (layer == 0) ? 170 : (layer == 9 ? 120 : 34);
        for (int x = 0; x < LW; x += 2) {
            int p1 = (x * 190 / LW) + tick + layer * 2;
            int p2 = (x * 300 / LW) - tick;
            int y = (LH * 55) / 100 + (fast_sin(p1) * 74) / 256 + (fast_sin(p2) * 34) / 256 + layer * 3;
            blendpx_mode(frame_buf, x, y, th->acc_r, th->acc_g, th->acc_b, alpha, 0);
            blendpx_mode(frame_buf, x + 1, y, th->acc_r, th->acc_g, th->acc_b, alpha, 0);
        }
    }

    draw_clock(frame_buf, LW - 390, 32, 3);
    draw_battery(frame_buf, LW - 95, 30, tick);

    int anchor_x = sub_open ? 230 : 390;
    int step_x = 168;
    int nav_y = 195;
    for (int i = 0; i < NUM_CATS; i++) {
        int cx = anchor_x + ((i * 256 - anim_cat_x) * step_x) / 256;
        if (cx < -70 || cx > (sub_open ? 590 : LW + 70)) continue;
        draw_psp_icon(frame_buf, i, cx, nav_y, i == cur_cat);
        if (i == cur_cat) {
            int len = 0; while (cats[i].name[len]) len++;
            draw_text(frame_buf, cx - len * 9, nav_y + 46, cats[i].name, 3, th->txt_r, th->txt_g, th->txt_b, 255);
        }
    }

    int sub_x = anchor_x - 36;
    int base_y = 330;
    for (int i = 0; i < cats[cur_cat].count; i++) {
        int rel = i * 256 - anim_item_y;
        int y = base_y + (rel * 72) / 256;
        if (y < 270 || y > LH - 88) continue;
        int sel = (i == cur_item);
        if (sel) {
            fill_rect(frame_buf, sub_x - 14, y - 10, sub_open ? 380 : 620, 56, th->hi_r, th->hi_g, th->hi_b, 100);
            fill_rect(frame_buf, sub_x - 14, y - 10, 5, 56, th->acc_r, th->acc_g, th->acc_b, 245);
        }
        fill_rect(frame_buf, sub_x, y + 4, 24, 24, sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, sel ? 245 : 140);
        fill_rect(frame_buf, sub_x + 5, y + 9, 14, 14, th->title_r, th->title_g, th->title_b, 200);
        draw_text(frame_buf, sub_x + 40, y + 2, cats[cur_cat].items[i], 3,
                  sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, sel ? 255 : 175);
        if (sel && !sub_open) {
            draw_text(frame_buf, sub_x + 40, y + 29, cats[cur_cat].sub[i], 2, th->txt_r, th->txt_g, th->txt_b, 225);
        }
    }

    if (sub_open) render_submenu_panel();

    draw_text(frame_buf, 36, LH - 36, "X:APRI  O:INDIETRO  SWITCH PHONE:TELEFONO",
              2, th->txt_r, th->txt_g, th->txt_b, 215);
    draw_text(frame_buf, LW - 310, LH - 36, orient_mode ? "ROT:AUTO" : "ROT:MANUALE",
              2, th->acc_r, th->acc_g, th->acc_b, 235);

    blit_fb(fd, fb);
}

#include "psp_phone_ui.h"

static void handle_submenu_confirm(void) {
        if (cur_cat == 0 && cur_item == 1) {
            cur_theme = sub_sel;
            build_land_bg();
            cfg_save();
        } else if (cur_cat == 0 && cur_item == 2) {
        if (sub_sel == 0) opt_airplane = !opt_airplane;
        else if (sub_sel == 1) opt_tones = !opt_tones;
        else if (sub_sel == 2) p_profile = (p_profile + 1) % 8;
        else if (sub_sel == 3) p_wallpaper = (p_wallpaper + 1) % 6;
        else if (sub_sel == 4) p_call_line = (p_call_line + 1) % 4;
        else if (sub_sel == 5) cycle_orient_mode();
    } else if (cur_cat == 0 && cur_item == 3) {
        if (sub_sel == 0) { cycle_orient_mode(); if (is_portrait) sub_open = 0; }
        else if (sub_sel == 2) do_reboot();
    } else if (cur_cat == 0 && cur_item == 4) {
        if (sub_sel == 0) clk_hour = (clk_hour + 1) % 24;
        else if (sub_sel == 1) clk_min = (clk_min + 5) % 60;
        else if (sub_sel == 2) clk_day = (clk_day % 31) + 1;
        else if (sub_sel == 3) clk_mon = (clk_mon % 12) + 1;
    } else if (cur_cat == 0 && cur_item == 0) {
        usb_mass_storage_toggle();
    } else if (cur_cat == 0 && cur_item == 5) {
        if (sub_sel == 0) hw_set_backlight_level(hw_bls_level + 1);
        else if (sub_sel == 2) toggle_battery_percent();
        else if (sub_sel == 3) recalibrate_indicator();
        else if (sub_sel == 1) { opt_vibrate = !opt_vibrate; if (opt_vibrate) hw_vibrate_pulse(3); }
    } else if (cur_cat == 0 && cur_item == 6) {
        if (sub_sel == 0) opt_tones = !opt_tones;
        else if (sub_sel == 1) audio_gpio119_speaker(!audio_spk_on);
        else if (sub_sel == 2) { audio_vol = (audio_vol + 1) % 8; audio_apply_hw_volume(); audio_play_xmb_confirm(); }
        else if (sub_sel == 3) audio_play_boot_chime();
    } else if (cur_cat == 0 && cur_item == 8) {
        if (sub_sel == 0) net_mode = !net_mode;
        else if (sub_sel == 1) net_ip_ver = (net_ip_ver + 1) % 3;
        else if (sub_sel == 2) net_static_preset = (net_static_preset + 1) % 3;
        else if (sub_sel == 3) net_apply_settings();
    } else if (cur_cat == 0 && cur_item == 11) {
        do_reboot();
    } else if (cur_cat == 4 && file_count > 0 && sub_sel < file_count) {
        launch_game_file(file_paths[sub_sel]);
    }
}

static int submenu_max_items(void) {
    if (cur_cat == 0 && cur_item == 1) return NUM_THEMES;
    if (cur_cat == 0 && cur_item == 2) return 6;
    if (cur_cat == 0 && cur_item == 3) return 3;
    if (cur_cat == 0 && cur_item == 4) return 4;
    if (cur_cat == 0 && cur_item == 5) return 4;
    if (cur_cat == 0 && cur_item == 6) return 4;
    if (cur_cat == 0 && cur_item == 8) return 4;
    if (cur_cat >= 1 && cur_cat <= 4) return file_count > 0 ? file_count : 1;
    return 1;
}

/* Persistent settings store (/persist/pspphone.cfg, fallback /mnt/internal/pspphone.cfg) */
typedef struct {
    uint32_t magic;
    int32_t theme, wallpaper, orient, vol, bls, tones, vibr, airplane, profile, call_line, net_mode, net_ver, net_preset, battery_percent;
} psp_cfg_t;

static void cfg_save(void) {
    psp_cfg_t c = { 0x50535031u, cur_theme, p_wallpaper, orient_mode, audio_vol, hw_bls_level,
                    opt_tones, opt_vibrate, opt_airplane, p_profile, p_call_line, net_mode, net_ip_ver, net_static_preset, p_bat_pct };
    const char *path = persist_mounted ? "/persist/pspphone.cfg" : "/mnt/internal/pspphone.cfg";
    int fd = (int)sc3(5, (long)path, 1 | 64 | 512, 0644);
    if (fd >= 0) { sc3(4, fd, (long)&c, sizeof(c)); sc1(6, fd); }
}

static void cfg_load(void) {
    psp_cfg_t c;
    int fd = (int)sc3(5, (long)"/persist/pspphone.cfg", 0, 0);
    if (fd < 0) fd = (int)sc3(5, (long)"/mnt/internal/pspphone.cfg", 0, 0);
    if (fd < 0) return;
    long n = sc3(3, fd, (long)&c, sizeof(c));
    sc1(6, fd);
    if ((n == (long)sizeof(c) || n == (long)(sizeof(c) - sizeof(c.battery_percent))) && c.magic == 0x50535031u) {
        if (n == (long)sizeof(c)) p_bat_pct = !!c.battery_percent;
        if (c.theme >= 0 && c.theme < NUM_THEMES) cur_theme = c.theme;
        if (c.wallpaper >= 0 && c.wallpaper < 6) p_wallpaper = c.wallpaper;
        orient_mode = c.orient ? 1 : 0;
        if (c.vol >= 0 && c.vol < 8) { audio_vol = c.vol; audio_apply_hw_volume(); }
        if (c.bls >= 0 && c.bls < 5) hw_set_backlight_level(c.bls);
        opt_tones = c.tones ? 1 : 0;
        opt_vibrate = c.vibr ? 1 : 0;
        opt_airplane = c.airplane ? 1 : 0;
        if (c.profile >= 0 && c.profile < 8) p_profile = c.profile;
        if (c.call_line >= 0 && c.call_line < 4) p_call_line = c.call_line;
        net_mode = c.net_mode ? 1 : 0;
        if (c.net_ver >= 0 && c.net_ver < 3) net_ip_ver = c.net_ver;
        if (c.net_preset >= 0 && c.net_preset < 3) net_static_preset = c.net_preset;
        build_land_bg();
    }
}

enum display_mode { DISPLAY_ACTIVE, DISPLAY_OFF, DISPLAY_LOCK };
static enum display_mode display_mode;
static unsigned last_activity;

static unsigned now_ms(void) {
    long ts[2] = {0, 0};
    sc3(263, 1, (long)ts, 0); /* ARM clock_gettime(CLOCK_MONOTONIC) */
    return (unsigned)ts[0] * 1000u + ts[1] / 1000000;
}

static int power_pressed(void) {
    static int released;
    uint16_t value;
    /* Stock upmu_get_pwrkey_deb: register 0x142, bit 1, active low. */
    if (!pmic_read_checked(pwrap_mmio, 0x142, &value)) return 0;
    if (value & 2) { released = 1; return 0; }
    int edge = released;
    released = 0;
    return edge;
}

static void set_display(enum display_mode mode, unsigned now) {
    display_mode = mode;
    last_activity = now;
    if (mode == DISPLAY_ACTIVE) hw_set_backlight_level(hw_bls_level);
    else if (bls_mmio) bls_mmio[0xa0 / 4] = mode == DISPLAY_OFF ? 0 : 100;
}

static void draw_locked(int fd, uint16_t *fb, unsigned now) {
    for (int i = 0; i < PW*PH; i++) frame_buf[i] = 0;
    if (display_mode == DISPLAY_LOCK) {
        int w = is_portrait ? PW : LW, h = is_portrait ? PH : LH;
        int y = h / 3 + (int)((now / 4000) % 4) * 18;
        draw_clock(frame_buf, w / 2 - 140, y, 4);
        draw_text(frame_buf, w / 2 - 138, y + 72, "TOCCA PER SBLOCCARE", 2, 200, 220, 240, 240);
    }
    blit_fb(fd, fb);
}

#include "kpoc.h"

void _start(void) {
    sc5(21, (long)"devtmpfs", (long)"/dev", (long)"devtmpfs", 0, 0);
    sc5(21, (long)"sysfs",    (long)"/sys", (long)"sysfs",    0, 0);
    sc5(21, (long)"proc",     (long)"/proc",(long)"proc",     0, 0);
    sc3(14, (long)"/dev/fb0",   0020600, (29 << 8) | 0);
    sc3(14, (long)"/dev/tty0",  0020600, (4  << 8) | 0);
    sc3(14, (long)"/dev/mem",   0020600, (1  << 8) | 1);
    sc3(14, (long)"/dev/i2c-0", 0020600, (89 << 8) | 0);
    sc3(14, (long)"/dev/i2c-1", 0020600, (89 << 8) | 1);
    sc3(14, (long)"/dev/i2c-2", 0020600, (89 << 8) | 2);

    /* Switch /dev/tty0 to KD_GRAPHICS so kernel printk/fbcon NEVER draws over XMB */
    int ttyfd = (int)sc3(5, (long)"/dev/tty0", 2, 0);
    if (ttyfd >= 0) {
        sc3(54, ttyfd, 0x4B3A /* KDSETMODE */, 1 /* KD_GRAPHICS */);
    }

    int wfd = (int)sc3(5, (long)"/dev/watchdog0", 2, 0);
    if (wfd >= 0) { sc3(4, wfd, (long)"V", 1); sc1(6, wfd); }

    int mfd = (int)sc3(5, (long)"/dev/mem", 2, 0);
    if (mfd >= 0) {
        long paddr = sc6(192, 0, 4096, 3, 1, mfd, 0x10003);
        if (!(paddr < 0 && paddr > -4096)) {
            volatile uint32_t *peri = (volatile uint32_t *)paddr;
            peri[0x10 / 4] = (1u << 10) | (1u << 12) | (1u << 13) | (1u << 14) | (1u << 24) | (1u << 25) | (1u << 26) | (1u << 27) | (1u << 30) | (1u << 31);
            peri[0x14 / 4] = (1u << 1);
        }
        long gaddr = sc6(192, 0, 4096, 3, 1, mfd, 0x10005);
        if (!(gaddr < 0 && gaddr > -4096)) gpio_base = (volatile uint8_t *)gaddr;
        long waddr = sc6(192, 0, 4096, 3, 1, mfd, 0x10007);
        if (!(waddr < 0 && waddr > -4096)) { wdt_base = (volatile uint32_t *)waddr; wdt_disarm_and_kick(); }
        /* Power on VGP1 (2.8V) on MT6322 PMIC for FT5336 touchscreen */
        pmic_enable_vgp1(mfd);
        /* Map MT6592 I2C0 (0x11007000), I2C1 (0x11008000), I2C2 (0x11009000) for direct PIO */
        long i0 = sc6(192, 0, 4096, 3, 1, mfd, 0x11007);
        if (!(i0 < 0 && i0 > -4096)) i2c0_mmio = (volatile uint32_t *)i0;
        long i1 = sc6(192, 0, 4096, 3, 1, mfd, 0x11008);
        if (!(i1 < 0 && i1 > -4096)) i2c1_mmio = (volatile uint32_t *)i1;
        long i2 = sc6(192, 0, 4096, 3, 1, mfd, 0x11009);
        if (!(i2 < 0 && i2 > -4096)) i2c2_mmio = (volatile uint32_t *)i2;
        sleep_ms(120);
        mpu6050_init_i2c();
    }

    init_gpio_baseline();

    int fd = (int)sc3(5, (long)"/dev/fb0", 2, 0);
    if (fd < 0) { for (;;) sleep_ms(1000); }
    long addr = sc6(192, 0, FB_BYTES, 3, 1, fd, 0);
    uint16_t *fb = (addr < 0 && addr > -4096) ? (uint16_t *)0 : (uint16_t *)addr;
    g_fbfd = fd;
    g_fb = fb;
    fb_take_display(fd);

    init_sin();
    cur_cat = 4; cur_item = 0;
    build_land_bg();
    build_port_bg();
    /* LK booted us for power-off charging: no system, only the charging screen. */
    int kpoc = kpoc_is_charging_boot();
    /* Boot directly into PSP Phone mode by default! */
    if (!kpoc) render_psp_phone_portrait(fd, fb, 0);
    mt6592_audio_init(mfd);
    mt6592_hw_init(mfd);
    hw_poll_battery();
    if (kpoc) kpoc_run(fd, fb); /* never returns: reboot or power off */
    mount_storage();
    cfg_load();
    set_display(DISPLAY_ACTIVE, now_ms());
    p_load_calls_and_sms();
    audio_play_boot_chime();

    int tick = 0, sec_div = 0, prev_touch = 0, prev_chg_plug = 0;
    for (;;) {
        mt6592_audio_pump();
        hw_vibrate_tick();
        if ((tick & 31) == 0) {
            wdt_disarm_and_kick();
            fan5405_poll_charger();
            hw_poll_battery();
            /* Auto-mount USB Mass Storage when plugged into PC (PSP style!) */
            int plugged = (chg_state > 0);
            if (opt_usb_auto && plugged != prev_chg_plug) {
                prev_chg_plug = plugged;
                if (plugged && !usb_active) usb_mass_storage_toggle();
                else if (!plugged && usb_active) usb_mass_storage_toggle();
            }
        }
        if (++sec_div >= 30) {
            sec_div = 0;
            if (++clk_sec >= 60) {
                clk_sec = 0;
                if (++clk_min >= 60) { clk_min = 0; clk_hour = (clk_hour + 1) % 24; }
            }
        }

        /* Touch handling */
        int tx = 0, ty = 0;
        int touching = ft5336_read(&tx, &ty);
        unsigned now = now_ms();
        int power = power_pressed();
        int consume_input = display_mode != DISPLAY_ACTIVE || power;
        if (power) {
            set_display(display_mode == DISPLAY_OFF ? DISPLAY_LOCK : DISPLAY_OFF, now);
        } else if (touching && !prev_touch && display_mode == DISPLAY_LOCK) {
            set_display(DISPLAY_ACTIVE, now);
        } else if (touching && !prev_touch && display_mode == DISPLAY_OFF) {
            set_display(DISPLAY_LOCK, now);
        }
        if (!consume_input && touching) last_activity = now;
        if (!consume_input && touching && !prev_touch) {
            if (is_portrait) {
                p_handle_touch(tx, ty);
            } else if (sub_open) {
                sub_open = 0;
            } else {
                int lx = ty, ly = (PW - 1) - tx;
                if (ly < 270) {
                    if (lx < 390) { cur_cat = (cur_cat + NUM_CATS - 1) % NUM_CATS; cur_item = 0; anim_item_y = 0; audio_play_xmb_click(); }
                    else if (lx > 520) { cur_cat = (cur_cat + 1) % NUM_CATS; cur_item = 0; anim_item_y = 0; audio_play_xmb_click(); }
                    else if (cur_cat == 6) { is_portrait = 1; p_screen = PS_HOME; sub_open = 0; audio_play_xmb_confirm(); }
                } else {
                    if (cur_cat == 6) { is_portrait = 1; p_screen = PS_HOME; sub_open = 0; audio_play_xmb_confirm(); }
                    else { sub_open = 1; sub_sel = 0; audio_play_xmb_confirm(); }
                }
            }
        }
        prev_touch = touching;

        /* MPU6050 auto-rotate ONLY when explicitly enabled (orient_mode == 1) */
        if ((tick & 7) == 0 && orient_mode == 1) {
            int ax = 0, ay = 0;
            if (mpu6050_read_accel(&ax, &ay) == 0) {
                mpu_ok = 1; last_ax = ax; last_ay = ay;
                int aax = ax < 0 ? -ax : ax;
                int aay = ay < 0 ? -ay : ay;
                if (aay > aax + 3500) is_portrait = 1;
                else if (aax > aay + 3500) is_portrait = 0;
            }
        }

        /* GPIO buttons: poll ONLY the 14 real gamepad GPIOs (no spurious system GPIO noise!) */
        int hit_pin = -1;
        if (gpio_base) {
            for (int i = 0; i < 14; i++) {
                int p = gpins_78p01[i];
                uint8_t v = (uint8_t)gpio_read_raw(p);
                if (v != prev_gpio[p]) {
                    if (v != idle_gpio[p]) hit_pin = p;
                    prev_gpio[p] = v;
                }
            }
        }
        if (hit_pin < 0) hit_pin = hw_poll_joystick_dir();
        if (hit_pin >= 0 && !consume_input) {
            last_activity = now;
            if (hit_pin == 5) { /* TRIANGLE -> manual switch shortcut */
                is_portrait = !is_portrait;
                sub_open = 0;
            } else if (is_portrait) {
                p_handle_key(hit_pin);
            } else if (sub_open) {
                int n = submenu_max_items();
                if (hit_pin == 92 || hit_pin == 6) { sub_open = 0; audio_play_xmb_back(); } /* CIRCLE / BACK */
                else if (hit_pin == 82 && n > 1) { sub_sel = (sub_sel + 1) % n; audio_play_xmb_click(); }
                else if ((hit_pin == 114 || hit_pin == 168) && n > 1) { sub_sel = (sub_sel + n - 1) % n; audio_play_xmb_click(); }
                else if (hit_pin == 167) { audio_play_xmb_confirm(); handle_submenu_confirm(); }
            } else {
                if (hit_pin == 83 || hit_pin == 117) { cur_cat = (cur_cat + NUM_CATS - 1) % NUM_CATS; cur_item = 0; anim_item_y = 0; audio_play_xmb_click(); } /* LEFT / L1 */
                else if (hit_pin == 81 || hit_pin == 118) { cur_cat = (cur_cat + 1) % NUM_CATS; cur_item = 0; anim_item_y = 0; audio_play_xmb_click(); } /* RIGHT / R1 */
                else if (hit_pin == 82) { cur_item = (cur_item + 1) % cats[cur_cat].count; audio_play_xmb_click(); } /* DOWN */
                else if (hit_pin == 114 || hit_pin == 168) { cur_item = (cur_item + cats[cur_cat].count - 1) % cats[cur_cat].count; audio_play_xmb_click(); } /* UP */
                else if (hit_pin == 3) { is_portrait = 1; p_screen = PS_HOME; sub_open = 0; audio_play_xmb_confirm(); } /* HOME -> Phone */
                else if (hit_pin == 167) {
                    audio_play_xmb_confirm();
                    if (cur_cat == 6) {
                        /* SWITCH PHONE -> return to PSP Phone! */
                        is_portrait = 1;
                        p_screen = PS_HOME;
                        sub_open = 0;
                    } else {
                        if (cur_cat >= 1 && cur_cat <= 4) load_psp_files_for_selection(cur_cat, cur_item);
                        else if (cur_cat == 0 && cur_item == 9) mount_storage();
                        sub_open = 1;
                        sub_sel = (cur_cat == 0 && cur_item == 1) ? cur_theme : 0;
                    }
                }
            }
        }

        if (display_mode == DISPLAY_ACTIVE && now-last_activity >= 60000)
            set_display(DISPLAY_OFF, now);
        if (display_mode == DISPLAY_LOCK && now-last_activity >= 15000)
            set_display(DISPLAY_OFF, now);
        if (display_mode == DISPLAY_ACTIVE && now-last_activity >= 50000 && bls_mmio)
            bls_mmio[0xa0/4] = 100;
        else if (display_mode == DISPLAY_ACTIVE && last_activity == now)
            hw_set_backlight_level(hw_bls_level);
        if (display_mode != DISPLAY_ACTIVE) draw_locked(fd, fb, now);
        else if (is_portrait) render_psp_phone_portrait(fd, fb, tick);
        else render_xmb_landscape(fd, fb, tick);

        tick = (tick + 2) & 255;
        for (int slice = 0; slice < 3; slice++) { sleep_ms(11); mt6592_audio_pump(); }
    }
}
