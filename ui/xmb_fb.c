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
static inline long sc2(long n, long a, long b) {
    register long r7 __asm__("r7") = n;
    register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r1), "r"(r7) : "memory");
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
static int usb_active;
static int emmc_mounted;
static int system_mounted;
static const char *launch_msg;
static char driver_update_status[128];
static char firmware_update_status[128];
static long firmware_update_pid = -1;
static int firmware_update_progress;
static int firmware_update_active;
static int firmware_update_landscape_ready(void);
static void show_driver_update_status(void) {
    int fd = (int)sc3(5, (long)"/persist/driver-update/status", 0, 0);
    if (fd < 0) { launch_msg = "PACCHETTO IN /PSP/UPDATE/DRIVERS"; return; }
    long n = sc3(3, fd, (long)driver_update_status, sizeof(driver_update_status) - 1);
    sc1(6, fd);
    if (n <= 0) { launch_msg = "AGGIORNAMENTO DRIVER NON RIUSCITO"; return; }
    driver_update_status[n] = 0;
    while (n > 0 && (driver_update_status[n - 1] == '\n' || driver_update_status[n - 1] == '\r'))
        driver_update_status[--n] = 0;
    launch_msg = driver_update_status;
}
static void recover_driver_update(void) {
    if (!system_mounted) return;
    long pid = sc1(2, 0);
    if (pid == 0) {
        static char *const argv[] = { "sh", "/system/bin/driver_update.sh", "recover", 0 };
        static char *const envp[] = { "PATH=/bin:/sbin:/system/bin", "HOME=/", 0 };
        sc3(11, (long)"/bin/busybox", (long)argv, (long)envp);
        sc1(1, 127);
    }
    if (pid > 0) {
        int status = -1;
        sc4(114, pid, (long)&status, 0, 0);
        show_driver_update_status();
    }
}
static void start_firmware_update(void) {
    if (!firmware_update_landscape_ready()) { launch_msg = "PASSA A XMB ORIZZONTALE PER AGGIORNARE"; return; }
    if (usb_active || !emmc_mounted) { launch_msg = "ESPelli USB E MONTA LA MEMORY STICK"; return; }
    if (firmware_update_pid > 0) { launch_msg = "AGGIORNAMENTO FIRMWARE GIA IN CORSO"; return; }
    long pid = sc1(2, 0);
    if (pid == 0) {
        static char *const argv[] = { "psp-update", "install",
                                      "/mnt/internal/PSP/UPDATE/PSPPhone-update.PUP78", 0 };
        static char *const envp[] = { "PATH=/bin:/sbin", "HOME=/", 0 };
        sc3(11, (long)"/bin/psp-update", (long)argv, (long)envp);
        sc1(1, 127);
    }
    if (pid > 0) {
        firmware_update_pid = pid;
        firmware_update_active = 1;
        firmware_update_progress = 0;
        launch_msg = "AGGIORNAMENTO AVVIATO: NON SPEGNERE IL TELEFONO";
    } else launch_msg = "ERRORE AVVIO AGGIORNAMENTO FIRMWARE";
}
static void poll_firmware_update(void) {
    if (firmware_update_pid <= 0) return;
    int pfd = (int)sc3(5, (long)"/persist/firmware-update/progress", 0, 0);
    if (pfd >= 0) {
        char pbuf[8];
        long pn = sc3(3, pfd, (long)pbuf, sizeof(pbuf) - 1);
        sc1(6, pfd);
        if (pn > 0) {
            int value = 0;
            for (long i = 0; i < pn && pbuf[i] >= '0' && pbuf[i] <= '9'; i++)
                value = value * 10 + pbuf[i] - '0';
            if (value >= 0 && value <= 100) firmware_update_progress = value;
        }
    }
    int fd = (int)sc3(5, (long)"/persist/firmware-update/status", 0, 0);
    if (fd >= 0) {
        long n = sc3(3, fd, (long)firmware_update_status, sizeof(firmware_update_status) - 1);
        sc1(6, fd);
        if (n > 0) {
            firmware_update_status[n] = 0;
            while (n > 0 && (firmware_update_status[n - 1] == '\n' || firmware_update_status[n - 1] == '\r'))
                firmware_update_status[--n] = 0;
            launch_msg = firmware_update_status;
        }
    }
    int status = 0;
    if (sc4(114, firmware_update_pid, (long)&status, 1, 0) == firmware_update_pid) {
        firmware_update_pid = -1;
        firmware_update_active = 0;
        if (status != 0 && (!launch_msg || !launch_msg[0])) launch_msg = "AGGIORNAMENTO FIRMWARE FALLITO";
    }
}
static void bg_shutdown(int reboot);
static void do_reboot(void) {
    bg_shutdown(1);
    sc4(88, 0xfee1deadL, 672274793L, 0x01234567L, 0);
}

/* Apply a hash-checked driver package from the Memory Stick. The updater
 * validates and backs up every module before touching the read-only system. */
static void start_driver_update(void) {
    if (usb_active) { launch_msg = "SCOLLEGA USB PRIMA DI AGGIORNARE"; return; }
    long pid = sc1(2, 0);
    if (pid == 0) {
        static char *const argv[] = { "sh", "/system/bin/driver_update.sh", "install",
                                      "/mnt/internal/PSP/UPDATE/DRIVERS", 0 };
        static char *const envp[] = { "PATH=/bin:/sbin:/system/bin", "HOME=/", 0 };
        sc3(11, (long)"/bin/busybox", (long)argv, (long)envp);
        sc1(1, 127);
    }
    if (pid > 0) {
        int status = -1;
        sc4(114, pid, (long)&status, 0, 0);
        show_driver_update_status();
    } else launch_msg = "ERRORE AVVIO AGGIORNAMENTO";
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

#define PSP_PIN_START 11
#define PSP_PIN_SELECT 74

static const int gpins_78p01[14] = { 3, 5, 6, PSP_PIN_START, PSP_PIN_SELECT, 81, 82, 83, 92, 114, 117, 118, 167, 168 };

static void init_select_gpio(void) {
    if (!gpio_base) return;
    /* Stock keypad setup: GPIO function, input, active-low with pull-up.
     * LK leaves GPIO74 in alternate mode with its direction bit set. */
    volatile uint32_t *gpio = (volatile uint32_t *)gpio_base;
    const unsigned group = PSP_PIN_SELECT & ~15u;
    const uint32_t bit = 1u << (PSP_PIN_SELECT & 15);
    const unsigned mode = 0x600 + (PSP_PIN_SELECT / 5) * 0x10;
    const unsigned shift = (PSP_PIN_SELECT % 5) * 3;
    gpio[mode / 4] &= ~(7u << shift);
    gpio[(group + 0x08) / 4] = bit;          /* DIR clear */
    /* GPIO74 uses the keypad PUPD register, not the general pull banks. */
    gpio[0xDA4 / 4] = 1u << 0;              /* enable pull */
    gpio[0xDA8 / 4] = 1u << 2;              /* select pull-up */
    /* Stock keypad setup for L1 (GPIO 117) and R1 (GPIO 118): MODE 0, INPUT, PULL-UP.
     * LK leaves GPIO 117/118 with DIR=1 (output) and PULLEN=0. */
    gpio[0x770 / 4] &= ~((7u << 6) | (7u << 9)); /* MODE 0 for GPIO 117, 118 */
    gpio[0x078 / 4] = (1u << 5) | (1u << 6);     /* DIR clear (input) */
    gpio[0x174 / 4] = (1u << 5) | (1u << 6);     /* PULLEN set */
    gpio[0x274 / 4] = (1u << 5) | (1u << 6);     /* PULLSEL set (pull-up) */
}

static void init_gpio_baseline(void) {
    if (!gpio_base) return;
    /* Do NOT touch pull registers (0x100/0x200 differ on MT6592 high pins); sample clean idle state */
    for (int p = 0; p < 200; p++) {
        uint8_t v = (uint8_t)gpio_read_raw(p);
        idle_gpio[p] = p == PSP_PIN_SELECT ? 1 : v;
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
static int firmware_update_landscape_ready(void) { return !is_portrait; }
static int orient_mode = 0; /* 0=MANUALE (default, no auto-switch), 1=AUTO (SENSORE) */
static int mpu_ok = 0;
static int touch_ok = 0;
static int charger_register = -1;
static int charger_sample = -1;
static int chg_state = 0; /* 0=unknown/ready, 1=charging, 2=full */
static int chg_full_latch;
static volatile uint32_t *i2c0_mmio = (volatile uint32_t *)0;
static volatile uint32_t *i2c1_mmio = (volatile uint32_t *)0;
static volatile uint32_t *i2c2_mmio = (volatile uint32_t *)0;
static int i2c0_err = 0, i2c2_err = 0;
static int last_ax = 0, last_ay = 0;
static int last_tx = -1, last_ty = -1;

/* Live user-configurable unified PSP + Phone settings */
static int cur_theme = 0; /* 0..12 shared by PSP Phone and PSP XMB! */
static unsigned char ring_mode[8];   /* ringer.h */
static uint32_t ring_modes_pack(void) {
    uint32_t v = 0;
    for (int i = 0; i < 8; i++) v |= (uint32_t)(ring_mode[i] & 15u) << (i * 4);
    return v;
}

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
static int opt_usb_auto = 0;
static int opt_key_unlock = 1; /* 1=Unlock screensaver with console buttons too */
static const unsigned screensaver_seconds[] = {0, 30, 60, 120, 300, 600};
static const char *const screensaver_labels[] = {"DISATTIVATO", "30 SECONDI", "1 MINUTO", "2 MINUTI", "5 MINUTI", "10 MINUTI"};
#define SCREENSAVER_CHOICES ((int)(sizeof(screensaver_seconds) / sizeof(screensaver_seconds[0])))
static int opt_screensaver = 2;

static int usb_active = 0;
static int diag_active;
static void mount_storage(void);
static int phone_settings_open = 0;
static int phone_set_sel = 0;
static int emmc_mounted = 0;
static const char *internal_fs = "NON MONTATA";
static int persist_mounted;
static unsigned now_ms(void);
static int sd_mounted = 0;

static int write_file_str(const char *path, const char *val) {
    int fd = (int)sc3(5, (long)path, 01101 /* O_WRONLY|O_CREAT|O_TRUNC */, 0644);
    if (fd < 0) fd = (int)sc3(5, (long)path, 1 /* O_WRONLY */, 0);
    if (fd < 0) return 0;
    long n = 0; while (val[n]) n++;
    long written = sc3(4, fd, (long)val, n);
    sc1(6, fd);
    return written == n;
}

/* ARM EABI open(2): this flag differs from asm-generic. */
#define ARM_O_DIRECTORY 040000

static void find_first_udc(char *out, int cap) {
    out[0] = 0;
    int dfd = (int)sc3(5, (long)"/sys/class/udc", ARM_O_DIRECTORY, 0);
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

static void str_cat_path(char *dst, int cap, const char *dir, const char *name) {
    int i = 0;
    while (*dir && i < cap - 2) dst[i++] = *dir++;
    if (i > 0 && dst[i - 1] != '/' && i < cap - 2) dst[i++] = '/';
    while (*name && i < cap - 1) dst[i++] = *name++;
    dst[i] = 0;
}

/* One composite USB gadget, bound once at boot and never torn down:
 *   - acm.GS0:          serial port with a busybox shell (debug, /dev/ttyACM* on the PC)
 *   - mass_storage.0:   lun.0 internal memory, lun.1 microSD, lun.2 diagnostic CD
 * The disks are "inserted" only when the user picks USB mode, like a PSP; until
 * then the PC sees empty removable drives. Swapping media on a bound gadget is
 * what the removable/forced_eject attributes are for, so the UDC is never
 * rebound and the serial shell survives USB mode changes. */
#define UG "/sys/kernel/config/usb_gadget/g1"
#define UG_MS UG "/functions/mass_storage.0"
static int usb_gadget_bound = 0;
static const char *usb_gadget_error = "NON AVVIATO";

static int ug_path_exists(const char *path) {
    int fd = (int)sc3(5, (long)path, 0, 0);
    if (fd < 0) return 0;
    sc1(6, fd);
    return 1;
}

static void ug_lun_eject(int n) {
    char path[96];
    str_cat_path(path, sizeof(path), UG_MS, n == 0 ? "lun.0" : n == 1 ? "lun.1" : "lun.2");
    char attr[112];
    str_cat_path(attr, sizeof(attr), path, "forced_eject");
    write_file_str(attr, "1\n");
    str_cat_path(attr, sizeof(attr), path, "file");
    write_file_str(attr, "\n");
}

static int ug_lun_insert(int n, const char *file) {
    char path[96], attr[112], value[72];
    str_cat_path(path, sizeof(path), UG_MS, n == 0 ? "lun.0" : n == 1 ? "lun.1" : "lun.2");
    str_cat_path(attr, sizeof(attr), path, "file");
    int i = 0;
    while (file[i] && i < (int)sizeof(value) - 2) { value[i] = file[i]; i++; }
    value[i++] = '\n'; value[i] = 0;
    return write_file_str(attr, value);
}

static void usb_shell_spawn(void);

static int usb_gadget_start(void) {
    if (usb_gadget_bound) return 1;
    sc5(21, (long)"configfs", (long)"/sys/kernel/config", (long)"configfs", 0, 0);
    if (!ug_path_exists("/sys/kernel/config/usb_gadget")) { usb_gadget_error = "CONFIGFS ASSENTE"; return 0; }
    sc3(39, (long)UG, 0755, 0);
    write_file_str(UG "/idVendor", "0x1d6b\n");
    write_file_str(UG "/idProduct", "0x0104\n");
    write_file_str(UG "/bcdDevice", "0x0618\n");
    sc3(39, (long)UG "/strings/0x409", 0755, 0);
    write_file_str(UG "/strings/0x409/manufacturer", "MUCH\n");
    write_file_str(UG "/strings/0x409/product", "78P01 PSP Phone\n");
    write_file_str(UG "/strings/0x409/serialnumber", "78P01PSP\n");
    sc3(39, (long)UG "/configs/c.1", 0755, 0);
    sc3(39, (long)UG "/configs/c.1/strings/0x409", 0755, 0);
    write_file_str(UG "/configs/c.1/strings/0x409/configuration", "Debug + Memory\n");
    write_file_str(UG "/configs/c.1/MaxPower", "500\n");

    sc3(39, (long)UG "/functions/acm.GS0", 0755, 0);
    sc3(39, (long)UG_MS, 0755, 0);
    sc3(39, (long)UG_MS "/lun.1", 0755, 0);
    sc3(39, (long)UG_MS "/lun.2", 0755, 0);
    if (!ug_path_exists(UG_MS "/lun.2/file")) { usb_gadget_error = "ERRORE LUN"; return 0; }
    /* Windows/Linux probe reads near the end of the LUN: a STALL there hangs
     * the MUSB bulk-in endpoint, so pad short reads instead of halting. */
    write_file_str(UG_MS "/stall", "0\n");
    write_file_str(UG_MS "/lun.0/removable", "1\n");
    write_file_str(UG_MS "/lun.1/removable", "1\n");
    write_file_str(UG_MS "/lun.2/removable", "1\n");
    write_file_str(UG_MS "/lun.2/cdrom", "1\n");
    write_file_str(UG_MS "/lun.2/ro", "1\n");
    write_file_str(UG_MS "/lun.0/inquiry_string", "MUCH    MEMORIA INTERNA 0618\n");
    write_file_str(UG_MS "/lun.1/inquiry_string", "MUCH    MICROSD         0618\n");
    write_file_str(UG_MS "/lun.2/inquiry_string", "MUCH    PSPDIAG         0618\n");

    /* __NR_symlink = 83; -17 = already linked */
    sc3(83, (long)UG "/functions/acm.GS0", (long)UG "/configs/c.1/acm.GS0", 0);
    sc3(83, (long)UG_MS, (long)UG "/configs/c.1/mass_storage.0", 0);

    char udc[64];
    find_first_udc(udc, sizeof(udc));
    if (!udc[0]) { usb_gadget_error = "UDC ASSENTE"; return 0; }
    int fd = (int)sc3(5, (long)UG "/UDC", 1, 0);
    if (fd < 0) { usb_gadget_error = "ERRORE UDC"; return 0; }
    int len = 0; while (udc[len]) len++;
    long r = sc3(4, fd, (long)udc, len);
    sc1(6, fd);
    if (r != len && r != -16 /* EBUSY: already bound to us */) {
        usb_gadget_error = r == -16 ? "UDC OCCUPATO" : "ERRORE BIND";
        return 0;
    }
    usb_gadget_bound = 1;
    usb_gadget_error = "";
    usb_shell_spawn();
    return 1;
}

/* Busybox shell on the gadget serial port. A dedicated child keeps respawning
 * it, so a PC disconnect (hangup) just restarts it. PID 1 only ever waits for
 * specific PIDs, so this child is never reaped by mistake. */
static void usb_shell_spawn(void) {
    static int spawned;
    if (spawned) return;
    long pid = sc1(2, 0); /* fork */
    if (pid != 0) { if (pid > 0) spawned = 1; return; }
    /* Close all inherited descriptors (especially /dev/snd/pcmC0D1p opened by
     * boot chime!) so this long-lived supervisor never locks ALSA or DRM/FB. */
    for (int f = 3; f < 64; f++) sc1(6, f);
    static char *const argv[] = { "sh", 0 };
    static char *const envp[] = {
        "PATH=/bin:/sbin:/system/bin", "HOME=/", "TERM=vt100",
        "PS1=78p01# ", "LD_LIBRARY_PATH=/system/lib", 0
    };
    for (;;) {
        long child = sc1(2, 0);
        if (child == 0) {
            sc1(66, 0); /* setsid */
            int tty = (int)sc3(5, (long)"/dev/ttyGS0", 2 /* O_RDWR */, 0);
            if (tty < 0) sc1(1, 1);
            sc3(54, tty, 0x540E /* TIOCSCTTY */, 0);
            sc3(63, tty, 0, 0); sc3(63, tty, 1, 0); sc3(63, tty, 2, 0); /* dup2 */
            if (tty > 2) sc1(6, tty);
            sc3(11, (long)"/bin/busybox", (long)argv, (long)envp);
            sc1(1, 127);
        }
        if (child > 0) { int st; sc4(114, child, (long)&st, 0, 0); }
        sleep_ms(1000);
    }
}

/* Hosts stop polling a removable LUN that was empty when they enumerated it
 * ("Media removed, stopped polling" in Linux), so inserting the memory later
 * goes unnoticed and no drive shows up. Re-enumerate after changing media:
 * the PC sees a new device that already holds the disks. The serial shell
 * just respawns. */
static void usb_gadget_reconnect(void) {
    char udc[64];
    if (!usb_gadget_bound) return;
    find_first_udc(udc, sizeof(udc));
    if (!udc[0]) return;
    write_file_str(UG "/UDC", "\n");
    sleep_ms(400);
    int fd = (int)sc3(5, (long)UG "/UDC", 1, 0);
    if (fd < 0) return;
    int len = 0; while (udc[len]) len++;
    sc3(4, fd, (long)udc, len);
    sc1(6, fd);
}

/* PSP-style USB mode: unmount on the phone, then expose the raw partitions. */
static void usb_mass_storage_toggle(void) {
    if (usb_active) {
        ug_lun_eject(0);
        ug_lun_eject(1);
        usb_active = 0;
        usb_gadget_reconnect();
        /* Remount so copied ISO/MP3/photos appear immediately. */
        mount_storage();
        return;
    }
    if (!usb_gadget_start()) return;
    if (emmc_mounted) {
        if (sc3(52, (long)"/mnt/internal", 0, 0) < 0) return;
        emmc_mounted = 0;
    }
    if (sd_mounted) {
        if (sc3(52, (long)"/mnt/sdcard", 0, 0) < 0) {
            mount_storage();
            return;
        }
        sd_mounted = 0;
    }
    int ok = ug_lun_insert(0, "/dev/mmcblk0p8");
    if (opt_usb_dual && ug_path_exists("/dev/mmcblk1p1")) ug_lun_insert(1, "/dev/mmcblk1p1");
    else if (opt_usb_dual && ug_path_exists("/dev/mmcblk1")) ug_lun_insert(1, "/dev/mmcblk1");
    if (ok) {
        usb_active = 1;
        usb_gadget_reconnect();
    } else {
        ug_lun_eject(0);
        ug_lun_eject(1);
        mount_storage();
    }
}


/* PSP-style "Formatta memoria interna": the USRDATA partition (mmcblk0p8,
 * 13.5 GB, Android's ext4 /data) becomes FAT32 like a Memory Stick / the
 * PSP Go internal memory, so Windows can open it over USB. Two presses
 * within 5 s are needed, because it erases everything on it. */
static unsigned format_armed_at;
static const char *format_result;

static const char *internal_format_status(void) {
    if (format_armed_at && now_ms() - format_armed_at < 5000) return "PREMI ANCORA: CANCELLA TUTTO";
    if (format_result) return format_result;
    return internal_fs;
}

static void internal_format_press(void) {
    unsigned now = now_ms();
    if (!format_armed_at || now - format_armed_at >= 5000) {
        format_armed_at = now ? now : 1;
        format_result = 0;
        return;
    }
    format_armed_at = 0;
    if (usb_active) { format_result = "SCOLLEGA PRIMA IL DISCO USB"; return; }
    if (emmc_mounted) {
        if (sc3(52, (long)"/mnt/internal", 0, 0) < 0) { format_result = "MEMORIA IN USO, RIAVVIA E RIPROVA"; return; }
        emmc_mounted = 0;
    }
    format_result = "FORMATTAZIONE...";
    long pid = sc1(2, 0); /* fork */
    if (pid == 0) {
        /* KBYTES = USRDATA size in the scatter: Linux 6.18 extends p8 over
         * the reserved BMTPOOL at the end of the eMMC, which must stay untouched. */
        static char *const argv[] = { "mkfs.vfat", "-F", "32", "-n", "PSP", "/dev/mmcblk0p8", "14135296", 0 };
        static char *const envp[] = { "PATH=/bin", 0 };
        sc3(11, (long)"/bin/busybox", (long)argv, (long)envp);
        sc1(1, 127);
    }
    int status = -1;
    if (pid > 0) sc4(114, pid, (long)&status, 0, 0);
    sc1(36, 0); /* sync */
    mount_storage();
    if (pid > 0 && status == 0 && internal_fs[0] == 'F')
        format_result = "FAT32 PRONTA (13.5 GB)";
    else
        format_result = "FORMATTAZIONE FALLITA";
}

/* "Formatta microSD": FAT32 on the first partition, or on the whole card
 * when it has no partition table. Two presses within 5 s, as above. */
static unsigned sd_format_armed_at;
static const char *sd_format_result;

static const char *sd_format_status(void) {
    if (sd_format_armed_at && now_ms() - sd_format_armed_at < 5000) return "PREMI ANCORA: CANCELLA TUTTO";
    if (sd_format_result) return sd_format_result;
    if (sc3(33, (long)"/dev/mmcblk1", 0, 0) != 0) return "NESSUNA MICROSD INSERITA";
    return sd_mounted ? "PREMI 2 VOLTE (CANCELLA TUTTO)" : "NON LEGGIBILE: PREMI 2 VOLTE";
}

static void sd_format_press(void) {
    unsigned now = now_ms();
    if (sc3(33, (long)"/dev/mmcblk1", 0, 0) != 0) { sd_format_armed_at = 0; sd_format_result = "INSERISCI UNA MICROSD"; return; }
    if (!sd_format_armed_at || now - sd_format_armed_at >= 5000) {
        sd_format_armed_at = now ? now : 1;
        sd_format_result = 0;
        return;
    }
    sd_format_armed_at = 0;
    if (usb_active) { sd_format_result = "SCOLLEGA PRIMA IL DISCO USB"; return; }
    if (sd_mounted) {
        if (sc3(52, (long)"/mnt/sdcard", 0, 0) < 0) { sd_format_result = "MICROSD IN USO, RIAVVIA E RIPROVA"; return; }
        sd_mounted = 0;
    }
    const char *dev = sc3(33, (long)"/dev/mmcblk1p1", 0, 0) == 0 ? "/dev/mmcblk1p1" : "/dev/mmcblk1";
    long pid = sc1(2, 0); /* fork */
    if (pid == 0) {
        const char *argv[] = { "mkfs.vfat", "-F", "32", "-n", "PSPSD", dev, 0 };
        static char *const envp[] = { "PATH=/bin", 0 };
        sc3(11, (long)"/bin/busybox", (long)argv, (long)envp);
        sc1(1, 127);
    }
    int status = -1;
    if (pid > 0) {
        while (sc4(114, pid, (long)&status, 1, 0) != pid) { wdt_disarm_and_kick(); sleep_ms(50); }
    }
    sc1(36, 0); /* sync */
    mount_storage();
    sd_format_result = (pid > 0 && status == 0 && sd_mounted) ? "MICROSD PRONTA (FAT32)" : "FORMATTAZIONE FALLITA";
}


/* microSD inserted or removed while running (the kernel polls the slot:
 * broken-cd in the DT). Not while the cards are lent to the PC. */
static void sd_hotplug_poll(void) {
    if (usb_active) return;
    int present = sc3(33, (long)"/dev/mmcblk1", 0, 0) == 0; /* access(F_OK) */
    if (present && !sd_mounted) mount_storage();
    else if (!present && sd_mounted) {
        sc3(52, (long)"/mnt/sdcard", 2 /* MNT_DETACH */, 0);
        sd_mounted = 0;
    }
}


/* Wi-Fi driver load, guarded against boot loops. A marker in /persist is
 * written (and synced) before finit_module and removed after 60 s of normal
 * running: if a boot finds it, the previous load crashed or hung the phone
 * (watchdog reset), so Wi-Fi is skipped and the marker becomes
 * wifi_crashed for debugging. Loaded in a child so PID 1 (display, buttons,
 * watchdog kick) never blocks on the driver. Console loglevel 8 makes the
 * driver messages reach pstore/ramoops too (tty0 is KD_GRAPHICS). */
#define WIFI_MARK "/persist/wifi_loading"
static unsigned wifi_mark_set_at;

static void wifi_autoload(unsigned now) {
    if (!persist_mounted) return;
    int fd = (int)sc3(5, (long)WIFI_MARK, 0, 0);
    if (fd >= 0) {
        sc1(6, fd);
        sc3(38 /* rename */, (long)WIFI_MARK, (long)"/persist/wifi_crashed", 0);
        sc1(36, 0);
        return;
    }
    if (sc3(33, (long)"/persist/wifi_disabled", 0, 0) == 0) return;
    if (sc3(33, (long)"/persist/wifi/off", 0, 0) == 0) return;  /* switched off by the user */
    write_file_str("/proc/sys/kernel/printk", "8\n");
    write_file_str(WIFI_MARK, "1\n");
    sc1(36, 0); /* sync: the marker must survive a hang */
    wifi_mark_set_at = now ? now : 1;
    long pid = sc1(2, 0);
    if (pid == 0) {
        int wfd = (int)sc3(5, (long)"/system/lib/modules/wlan_mt.ko", 0, 0);
        if (wfd >= 0) sc3(379 /* __NR_finit_module */, wfd, (long)"", 0);
        sc1(1, 0);
    }
}

static void wifi_autoload_poll(unsigned now) {
    if (wifi_mark_set_at && now - wifi_mark_set_at > 60000) {
        sc1(10 /* unlink */, (long)WIFI_MARK);
        sc1(36, 0);
        wifi_mark_set_at = 0;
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
#define MAX_FILES 64
static char file_list[MAX_FILES][36];
static char file_paths[MAX_FILES][128];
static int file_count = 0;
static const char *file_hint = "";
static const char *launch_msg = "";


static int system_mounted = 0;
static int persist_mounted = 0;
static int firmware_recovery_checked = 0;

static int firmware_update_recover_before_system(void) {
    if (firmware_recovery_checked) return 1;
    if (!persist_mounted) {
        launch_msg = "PARTIZIONE PERSIST NON MONTATA";
        return 0;
    }
    if (sc3(33, (long)"/persist/firmware-update/txn", 0, 0) != 0) {
        firmware_recovery_checked = 1;
        return 1;
    }
    if (!emmc_mounted) { launch_msg = "MEMORY STICK NECESSARIA PER IL RECUPERO"; return 0; }
    long pid = sc1(2, 0);
    if (pid == 0) {
        static char *const argv[] = { "psp-update", "recover", 0 };
        static char *const envp[] = { "PATH=/bin:/sbin", "HOME=/", 0 };
        sc3(11, (long)"/bin/psp-update", (long)argv, (long)envp);
        sc1(1, 127);
    }
    if (pid < 0) { launch_msg = "ERRORE AVVIO RECUPERO FIRMWARE"; return 0; }
    int status = -1;
    sc4(114, pid, (long)&status, 0, 0);
    if (status != 0) { launch_msg = "RECUPERO FIRMWARE FALLITO: COLLEGA USB"; return 0; }
    launch_msg = "AGGIORNAMENTO INTERROTTO: SISTEMA RIPRISTINATO";
    firmware_recovery_checked = 1;
    return 1;
}

/* /persist alone: the battery gauge reads its saved percentage at the very
 * start, also in power-off charging, before the rest of the storage. */
static void mount_persist(void) {
    sc3(39, (long)"/persist", 0755, 0);
    if (!persist_mounted && sc5(21, (long)"/dev/mmcblk0p6", (long)"/persist", (long)"ext4", 0, 0) == 0)
        persist_mounted = 1;
}

static void mount_storage(void) {
    /* /tmp only once: a new tmpfs over it hides the Wi-Fi control socket,
     * the pidfiles and the running app (this function runs again after
     * apps, USB mode and every microSD check). */
    static int tmp_mounted;
    if (!tmp_mounted) {
        sc3(39, (long)"/tmp", 0777, 0);
        sc5(21, (long)"tmpfs", (long)"/tmp", (long)"tmpfs", 0, 0);
        tmp_mounted = 1;
    }
    sc3(39, (long)"/system", 0755, 0);
    sc3(39, (long)"/cache", 0755, 0);
    sc3(39, (long)"/mnt", 0755, 0);
    sc3(39, (long)"/mnt/internal", 0755, 0);
    sc3(39, (long)"/mnt/sdcard", 0755, 0);

    mount_persist();
    sc5(21, (long)"/dev/mmcblk0p7", (long)"/cache", (long)"ext4", 0, 0);

    if (!emmc_mounted) {
        if (sc5(21, (long)"/dev/mmcblk0p8", (long)"/mnt/internal", (long)"vfat", 0, (long)"utf8,shortname=mixed") == 0)
            internal_fs = "FAT32";
        else if (sc5(21, (long)"/dev/mmcblk0p8", (long)"/mnt/internal", (long)"exfat", 0, 0) == 0)
            internal_fs = "EXFAT";
        else if (sc5(21, (long)"/dev/mmcblk0p8", (long)"/mnt/internal", (long)"ext4", 0, 0) == 0)
            internal_fs = "EXT4 (NON PER WINDOWS)";
        else
            internal_fs = "NON MONTATA";
        if (internal_fs[0] != 'N') {
            emmc_mounted = 1;
            /* World-writable so the PC can copy games over USB when the
             * memory is still Android ext4 (owners differ); FAT ignores it. */
            static const char *const dirs[] = {
                "/mnt/internal/ISO", "/mnt/internal/PS1", "/mnt/internal/PSP", "/mnt/internal/PSP/GAME",
                "/mnt/internal/PSP/SAVEDATA", "/mnt/internal/PICTURE", "/mnt/internal/MAPS",
                "/mnt/internal/MUSIC", "/mnt/internal/VIDEO", "/mnt/internal/WhatsApp" };
            for (unsigned i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
                sc3(39, (long)dirs[i], 0777, 0);
                sc3(15, (long)dirs[i], 0777, 0); /* chmod: mkdir is masked by umask */
            }
        }
    }
    if (firmware_update_recover_before_system() && !system_mounted) {
        if (sc5(21, (long)"/dev/mmcblk0p5", (long)"/system", (long)"ext4", 1 /* MS_RDONLY */, 0) == 0) {
            system_mounted = 1;
            write_file_str("/sys/class/misc/mt6592_ccci/firmware_stage", "1");
            /* Wi-Fi driver: loaded later by wifi_autoload(), after USB debug is up. */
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
            static const char *const sd_dirs[] = { "/mnt/sdcard/ISO", "/mnt/sdcard/PS1", "/mnt/sdcard/PSP", "/mnt/sdcard/MAPS",
                "/mnt/sdcard/PSP/GAME", "/mnt/sdcard/PSP/SAVEDATA" };
            for (unsigned i = 0; i < sizeof(sd_dirs) / sizeof(sd_dirs[0]); i++)
                sc3(39, (long)sd_dirs[i], 0777, 0);
        }
    }
}

/* Native PBPx (magic "PBPX") & PPSSPP launcher: see game_session.h */
static int g_fbfd = -1;
static uint16_t *g_fb = (uint16_t *)0;
static void gs_session(int fbfd, uint16_t *fb, const char *exe, const char *content, int psp);
static long gs_susp_pid;     /* game frozen during an answered call (game_session.h) */
static int  gs_susp_orient;
static int p_strend_ci(const char *s, const char *ext);
static int p_str_eq(const char *a, const char *b);
static void play_psp_gameboot(int fbfd, uint16_t *fb);
static void play_native_gameboot(int fbfd, uint16_t *fb);
static void restore_display_after_game(void);
static void play_native_preview(const char *path);
static void xge_stop(void);

static int copy_game_payload(int fd, const char *path, uint32_t size, int mode) {
    int out = (int)sc3(5, (long)path, 01101 /* O_WRONLY|O_CREAT|O_TRUNC */, mode);
    if (out < 0) return 0;
    uint8_t buf[4096];
    while (size) {
        long count = sc3(3, fd, (long)buf, size < sizeof(buf) ? size : sizeof(buf));
        if (count <= 0) break;
        long written = 0;
        while (written < count) {
            long n = sc3(4, out, (long)(buf + written), count - written);
            if (n <= 0) break;
            written += n;
        }
        if (written != count) break;
        size -= (uint32_t)count;
    }
    sc1(6, out);
    if (size) sc1(10, (long)path);
    return size == 0;
}

/* Music player left playing in the background (O in the player, like the
 * PSP). The player writes the track path to MUSIC_BG_FILE when it goes to
 * the background; SIGUSR1 brings it back. */
#define MUSIC_BG_FILE "/tmp/psp_music_bg"
static long music_bg_pid;
static char music_bg_name[40];
static void music_bg_stop(void);
static void music_wait_player(long pid, int resumed);

static void exec_and_wait(const char *exe, const char *arg1, int psp) {
    music_bg_stop();
    int previous_orientation = is_portrait;
    is_portrait = 0;
    if (arg1) {
        if (psp) play_psp_gameboot(g_fbfd, g_fb);
        else play_native_gameboot(g_fbfd, g_fb);
    } else {
        play_native_gameboot(g_fbfd, g_fb);
    }
    gs_session(g_fbfd, g_fb, exe, arg1, psp);
    if (gs_susp_pid > 0) gs_susp_orient = previous_orientation; /* restored after the call */
    is_portrait = previous_orientation;
    restore_display_after_game();
}

static int ps1_disc_extension(const char *path) {
    return p_strend_ci(path, ".cue") || p_strend_ci(path, ".chd") ||
           p_strend_ci(path, ".bin") || p_strend_ci(path, ".img") ||
           p_strend_ci(path, ".m3u");
}

static int ps1_directory(const char *path) {
    for (; *path; path++)
        if (path[0] == '/' && (path[1] == 'P' || path[1] == 'p') &&
            (path[2] == 'S' || path[2] == 's') && path[3] == '1' && path[4] == '/')
            return 1;
    return 0;
}

static int ps1_pbp(int fd, const uint8_t *hdr, long size) {
    if (size < 40 || hdr[0] != 0 || hdr[1] != 'P' || hdr[2] != 'B' || hdr[3] != 'P') return 0;
    uint32_t offset = (uint32_t)hdr[36] | ((uint32_t)hdr[37] << 8) |
                      ((uint32_t)hdr[38] << 16) | ((uint32_t)hdr[39] << 24);
    char signature[11] = {0};
    if (offset < 40 || sc3(19, fd, offset, 0) < 0 ||
        sc3(3, fd, (long)signature, 10) != 10) return 0;
    return p_str_eq(signature, "PSISOIMG00") || p_str_eq(signature, "PSTITLEIMG");
}

static int ps1_iso(int fd);

static void write_theme_file(void);   /* after the theme table */
static void p_load_contacts(void);    /* psp_phone_ui.h */
static void wa_bg_stop(void);         /* wa_notify.h */
static void wa_after_app(const char *path);

#include "game_library.h"

static void launch_game_file(const char *path) {
    xge_stop(); /* the game takes over sound and display */
    music_bg_stop();
    gl_touch_recent(path);
    int fd = (int)sc3(5, (long)path, 0, 0);
    if (fd < 0) { launch_msg = "IMPOSSIBILE APRIRE FILE"; return; }
    uint8_t hdr[72];
    long n = sc3(3, fd, (long)hdr, 72);
    if (n == 72 && hdr[0] == 'P' && hdr[1] == 'B' && hdr[2] == 'P' && hdr[3] == 'X') {
        uint32_t off = *(uint32_t *)(hdr + 64);
        uint32_t sz = *(uint32_t *)(hdr + 68);
        int ready = off >= sizeof(hdr) && sz > 0 &&
                    sc3(19, fd, (long)off, 0) >= 0 &&
                    copy_game_payload(fd, "/tmp/run.elf", sz, 0755);
        sc1(6, fd);
        if (!ready) {
            launch_msg = "PACCHETTO PBPX NON VALIDO";
            return;
        }
        launch_msg = "";
        play_native_preview(path);
        write_theme_file();
        wa_bg_stop();        /* the background check must not run next to the app */
        exec_and_wait("/tmp/run.elf", (const char *)0, 0);
        init_gpio_baseline();
        p_load_contacts();   /* an app (WhatsApp) may have added contacts */
        wa_after_app(path);
        return;
    }
    int ps1 = ps1_pbp(fd, hdr, n) || ps1_disc_extension(path) ||
              (p_strend_ci(path, ".iso") && (ps1_directory(path) || ps1_iso(fd))) ||
              (p_strend_ci(path, ".pbp") && ps1_directory(path));
    sc1(6, fd);
    if (ps1) {
        const char *emulator = "/system/bin/psp_ps1";
        if (sc3(33, (long)emulator, 1 /* X_OK */, 0) < 0) {
            launch_msg = "EMULATORE PLAYSTATION NON TROVATO";
            return;
        }
        launch_msg = "";
        exec_and_wait(emulator, path, 0);
        init_gpio_baseline();
        return;
    }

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
            exec_and_wait(ppsspp_bins[i], path, 1);
            init_gpio_baseline();
            return;
        }
    }
    launch_msg = "EMULATORE PSP NON TROVATO";
}

static int disc_has_cue(const char *path) {
    char cue[128];
    int length = 0;
    while (path[length] && length < (int)sizeof(cue) - 1) {
        cue[length] = path[length];
        length++;
    }
    if (path[length] || length < 4) return 0;
    cue[length - 3] = 'c'; cue[length - 2] = 'u'; cue[length - 1] = 'e'; cue[length] = 0;
    if (sc3(33, (long)cue, 0, 0) == 0) return 1;
    cue[length - 3] = 'C'; cue[length - 2] = 'U'; cue[length - 1] = 'E';
    return sc3(33, (long)cue, 0, 0) == 0;
}

/* A CUE can name several BIN tracks, often with names different from the CUE.
 * Keep those tracks grouped under one XMB title and preserve them in file ops. */
static int cue_track_names(const char *path, char tracks[][64], int capacity) {
    int fd=(int)sc3(5,(long)path,0,0); if(fd<0) return 0;
    char data[4096]; long n=sc3(3,fd,(long)data,sizeof(data)-1); sc1(6,fd);
    if(n<=0) return 0; data[n]=0;
    int count=0;
    for(long i=0;i<n && count<capacity;) {
        long end=i; while(end<n && data[end]!='\n') end++;
        long pos=i; while(pos<end && (data[pos]==' '||data[pos]=='\t'||data[pos]=='\r')) pos++;
        long start=pos;
        if(end-start>=4 && (data[pos]=='F'||data[pos]=='f') && (data[pos+1]=='I'||data[pos+1]=='i') &&
           (data[pos+2]=='L'||data[pos+2]=='l') && (data[pos+3]=='E'||data[pos+3]=='e')) {
        pos+=4; while(pos<end && (data[pos]==' '||data[pos]=='\t')) pos++;
        int quoted=pos<end && data[pos]=='"'; if(quoted)pos++;
        int k=0; while(pos<end && k<63 && (quoted ? data[pos]!='"' : data[pos]!=' '&&data[pos]!='\t'&&data[pos]!='\r')) tracks[count][k++]=data[pos++];
        tracks[count][k]=0;
        if(quoted) while(pos<end && data[pos]!='"') pos++;
        int safe=k>0 && !p_strend_ci(tracks[count],".cue");
        for(int j=0;j<k;j++) if(tracks[count][j]=='/'||tracks[count][j]=='\\') safe=0;
        if(k==2 && tracks[count][0]=='.' && tracks[count][1]=='.') safe=0;
        if(safe)count++;
        }
        i=end+1;
    }
    return count;
}

static int cue_references_track(const char *dir, const char *name) {
    int dfd=(int)sc3(5,(long)dir,ARM_O_DIRECTORY,0); if(dfd<0)return 0;
    uint8_t buf[512]; int found=0;
    while(!found){ long n=sc3(217,dfd,(long)buf,sizeof(buf)); if(n<=0)break;
        for(long pos=0;pos<n;){ struct linux_dirent64_u *de=(struct linux_dirent64_u*)(buf+pos); pos+=de->d_reclen;
            if(!p_strend_ci(de->d_name,".cue"))continue;
            char cp[128], names[16][64]; str_cat_path(cp,sizeof(cp),dir,de->d_name);
            int count=cue_track_names(cp,names,16);
            for(int i=0;i<count;i++){ int a=0,b=0; while(names[i][a]&&name[b]){char x=names[i][a++],y=name[b++];if(x>='a'&&x<='z')x-=32;if(y>='a'&&y<='z')y-=32;if(x!=y)break;} if(!names[i][a]&&!name[b]){found=1;break;} }
            if(found)break;
        }
    }
    sc1(6,dfd); return found;
}

static int is_game_file(const char *path) {
    return ps1_disc_extension(path) || p_strend_ci(path, ".iso") ||
           p_strend_ci(path, ".cso") || p_strend_ci(path, ".pbp") ||
           p_strend_ci(path, ".pbpx");
}

static int is_audio_file(const char *path) {
    static const char *const ext[] = {
        ".mp3", ".wav", ".flac", ".ogg", ".oga", ".opus", ".aac", ".m4a", ".m4b",
        ".wma", ".aif", ".aiff", ".ape", ".wv", ".tta", ".caf", ".au", ".ac3", ".dts",
        ".mp2", ".mpc", ".amr", ".3ga", ".mka", ".spx", ".ra", ".mid", ".midi", ".kar", ".rmi"
    };
    for (unsigned i = 0; i < sizeof(ext) / sizeof(ext[0]); ++i)
        if (p_strend_ci(path, ext[i])) return 1;
    return 0;
}

/* Where a native app is shown, from the PBXF block mkpbpx.py writes after the
 * PBXM media: bit 0 = games (XMB GIOCO and the phone games list), bit 1 =
 * icon in the phone menu. Packages without it are games only. */
#define PBPX_PLACE_GAMES 1u
#define PBPX_PLACE_MENU  2u
static unsigned pbpx_place(const char *path) {
    if (!p_strend_ci(path, ".pbpx")) return PBPX_PLACE_GAMES;
    int fd = (int)sc3(5, (long)path, 0, 0);
    if (fd < 0) return PBPX_PLACE_GAMES;
    unsigned place = PBPX_PLACE_GAMES;
    uint8_t h[72], m[16];
    if (sc3(3, fd, (long)h, 72) == 72 && h[0] == 'P' && h[1] == 'B' && h[2] == 'P' && h[3] == 'X') {
        uint32_t pos = (uint32_t)(h[64] | h[65] << 8 | h[66] << 16 | (uint32_t)h[67] << 24) +
                       (uint32_t)(h[68] | h[69] << 8 | h[70] << 16 | (uint32_t)h[71] << 24);
        if (sc3(19, fd, (long)pos, 0) >= 0 && sc3(3, fd, (long)m, 16) >= 8) {
            if (m[0] == 'P' && m[1] == 'B' && m[2] == 'X' && m[3] == 'M') {
                uint32_t sum = 16;
                for (int k = 4; k < 16; k += 4)
                    sum += (uint32_t)(m[k] | m[k + 1] << 8 | m[k + 2] << 16 | (uint32_t)m[k + 3] << 24);
                pos += sum;
                if (sc3(19, fd, (long)pos, 0) < 0 || sc3(3, fd, (long)m, 8) != 8) m[0] = 0;
            }
            if (m[0] == 'P' && m[1] == 'B' && m[2] == 'X' && m[3] == 'F') {
                place = m[4] & 3u;
                if (!place) place = PBPX_PLACE_GAMES;
            }
        }
    }
    sc1(6, fd);
    return place;
}

/* Which placement scan_dir_append_filtered keeps for native apps. */
static unsigned scan_place = PBPX_PLACE_GAMES;

static void scan_dir_append_filtered(const char *path, int games_only) {
    int dfd = (int)sc3(5, (long)path, ARM_O_DIRECTORY, 0);
    if (dfd < 0) return;
    uint8_t buf[1024];
    while (file_count < MAX_FILES) {
        long n = sc3(217, dfd, (long)buf, sizeof(buf));
        if (n <= 0) break;
        long pos = 0;
        while (pos < n && file_count < MAX_FILES) {
            struct linux_dirent64_u *de = (struct linux_dirent64_u *)(buf + pos);
            const char *nm = de->d_name;
            pos += de->d_reclen;
            if (nm[0] == '.' && (nm[1] == 0 || (nm[1] == '.' && nm[2] == 0))) continue;
            char full[128], eboot[128];
            str_cat_path(full, sizeof(full), path, nm);
            const char *selected = full;
            str_cat_path(eboot, sizeof(eboot), full, "EBOOT.PBP");
            if (sc3(33, (long)eboot, 0, 0) == 0) selected = eboot;
            else if (games_only == 2) {
                if (de->d_type == 4 || !is_audio_file(nm)) continue;
            } else if (games_only) {
                str_cat_path(eboot, sizeof(eboot), full, "EBOOT.PBPX");
                if (sc3(33, (long)eboot, 0, 0) == 0) selected = eboot;
                else if (de->d_type == 4 /* DT_DIR */ || !is_game_file(nm) ||
                         (p_strend_ci(nm, ".bin") && disc_has_cue(full))) continue;
                if (games_only && de->d_type != 4 && p_strend_ci(nm,".bin")) {
                    char parent[128]; int z=0; while(path[z]&&z<127){parent[z]=path[z];z++;} parent[z]=0;
                    if(cue_references_track(parent,nm)) continue;
                }
            }
            if (games_only == 1 && !(pbpx_place(selected) & scan_place)) continue;
            int name_len = 0;
            while (nm[name_len] && name_len < 127) name_len++;
            /* Present a multi-file PS1 disc as one game title. */
            if (ps1_disc_extension(nm)) {
                for (int j = name_len - 1; j > 0; --j) {
                    if (nm[j] == '.') { name_len = j; break; }
                }
            }
            int k = 0;
            while (k < name_len && k < 34) {
                file_list[file_count][k] = nm[k]; k++;
            }
            file_list[file_count][k] = 0;
            k = 0;
            while (selected[k] && k < 127) { file_paths[file_count][k] = selected[k]; k++; }
            file_paths[file_count][k] = 0;
            file_count++;
        }
    }
    sc1(6, dfd);
}

static void scan_dir_append(const char *path) {
    scan_dir_append_filtered(path, 0);
}

static void scan_ps1_resume_entries(void) {
    const char *dir = "/persist/apps/ps1";
    int dfd = (int)sc3(5, (long)dir, ARM_O_DIRECTORY, 0);
    if (dfd < 0) return;
    uint8_t buf[512];
    while (file_count < MAX_FILES) {
        long n = sc3(217, dfd, (long)buf, sizeof(buf));
        if (n <= 0) break;
        long pos = 0;
        while (pos < n && file_count < MAX_FILES) {
            struct linux_dirent64_u *de = (struct linux_dirent64_u *)(buf + pos);
            pos += de->d_reclen;
            if (!p_strend_ci(de->d_name, ".game")) continue;
            char meta[128];
            str_cat_path(meta, sizeof(meta), dir, de->d_name);
            int fd = (int)sc3(5, (long)meta, 0, 0);
            if (fd < 0) continue;
            char source[128];
            long got = sc3(3, fd, (long)source, sizeof(source) - 1);
            sc1(6, fd);
            if (got <= 0 || got >= (long)sizeof(source)) continue;
            source[got] = 0;
            int k = 0;
            const char *base = source;
            for (int j = 0; source[j]; j++) if (source[j] == '/') base = source + j + 1;
            while (base[k] && k < 34) { file_list[file_count][k] = base[k]; k++; }
            if (k > 4 && file_list[file_count][k-4] == '.') k -= 4;
            file_list[file_count][k] = 0;
            k = 0;
            while (source[k] && k < 127) { file_paths[file_count][k] = source[k]; k++; }
            file_paths[file_count][k] = 0;
            file_count++;
        }
    }
    sc1(6, dfd);
}

static void load_psp_files_for_selection(int cat, int item) {
    mount_storage();
    file_count = 0;
    launch_msg = "";
    if (cat == 4 && item == 0) {
        file_hint = "CARTELLE: /PSP/GAME, /ISO, /PS1";
        scan_dir_append_filtered("/PSP/GAME", 1);
        scan_dir_append_filtered("/mnt/internal/media/0/ISO", 1);
        scan_dir_append_filtered("/mnt/internal/media/0/PSP/GAME", 1);
        scan_dir_append_filtered("/mnt/internal/ISO", 1);
        scan_dir_append_filtered("/mnt/internal/PSP/GAME", 1);
        scan_dir_append_filtered("/system/share/games", 1);
        scan_dir_append_filtered("/mnt/internal/PS1", 1);
        scan_dir_append_filtered("/mnt/internal/media/0/PS1", 1);
        gl_sort_files();
    } else if (cat == 4 && item == 1) {
        file_hint = "MICROSD: /PSP/GAME, /ISO, /PS1";
        scan_dir_append_filtered("/mnt/sdcard/ISO", 1);
        scan_dir_append_filtered("/mnt/sdcard/PSP/GAME", 1);
        scan_dir_append_filtered("/mnt/sdcard/PS1", 1);
        gl_sort_files();
    } else if (cat == 4 && item == 2) { /* GIOCO -> SAVEDATA */
        file_hint = "SALVATAGGI PSP / RIPRESA GIOCHI PS1";
        scan_dir_append("/mnt/internal/PSP/SAVEDATA");
        scan_dir_append("/mnt/internal/media/0/PSP/SAVEDATA");
        scan_dir_append("/mnt/sdcard/PSP/SAVEDATA");
        scan_ps1_resume_entries();
    } else if (cat == 1) { /* FOTO */
        file_hint = item == 0 ? "INTERNA: /PICTURE O /DCIM" : "MICROSD: /PICTURE O /DCIM";
        if (item == 0) { scan_dir_append("/mnt/internal/PICTURE"); scan_dir_append("/mnt/internal/DCIM"); scan_dir_append("/mnt/internal/media/0/PICTURE"); scan_dir_append("/mnt/internal/media/0/DCIM"); }
        else { scan_dir_append("/mnt/sdcard/PICTURE"); scan_dir_append("/mnt/sdcard/DCIM"); }
    } else if (cat == 2) { /* MUSICA */
        file_hint = item == 0 ? "INTERNA: /MUSIC" : "MICROSD: /MUSIC";
        if (item == 0) {
            scan_dir_append_filtered("/mnt/internal/MUSIC", 2);
            scan_dir_append_filtered("/mnt/internal/media/0/MUSIC", 2);
            scan_dir_append_filtered("/mnt/internal/media/0/Music", 2);
        } else {
            scan_dir_append_filtered("/mnt/sdcard/MUSIC", 2);
            scan_dir_append_filtered("/mnt/sdcard/Music", 2);
        }
    } else if (cat == 3) { /* VIDEO */
        file_hint = item == 0 ? "INTERNA: /VIDEO" : "MICROSD: /VIDEO";
        if (item == 0) { scan_dir_append("/mnt/internal/VIDEO"); scan_dir_append("/mnt/internal/media/0/VIDEO"); scan_dir_append("/mnt/internal/media/0/Movies"); }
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

static int fan5405_setup_result = 1; /* 1 = not written yet */
static void fan5405_poll_charger(void) {
    charger_register = -1;
    charger_sample = -1;
    if (!i2c1_mmio) return;
    uint8_t st = 0;
    if (mtk_i2c_read_regs(i2c1_mmio, 0x6A, 0x00, &st, 1) == 0) {
        int s = (st >> 4) & 3;
        charger_register = st;
        charger_sample = s;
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
    /* lowercase and the remaining ASCII symbols (classic 5x7 font) */
    ['"' - 32] = {0x0a,0x0a,0x0a,0x00,0x00,0x00,0x00},
    ['#' - 32] = {0x0a,0x0a,0x1f,0x0a,0x1f,0x0a,0x0a},
    ['$' - 32] = {0x04,0x0f,0x14,0x0e,0x05,0x1e,0x04},
    ['&' - 32] = {0x08,0x14,0x14,0x08,0x15,0x12,0x0d},
    ['\'' - 32] = {0x04,0x04,0x04,0x00,0x00,0x00,0x00},
    ['*' - 32] = {0x04,0x15,0x0e,0x1f,0x0e,0x15,0x04},
    [',' - 32] = {0x00,0x00,0x00,0x00,0x0c,0x04,0x08},
    [';' - 32] = {0x00,0x0c,0x0c,0x00,0x0c,0x04,0x08},
    ['=' - 32] = {0x00,0x00,0x1f,0x00,0x1f,0x00,0x00},
    ['@' - 32] = {0x0e,0x11,0x01,0x0d,0x15,0x15,0x0e},
    ['[' - 32] = {0x0e,0x08,0x08,0x08,0x08,0x08,0x0e},
    ['\\' - 32] = {0x00,0x10,0x08,0x04,0x02,0x01,0x00},
    [']' - 32] = {0x0e,0x02,0x02,0x02,0x02,0x02,0x0e},
    ['^' - 32] = {0x04,0x0a,0x11,0x00,0x00,0x00,0x00},
    ['_' - 32] = {0x00,0x00,0x00,0x00,0x00,0x00,0x1f},
    ['`' - 32] = {0x08,0x04,0x02,0x00,0x00,0x00,0x00},
    ['a' - 32] = {0x00,0x00,0x0e,0x01,0x0f,0x11,0x0f},
    ['b' - 32] = {0x10,0x10,0x16,0x19,0x11,0x11,0x1e},
    ['c' - 32] = {0x00,0x00,0x0e,0x10,0x10,0x11,0x0e},
    ['d' - 32] = {0x01,0x01,0x0d,0x13,0x11,0x11,0x0f},
    ['e' - 32] = {0x00,0x00,0x0e,0x11,0x1f,0x10,0x0e},
    ['f' - 32] = {0x06,0x09,0x08,0x1c,0x08,0x08,0x08},
    ['g' - 32] = {0x00,0x0f,0x11,0x11,0x0f,0x01,0x0e},
    ['h' - 32] = {0x10,0x10,0x16,0x19,0x11,0x11,0x11},
    ['i' - 32] = {0x04,0x00,0x0c,0x04,0x04,0x04,0x0e},
    ['j' - 32] = {0x02,0x00,0x06,0x02,0x02,0x12,0x0c},
    ['k' - 32] = {0x10,0x10,0x12,0x14,0x18,0x14,0x12},
    ['l' - 32] = {0x0c,0x04,0x04,0x04,0x04,0x04,0x0e},
    ['m' - 32] = {0x00,0x00,0x1a,0x15,0x15,0x11,0x11},
    ['n' - 32] = {0x00,0x00,0x16,0x19,0x11,0x11,0x11},
    ['o' - 32] = {0x00,0x00,0x0e,0x11,0x11,0x11,0x0e},
    ['p' - 32] = {0x00,0x00,0x1e,0x11,0x1e,0x10,0x10},
    ['q' - 32] = {0x00,0x00,0x0d,0x13,0x0f,0x01,0x01},
    ['r' - 32] = {0x00,0x00,0x16,0x19,0x10,0x10,0x10},
    ['s' - 32] = {0x00,0x00,0x0e,0x10,0x0e,0x01,0x1e},
    ['t' - 32] = {0x08,0x08,0x1c,0x08,0x08,0x09,0x06},
    ['u' - 32] = {0x00,0x00,0x11,0x11,0x11,0x13,0x0d},
    ['v' - 32] = {0x00,0x00,0x11,0x11,0x11,0x0a,0x04},
    ['w' - 32] = {0x00,0x00,0x11,0x11,0x15,0x15,0x0a},
    ['x' - 32] = {0x00,0x00,0x11,0x0a,0x04,0x0a,0x11},
    ['y' - 32] = {0x00,0x00,0x11,0x11,0x0f,0x01,0x0e},
    ['z' - 32] = {0x00,0x00,0x1f,0x02,0x04,0x08,0x1f},
    ['{' - 32] = {0x02,0x04,0x04,0x08,0x04,0x04,0x02},
    ['|' - 32] = {0x04,0x04,0x04,0x04,0x04,0x04,0x04},
    ['}' - 32] = {0x08,0x04,0x04,0x02,0x04,0x04,0x08},
    ['~' - 32] = {0x00,0x00,0x08,0x15,0x02,0x00,0x00},
};

static void draw_text(uint16_t *dst, int x, int y, const char *s, int scale, int r, int g, int b, int a) {
    while (*s) {
        char c = *s++;
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c >= 32 && c <= '~') {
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
static int centered_text_x(int width, const char *text, int scale) {
    int length = 0;
    while (text[length]) length++;
    int ink_width = length ? (length * 6 - 1) * scale : 0;
    return (width - ink_width) / 2;
}

/* Case-sensitive text (SSIDs, passwords): full printable ASCII. */
static void draw_text_cs(uint16_t *dst, int x, int y, const char *s, int scale, int r, int g, int b, int a) {
    while (*s) {
        unsigned char c = (unsigned char)*s++;
        if (c >= 32 && c <= '~') {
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
    int charging = chg_state == 1 && !chg_full_latch;
    draw_border(dst, x, y, 50, 22, 2, 235, 248, 255, 240);
    fill_rect(dst, x + 50, y + 6, 5, 10, 235, 248, 255, 240);
    int br = charging ? 255 : 130;
    int bg = charging ? 220 : 235;
    int bb = charging ? 80  : 170;
    int bars = charging ? (((tick >> 4) % 3) + 1) : (hw_bat_pct * 3 + 99) / 100;
    if (bars >= 1) fill_rect(dst, x + 4,  y + 4, 11, 14, br, bg, bb, 240);
    if (bars >= 2) fill_rect(dst, x + 18, y + 4, 11, 14, br, bg, bb, 240);
    if (bars >= 3) fill_rect(dst, x + 32, y + 4, 11, 14, br, bg, bb, 240);
    if (p_bat_pct) draw_text(dst, x - 54, y + 4, battery_percent_text(), 2, 240, 250, 255, 245);
    else if (charging) draw_text(dst, x - 54, y + 4, "CHG", 2, 255, 230, 100, 240);
}

/* Unified 13 Themes (6 Classic PSP Colors + 7 Iconic Themes) shared identically by PSP Phone & PSP XMB */
#define NUM_THEMES 14
#define THEME_MONTHLY 13   /* PSP "standard" theme: the colour follows the month */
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

static unified_theme_t themes[NUM_THEMES] = {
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
    /* filled in by theme_monthly_update() */
    {"COLORE DEL MESE",   0x05,0x20,0x54, 0x08,0x68,0xAB, 0x0A,0x2E,0x66, 0xFF,0xFF,0xFF, 0x16,0x8A,0xCC, 0xFF,0xFF,0xFF, 0x08,0x24,0x4C, 0xDC,0xF2,0xFF, 0x38,0xC0,0xFF},
};

/* The PSP's original theme changes colour every month. Base colour of each
 * month, January first; the theme's shades are derived from it. */
static const uint8_t month_base[12][3] = {
    {0x9A,0xA4,0xB0}, /* gennaio: argento */
    {0xD8,0xB0,0x30}, /* febbraio: oro */
    {0x7C,0xC0,0x3C}, /* marzo: verde chiaro */
    {0xE8,0x7C,0xB0}, /* aprile: rosa */
    {0x2C,0xA0,0x48}, /* maggio: verde */
    {0x9C,0x6C,0xD8}, /* giugno: lilla */
    {0x24,0xB0,0xB0}, /* luglio: turchese */
    {0x3C,0x8C,0xE8}, /* agosto: azzurro */
    {0x5A,0x48,0xC8}, /* settembre: viola blu */
    {0xE0,0x8C,0x28}, /* ottobre: arancio */
    {0x9C,0x68,0x3C}, /* novembre: marrone */
    {0xC8,0x28,0x34}, /* dicembre: rosso */
};
static int theme_month_applied = -1;

static uint8_t theme_mix(int c, int pct, int toward) { return (uint8_t)(c + (toward - c) * pct / 100); }

/* Recomputes the monthly theme; returns 1 when the colours changed. */
static int theme_monthly_update(int month /* 1..12 */) {
    if (month < 1 || month > 12) month = 1;
    if (month == theme_month_applied) return 0;
    theme_month_applied = month;
    const uint8_t *b = month_base[month - 1];
    unified_theme_t *t = &themes[THEME_MONTHLY];
    uint8_t *f[9][3] = {
        {&t->bg_r,&t->bg_g,&t->bg_b}, {&t->desk_r,&t->desk_g,&t->desk_b}, {&t->title_r,&t->title_g,&t->title_b},
        {&t->t_fg_r,&t->t_fg_g,&t->t_fg_b}, {&t->hi_r,&t->hi_g,&t->hi_b}, {&t->hi_fg_r,&t->hi_fg_g,&t->hi_fg_b},
        {&t->soft_r,&t->soft_g,&t->soft_b}, {&t->txt_r,&t->txt_g,&t->txt_b}, {&t->acc_r,&t->acc_g,&t->acc_b}};
    /* dark top, the colour lower down, white text: like the PSP waves */
    static const int to_black[9] = { 72, 30, 62, 0, 10, 0, 74, 0, 0 };
    static const int to_white[9] = { 0, 0, 0, 100, 0, 100, 0, 85, 35 };
    for (int i = 0; i < 9; i++)
        for (int c = 0; c < 3; c++)
            *f[i][c] = to_white[i] ? theme_mix(b[c], to_white[i], 255) : theme_mix(b[c], to_black[i], 0);
    return 1;
}

static void build_land_bg(void) {
    if (cur_theme == THEME_MONTHLY) theme_monthly_update(clk_mon);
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
/* Colours of the current theme for native apps (apps/whatsapp reads them):
 * bg, desk, title, t_fg, hi, hi_fg, soft, txt, acc, 3 bytes each, then
 * 'P' (phone, portrait) or 'L' (XMB, landscape). */
static void write_theme_file(void) {
    const unified_theme_t *t = &themes[cur_theme];
    uint8_t b[28] = {
        t->bg_r, t->bg_g, t->bg_b, t->desk_r, t->desk_g, t->desk_b, t->title_r, t->title_g, t->title_b,
        t->t_fg_r, t->t_fg_g, t->t_fg_b, t->hi_r, t->hi_g, t->hi_b, t->hi_fg_r, t->hi_fg_g, t->hi_fg_b,
        t->soft_r, t->soft_g, t->soft_b, t->txt_r, t->txt_g, t->txt_b, t->acc_r, t->acc_g, t->acc_b,
        (uint8_t)(is_portrait ? 'P' : 'L'),   /* the app opens in the same orientation */
    };
    int fd = (int)sc3(5, (long)"/tmp/psp-theme", 01101, 0644);
    if (fd < 0) return;
    sc3(4, fd, (long)b, sizeof b);
    sc1(6, fd);
}
#include "wa_notify.h"

typedef struct {
    const char *name;
    int count;
    const char *items[13];
    const char *sub[13];
} Category;

static const Category cats[NUM_CATS] = {
    {
        "IMPOSTAZIONI", 13,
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
            "RIAVVIA DISPOSITIVO",
            "CONTROLLI AVANZATI"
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
            "WI-FI: RETI, PASSWORD, IP",
            "BLUETOOTH (MT6592 CONNSYS)",
            "78P01 MT6592 LINUX 6.18.37",
            "RIAVVIO HARDWARE PULITO",
            "GPS, GPRS, USB, CLOCK E FPS"
        }
    },
    {"FOTO",   3, {"MEMORIA INTERNA", "SCHEDA MICROSD", "FOTOCAMERA"}, {"GALLERIA INTERNA", "FOTO SU MICROSD", "SCATTA UNA FOTO"}},
    {"MUSICA", 2, {"BRANI INTERNI", "SCHEDA MICROSD"},   {"LETTORE MUSICA", "BRANI SU MICROSD"}},
    {"VIDEO",  2, {"FILMATI INTERNI", "SCHEDA MICROSD"}, {"VIDEO INTERNI", "VIDEO SU MICROSD"}},
    {"GIOCO",  3, {"MEMORY STICK (INTERNA)", "SCHEDA MICROSD", "UTILITA DATI SALVATI"},
                  {"GIOCHI PSP, PS1 E HOMEBREW", "GIOCHI SU MICROSD", "GESTIONE SALVATAGGI"}},
    {"RETE",   3, {"BROWSER PER INTERNET", "RETE USB GADGET", "MAPS OFFLINE"}, {"NAVIGAZIONE WEB", "RETE VIA CAVO USB", "NAVIT / OPENSTREETMAP"}},
    {"SWITCH PHONE", 6,
     {"TORNA A PSP PHONE", "RUBRICA CONTATTI", "CHIAMATE RECENTI", "STATO SIM & RETE", "NUMERI SPAM", "MESSAGGI SMS"},
     {"PASSA ALLA MODALITA TELEFONO", "CERCA E CHIAMA I CONTATTI IN XMB", "RICEVUTE, PERSE E INVIATE IN XMB", "OPERATORI, DUAL SIM, 2G/3G IN XMB", "NUMERI BLOCCATI: RIMUOVI CON X", "LEGGI E RISPONDI AGLI SMS IN XMB"}},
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

static void draw_firmware_update_overlay(int fd, uint16_t *fb) {
    if (!firmware_update_active) return;
    fill_rect(frame_buf, 0, 0, LW, LH, 5, 15, 32, 255);
    fill_rect(frame_buf, 320, 220, 640, 280, 15, 35, 66, 255);
    draw_border(frame_buf, 320, 220, 640, 280, 5, 62, 157, 231, 255);
    draw_text(frame_buf, 390, 260, "FIRMWARE UPDATE", 3, 235, 247, 255, 255);
    draw_text(frame_buf, 450, 310, "DO NOT POWER OFF", 2, 235, 247, 255, 255);
    fill_rect(frame_buf, 370, 370, 540, 34, 2, 8, 18, 255);
    fill_rect(frame_buf, 370, 370, 540 * firmware_update_progress / 100, 34, 36, 143, 232, 255);
    fill_rect(frame_buf, 370, 370, 540, 3, 235, 247, 255, 255);
    fill_rect(frame_buf, 370, 401, 540, 3, 62, 157, 231, 255);
    char pct[5];
    int v = firmware_update_progress;
    pct[0] = (char)('0' + v / 100);
    pct[1] = (char)('0' + (v / 10) % 10);
    pct[2] = (char)('0' + v % 10);
    pct[3] = 0;
    draw_text(frame_buf, 570, 415, pct, 9, 235, 247, 255, 255);
    fill_rect(frame_buf, 750, 463, 8, 8, 235, 247, 255, 255);
    fill_rect(frame_buf, 750, 478, 8, 8, 235, 247, 255, 255);
    blit_fb(fd, fb);
}

#include "mt6592_audio.h"
#include "mt6592_hw.h"
#include "mt6592_clk.h"
#include "charge_ctl.h"

#include "mt6592_net.h"
#include "mt6592_wifi.h"
#include "ntp_sync.h"
#include "remote_srv.h"
#include "modem_ctl.h"
#include "mt6592_bt.h"
#include "usb_diagnostics.h"
#include "game_session.h"
#include "vsh_menu.h"
#include "psp_game_meta.h"
#include "psp_gameboot.h"
#include "xmb_game_extras.h"
#include "ringer.h"

static void delete_game_pair(const char *path) {
    if (p_strend_ci(path, ".cue")) {
        char names[16][64], dir[128]; int count=cue_track_names(path,names,16), n=0;
        while(path[n]&&n<127){dir[n]=path[n];n++;} dir[n]=0;
        while(n>0&&dir[n-1]!='/')n--; dir[n]=0;
        for(int i=0;i<count;i++){char track[128];str_cat_path(track,sizeof(track),dir,names[i]);sc1(10,(long)track);}
        sc1(10,(long)path);
    } else if (p_strend_ci(path, ".bin")) {
        char cue[128]; int i=0; while(path[i]&&i<127){cue[i]=path[i];i++;}
        if(i>4){cue[i-4]='.';cue[i-3]='c';cue[i-2]='u';cue[i-1]='e';cue[i]=0;
            if(sc3(33,(long)cue,0,0)==0){delete_game_pair(cue);return;}
            cue[i-3]='C';cue[i-2]='U';cue[i-1]='E'; if(sc3(33,(long)cue,0,0)==0){delete_game_pair(cue);return;}}
        sc1(10,(long)path);
    } else sc1(10,(long)path);
}

static int copy_with_progress(const char *src, const char *dst) {
    int in = (int)sc3(5, (long)src, 0, 0);
    if (in < 0) return 0;
    long size = sc3(19, in, 0, 2);
    if (size <= 0 || sc3(19, in, 0, 0) < 0) { sc1(6,in); return 0; }
    int out = (int)sc3(5, (long)dst, 01101, 0666);
    if (out < 0) { sc1(6,in); return 0; }
    uint8_t buf[8192]; long done = 0; int ok = 1;
    while (done < size) {
        long n = sc3(3, in, (long)buf, size-done < (long)sizeof(buf) ? size-done : sizeof(buf));
        if (n <= 0) { ok=0; break; }
        long off=0;
        while (off<n) { long w=sc3(4,out,(long)(buf+off),n-off); if(w<=0){ok=0;break;} off+=w; }
        if (!ok) break;
        done += n;
        fill_rect(frame_buf,0,0,LW,LH,4,10,22,255);
        draw_text(frame_buf,80,180,"COPIA IN CORSO",3,255,255,255,255);
        draw_border(frame_buf,80,240,LW-160,28,2,130,220,255,255);
        fill_rect(frame_buf,84,244,(int)((LW-168)*done/size),20,50,175,245,255);
        char pct[8]; int p=(int)(done*100/size); pct[0]=(char)('0'+p/100); pct[1]=(char)('0'+(p/10)%10); pct[2]=(char)('0'+p%10); pct[3]='%'; pct[4]=0;
        draw_text(frame_buf,LW/2-24,290,pct,3,255,255,255,255); blit_fb(g_fbfd,g_fb);
        wdt_disarm_and_kick();
    }
    sc1(6,in); sc1(6,out);
    if (!ok) sc1(10,(long)dst);
    return ok;
}

/* ---- GIOCO > UTILITA DATI SALVATI: TRIANGLE menu of a PSP save ---------- */
static int sv_is_psp_save(const char *path) {
    for (int i = 0; path[i]; i++) {
        const char *k = "/PSP/SAVEDATA/";
        int j = 0;
        while (k[j] && path[i + j] == k[j]) j++;
        if (!k[j]) return 1;
    }
    return 0;
}

static long sv_read_file(const char *dir, const char *name, uint8_t *buf, unsigned cap) {
    char path[192];
    str_cat_path(path, sizeof(path), dir, name);
    int fd = (int)sc3(5, (long)path, 0, 0);
    if (fd < 0) return 0;
    long n = 0;
    for (long r; (unsigned)n < cap && (r = sc3(3, fd, (long)(buf + n), cap - (unsigned)n)) > 0;) n += r;
    sc1(6, fd);
    return n;
}

/* Size in bytes and newest modification time (UTC) of the files of a save. */
static void sv_dir_stats(const char *dir, uint64_t *bytes, uint32_t *mtime) {
    *bytes = 0; *mtime = 0;
    int dfd = (int)sc3(5, (long)dir, ARM_O_DIRECTORY, 0);
    if (dfd < 0) return;
    uint8_t buf[1024];
    for (long n; (n = sc3(217, dfd, (long)buf, sizeof(buf))) > 0;) {
        for (long pos = 0; pos < n;) {
            struct linux_dirent64_u *de = (struct linux_dirent64_u *)(buf + pos);
            pos += de->d_reclen;
            if (de->d_name[0] == '.') continue;
            char path[192];
            str_cat_path(path, sizeof(path), dir, de->d_name);
            uint8_t st[104];
            if (sc2(195 /* stat64 */, (long)path, (long)st) != 0) continue;
            uint64_t size; uint32_t mt;
            for (int i = 0; i < 8; i++) ((uint8_t *)&size)[i] = st[48 + i];
            for (int i = 0; i < 4; i++) ((uint8_t *)&mt)[i] = st[80 + i];
            *bytes += size;
            if (mt > *mtime) *mtime = mt;
        }
    }
    sc1(6, dfd);
}

/* A save folder holds only files: copy them one by one. */
static int sv_copy_dir(const char *src, const char *dst) {
    sc3(39, (long)dst, 0777, 0);
    int dfd = (int)sc3(5, (long)src, ARM_O_DIRECTORY, 0);
    if (dfd < 0) return 0;
    static uint8_t data[16384];
    uint8_t buf[1024];
    int ok = 1;
    for (long n; ok && (n = sc3(217, dfd, (long)buf, sizeof(buf))) > 0;) {
        for (long pos = 0; ok && pos < n;) {
            struct linux_dirent64_u *de = (struct linux_dirent64_u *)(buf + pos);
            pos += de->d_reclen;
            if (de->d_name[0] == '.' || de->d_type == 4) continue;
            char a[192], b[192];
            str_cat_path(a, sizeof(a), src, de->d_name);
            str_cat_path(b, sizeof(b), dst, de->d_name);
            int in = (int)sc3(5, (long)a, 0, 0), out = in >= 0 ? (int)sc3(5, (long)b, 01101, 0666) : -1;
            if (in < 0 || out < 0) ok = 0;
            while (ok) {
                long r = sc3(3, in, (long)data, sizeof(data));
                if (r <= 0) { ok = r == 0; break; }
                for (long off = 0; off < r;) {
                    long w = sc3(4, out, (long)(data + off), r - off);
                    if (w <= 0) { ok = 0; break; }
                    off += w;
                }
            }
            if (in >= 0) sc1(6, in);
            if (out >= 0) sc1(6, out);
            wdt_disarm_and_kick();
        }
    }
    sc1(6, dfd);
    sc1(36, 0);
    return ok;
}

static void sv_delete_dir(const char *dir) {
    int dfd = (int)sc3(5, (long)dir, ARM_O_DIRECTORY, 0);
    if (dfd >= 0) {
        uint8_t buf[1024];
        for (long n; (n = sc3(217, dfd, (long)buf, sizeof(buf))) > 0;)
            for (long pos = 0; pos < n;) {
                struct linux_dirent64_u *de = (struct linux_dirent64_u *)(buf + pos);
                pos += de->d_reclen;
                if (de->d_name[0] == '.') continue;
                char path[192];
                str_cat_path(path, sizeof(path), dir, de->d_name);
                sc1(10, (long)path);
            }
        sc1(6, dfd);
    }
    sc1(40, (long)dir);
    sc1(36, 0);
}

static void sv_wait_close(void) {
    int prev = gs_pressed(167) || gs_pressed(92);
    for (;;) {
        int v = gs_pressed(167) || gs_pressed(92);
        if (v && !prev) break;
        prev = v;
        wdt_disarm_and_kick(); mt6592_audio_pump(); sleep_ms(12);
    }
}

static void save_info_panel(int fd, uint16_t *fb, const char *dir) {
    static uint8_t sfo[8192];
    long n = sv_read_file(dir, "PARAM.SFO", sfo, sizeof(sfo));
    char game[64], title[64], detail[128], id[24];
    if (!pgm_sfo_get(sfo, (unsigned)n, "TITLE", game, sizeof(game))) { int k = 0; while (file_list[sub_sel][k] && k < 35) { game[k] = file_list[sub_sel][k]; k++; } game[k] = 0; }
    if (!pgm_sfo_get(sfo, (unsigned)n, "SAVEDATA_TITLE", title, sizeof(title))) { title[0] = '-'; title[1] = '-'; title[2] = 0; }
    if (!pgm_sfo_get(sfo, (unsigned)n, "SAVEDATA_DETAIL", detail, sizeof(detail))) detail[0] = 0;
    if (!pgm_sfo_get(sfo, (unsigned)n, "SAVEDATA_DIRECTORY", id, sizeof(id))) { int k = 0; while (file_list[sub_sel][k] && k < 23) { id[k] = file_list[sub_sel][k]; k++; } id[k] = 0; }
    /* the save's own ICON0.PNG; the list reloads the game's icon afterwards */
    pgm_load_game_meta((const char *)0);
    long in = sv_read_file(dir, "ICON0.PNG", pgm_raw_buf, PGM_RAW_CAP);
    if (in > 0) pgm_has_icon = pgm_decode_png_rgb565(pgm_raw_buf, (unsigned)in, pgm_icon_px, PGM_ICON_MAX_W, PGM_ICON_MAX_H, &pgm_icon_w, &pgm_icon_h);
    uint64_t bytes; uint32_t mtime;
    sv_dir_stats(dir, &bytes, &mtime);
    char size_s[24], date_s[24], *o = size_s, *e = size_s + sizeof(size_s) - 1;
    if (bytes >= 1048576u) { o = chg_put_int(o, e, (int)(bytes >> 20)); o = chg_put(o, e, " MB"); }
    else { o = chg_put_int(o, e, (int)((bytes + 1023) >> 10)); o = chg_put(o, e, " KB"); }
    *o = 0;
    o = date_s; e = date_s + sizeof(date_s) - 1;
    if (mtime > 1000000000u) {
        int Y, M, D, h, m, sec;
        ntp_epoch_to_ymdhms(mtime, &Y, &M, &D, &h, &m, &sec);
        ntp_epoch_to_ymdhms(mtime + (M > 3 && M < 11 ? 7200u : 3600u), &Y, &M, &D, &h, &m, &sec); /* ora italiana */
        o = chg_put_int(o, e, D); o = chg_put(o, e, "/"); o = chg_put_int(o, e, M); o = chg_put(o, e, "/");
        o = chg_put_int(o, e, Y); o = chg_put(o, e, "  "); if (h < 10) o = chg_put(o, e, "0");
        o = chg_put_int(o, e, h); o = chg_put(o, e, ":"); if (m < 10) o = chg_put(o, e, "0"); o = chg_put_int(o, e, m);
    } else o = chg_put(o, e, "--");
    *o = 0;
    int sd = dir[0] == '/' && dir[1] == 'm' && dir[5] == 's' && dir[6] == 'd';
    const char *labels[] = { "GIOCO", "SALVATAGGIO", "CARTELLA", "DIMENSIONE", "DATA", "MEMORIA" };
    const char *vals[] = { game, title, id, size_s, date_s, sd ? "SCHEDA MICROSD" : "MEMORIA INTERNA" };
    fill_rect(frame_buf, 0, 0, LW, LH, 0, 0, 0, 160);
    int x = LW / 2 - 330, y = LH / 2 - 230;
    fill_rect(frame_buf, x, y, 660, 460, 14, 30, 58, 250);
    draw_border(frame_buf, x, y, 660, 460, 3, 120, 210, 255, 255);
    draw_text(frame_buf, x + 24, y + 18, "INFORMAZIONI SALVATAGGIO", 3, 255, 255, 255, 255);
    if (pgm_has_icon) { fill_rect(frame_buf, x + 470, y + 60, 150, 86, 255, 255, 255, 200); pgm_draw_icon(frame_buf, x + 473, y + 63, 144, 80); }
    for (int i = 0; i < 6; i++) {
        int yy = y + 160 + i * 36;
        draw_text(frame_buf, x + 28, yy, labels[i], 2, 150, 200, 240, 255);
        draw_text(frame_buf, x + 230, yy, vals[i], 2, 255, 255, 255, 255);
    }
    if (detail[0]) {   /* SAVEDATA_DETAIL: two lines of up to 40 characters */
        char line[41];
        for (int l = 0; l < 2 && detail[l * 40]; l++) {
            int k = 0; while (k < 40 && detail[l * 40 + k]) { line[k] = detail[l * 40 + k]; k++; } line[k] = 0;
            draw_text(frame_buf, x + 28, y + 384 + l * 22, line, 2, 200, 220, 240, 230);
        }
    } else draw_text(frame_buf, x + 28, y + 400, "O / X: CHIUDI", 2, 185, 232, 255, 230);
    blit_fb(fd, fb);
    sv_wait_close();
    pgm_load_game_meta((const char *)0);
}

static void save_context_menu(int fd, uint16_t *fb) {
    const char *dir = file_paths[sub_sel];
    int sd = dir[0] == '/' && dir[1] == 'm' && dir[5] == 's' && dir[6] == 'd';
    const char *labels[] = { "INFORMAZIONI", sd ? "COPIA IN MEMORIA INTERNA" : "COPIA SU MICROSD", "ELIMINA", "ANNULLA" };
    enum { S_INFO, S_COPY, S_DELETE, S_CANCEL, S_COUNT };
    int selected = 0, old[6] = {0};
    const int pins[] = {114, 82, 83, 81, 167, 92};
    for (int i = 0; i < 6; i++) old[i] = gs_pressed(pins[i]);
    for (;;) {
        fill_rect(frame_buf, 0, 0, LW, LH, 0, 0, 0, 145);
        int x = LW / 2 - 260, y = LH / 2 - 130;
        fill_rect(frame_buf, x, y, 520, 260, 14, 30, 58, 250); draw_border(frame_buf, x, y, 520, 260, 3, 120, 210, 255, 255);
        draw_text(frame_buf, x + 24, y + 18, "OPZIONI SALVATAGGIO", 3, 255, 255, 255, 255);
        for (int i = 0; i < S_COUNT; i++) {
            int yy = y + 70 + i * 42;
            if (i == selected) fill_rect(frame_buf, x + 12, yy - 3, 496, 36, 40, 120, 210, 240);
            draw_text(frame_buf, x + 28, yy + 4, labels[i], 2, 255, 255, 255, 255);
        }
        blit_fb(fd, fb);
        int hit = -1;
        while (hit < 0) { for (int i = 0; i < 6; i++) { int v = gs_pressed(pins[i]); if (v && !old[i]) hit = pins[i]; old[i] = v; } wdt_disarm_and_kick(); mt6592_audio_pump(); sleep_ms(12); }
        if (hit == 114) selected = (selected + S_COUNT - 1) % S_COUNT;
        else if (hit == 82) selected = (selected + 1) % S_COUNT;
        else if (hit == 92) return;
        else if (hit == 167) {
            if (selected == S_CANCEL) return;
            if (selected == S_INFO) { save_info_panel(fd, fb, dir); for (int i = 0; i < 6; i++) old[i] = gs_pressed(pins[i]); continue; }
            if (selected == S_DELETE) {
                if (gs_dialog(fd, fb, (const uint16_t *)0, "ELIMINARE QUESTO SALVATAGGIO?", file_list[sub_sel], "SI, ELIMINA", "ANNULLA", 1) == 0) {
                    sv_delete_dir(dir);
                    load_psp_files_for_selection(cur_cat, cur_item);
                    if (sub_sel >= file_count) sub_sel = file_count ? file_count - 1 : 0;
                }
                return;
            }
            /* copy to the other memory, same folder name */
            const char *name = dir;
            for (int i = 0; dir[i]; i++) if (dir[i] == '/' && dir[i + 1]) name = dir + i + 1;
            const char *root = sd ? "/mnt/internal/PSP/SAVEDATA" : "/mnt/sdcard/PSP/SAVEDATA";
            if (!sd && sc3(33, (long)"/mnt/sdcard/PSP", 0, 0) != 0 && sc3(33, (long)"/mnt/sdcard", 0, 0) != 0) {
                gs_dialog(fd, fb, (const uint16_t *)0, "SCHEDA MICROSD NON PRESENTE", file_list[sub_sel], "OK", "INDIETRO", 0);
                return;
            }
            char dst[160];
            str_cat_path(dst, sizeof(dst), root, name);
            if (sc3(33, (long)dst, 0, 0) == 0 &&
                gs_dialog(fd, fb, (const uint16_t *)0, "SALVATAGGIO GIA PRESENTE", "SOVRASCRIVERE LA COPIA?", "SOVRASCRIVI", "ANNULLA", 1) != 0)
                return;
            sc3(39, (long)(sd ? "/mnt/internal/PSP" : "/mnt/sdcard/PSP"), 0777, 0);
            sc3(39, (long)root, 0777, 0);
            fill_rect(frame_buf, LW / 2 - 220, LH / 2 - 40, 440, 80, 14, 30, 58, 250);
            draw_text(frame_buf, LW / 2 - 190, LH / 2 - 12, "COPIA IN CORSO...", 3, 255, 255, 255, 255);
            blit_fb(fd, fb);
            int ok = sv_copy_dir(dir, dst);
            gs_dialog(fd, fb, (const uint16_t *)0, ok ? "SALVATAGGIO COPIATO" : "COPIA NON RIUSCITA", file_list[sub_sel], "OK", "INDIETRO", 0);
            load_psp_files_for_selection(cur_cat, cur_item);
            if (sub_sel >= file_count) sub_sel = file_count ? file_count - 1 : 0;
            return;
        }
    }
}

/* PS1 entries of the save list stand for a game with a suspended session. */
static void ps1_resume_menu(int fd, uint16_t *fb);

/* TRIANGLE on a game: PSP-style "Informazioni" panel. */
static void game_info_panel(int fd, uint16_t *fb) {
    const char *path = file_paths[sub_sel];
    pgm_load_game_meta((const char *)0);
    pgm_load_game_meta(path);
    char size_s[24] = "--", *o = size_s, *e = size_s + sizeof(size_s) - 1;
    int f = (int)sc3(5, (long)path, 0, 0);
    if (f >= 0) {
        uint64_t end = 0;
        if (sc5(140, f, 0, 0, (long)&end, 2 /* SEEK_END */) >= 0) {
            unsigned mb = (unsigned)(end >> 20);
            o = chg_put_int(o, e, (int)mb);
            o = chg_put(o, e, mb ? " MB" : " MB (MENO DI 1)");
            *o = 0;
        }
        sc1(6, f);
    }
    const char *fmt = p_strend_ci(path, ".iso") ? (ps1_disc_extension(path) ? "PS1" : "ISO (UMD)")
                    : p_strend_ci(path, ".cso") ? "CSO (UMD COMPRESSO)"
                    : p_strend_ci(path, ".pbp") ? "EBOOT.PBP"
                    : p_strend_ci(path, ".pbpx") ? "HOMEBREW NATIVO"
                    : ps1_disc_extension(path) ? "PLAYSTATION 1" : "ALTRO";
    int sd = path[0] == '/' && path[1] == 'm' && path[5] == 's' && path[6] == 'd';
    int psp = p_strend_ci(path, ".iso") || p_strend_ci(path, ".cso") || p_strend_ci(path, ".pbp");
    int music = psp && pgm_extract_asset(path, "SND0.AT3", (const char *)0);
    int anim = psp && pgm_extract_asset(path, "ICON1.PMF", (const char *)0);
    int rank = gl_recent_rank(path);
    char rank_s[24] = "MAI";
    if (rank < GL_RECENT_MAX) { o = rank_s; e = rank_s + sizeof(rank_s) - 1; o = chg_put(o, e, "N. "); o = chg_put_int(o, e, rank + 1); o = chg_put(o, e, " DEI RECENTI"); *o = 0; }
    const char *labels[] = { "TITOLO", "ID DISCO", "FORMATO", "DIMENSIONE", "MEMORIA", "MUSICA", "ICONA ANIMATA", "ULTIMO AVVIO" };
    const char *vals[] = { pgm_title[0] ? pgm_title : file_list[sub_sel], pgm_disc_id[0] ? pgm_disc_id : "--",
                           fmt, size_s, sd ? "SCHEDA MICROSD" : "MEMORIA INTERNA",
                           music ? "SI" : "NO", anim ? "SI" : "NO", rank_s };
    fill_rect(frame_buf, 0, 0, LW, LH, 0, 0, 0, 160);
    int x = LW / 2 - 330, y = LH / 2 - 230;
    fill_rect(frame_buf, x, y, 660, 460, 14, 30, 58, 250);
    draw_border(frame_buf, x, y, 660, 460, 3, 120, 210, 255, 255);
    draw_text(frame_buf, x + 24, y + 18, "INFORMAZIONI", 3, 255, 255, 255, 255);
    if (pgm_has_icon) {
        fill_rect(frame_buf, x + 470, y + 14, 150, 86, 255, 255, 255, 200);
        pgm_draw_icon(frame_buf, x + 473, y + 17, 144, 80);
    }
    for (int i = 0; i < 8; i++) {
        int yy = y + 110 + i * 40;
        draw_text(frame_buf, x + 28, yy, labels[i], 2, 150, 200, 240, 255);
        draw_text(frame_buf, x + 230, yy, vals[i], 2, 255, 255, 255, 255);
    }
    draw_text(frame_buf, x + 28, y + 420, "O / X: CHIUDI", 2, 185, 232, 255, 230);
    blit_fb(fd, fb);
    int prev = gs_pressed(167) || gs_pressed(92);
    for (;;) {
        int v = gs_pressed(167) || gs_pressed(92);
        if (v && !prev) break;
        prev = v;
        wdt_disarm_and_kick(); mt6592_audio_pump(); sleep_ms(12);
    }
}

static void ps1_resume_menu(int fd, uint16_t *fb) {
    static const char *const labels[] = { "RIPRENDI GIOCO", "INFORMAZIONI", "ANNULLA" };
    int selected = 0, old[6] = {0};
    const int pins[] = {114, 82, 83, 81, 167, 92};
    for (int i = 0; i < 6; i++) old[i] = gs_pressed(pins[i]);
    for (;;) {
        fill_rect(frame_buf, 0, 0, LW, LH, 0, 0, 0, 145);
        int x = LW / 2 - 240, y = LH / 2 - 110;
        fill_rect(frame_buf, x, y, 480, 220, 14, 30, 58, 250); draw_border(frame_buf, x, y, 480, 220, 3, 120, 210, 255, 255);
        draw_text(frame_buf, x + 24, y + 18, "OPZIONI PS1", 3, 255, 255, 255, 255);
        for (int i = 0; i < 3; i++) {
            int yy = y + 70 + i * 42;
            if (i == selected) fill_rect(frame_buf, x + 12, yy - 3, 456, 36, 40, 120, 210, 240);
            draw_text(frame_buf, x + 28, yy + 4, labels[i], 2, 255, 255, 255, 255);
        }
        blit_fb(fd, fb);
        int hit = -1;
        while (hit < 0) { for (int i = 0; i < 6; i++) { int v = gs_pressed(pins[i]); if (v && !old[i]) hit = pins[i]; old[i] = v; } wdt_disarm_and_kick(); mt6592_audio_pump(); sleep_ms(12); }
        if (hit == 114) selected = (selected + 2) % 3;
        else if (hit == 82) selected = (selected + 1) % 3;
        else if (hit == 92) return;
        else if (hit == 167) {
            if (selected == 0) { launch_game_file(file_paths[sub_sel]); return; }
            if (selected == 1) { game_info_panel(fd, fb); for (int i = 0; i < 6; i++) old[i] = gs_pressed(pins[i]); continue; }
            return;
        }
    }
}

static void game_context_menu(int fd, uint16_t *fb) {
    /* rows: start, info, order, network, the copy/move/delete actions, cancel */
    enum { R_START, R_INFO, R_SORT, R_NET, R_COPY_SD, R_MOVE_SD, R_COPY_INT, R_MOVE_INT, R_DELETE, R_CANCEL, R_COUNT };
    static const char *const fixed[R_COUNT] = {"AVVIA", "INFORMAZIONI", "ORDINA: ", "GIOCO IN RETE: ",
        "COPIA SU MICROSD", "SPOSTA SU MICROSD", "COPIA IN MEMORIA INTERNA", "SPOSTA IN MEMORIA INTERNA", "ELIMINA", "ANNULLA"};
    /* the original action numbers used below */
    static const int act_of[R_COUNT] = { 0, -1, -2, -3, 1, 2, 3, 4, 5, 6 };
    gl_load();
    int selected=0, old[6]={0};
    const int pins[]={114,82,83,81,167,92};
    for (int i=0;i<6;i++) old[i]=gs_pressed(pins[i]);
    for (;;) {
        fill_rect(frame_buf,0,0,LW,LH,0,0,0,145);
        int x=LW/2-300, y=LH/2-250;
        fill_rect(frame_buf,x,y,600,500,14,30,58,250); draw_border(frame_buf,x,y,600,500,3,120,210,255,255);
        draw_text(frame_buf,x+24,y+18,"OPZIONI GIOCO",3,255,255,255,255);
        for(int i=0;i<R_COUNT;i++){
            int yy=y+66+i*42;
            char row[64], *o=row, *e=row+sizeof(row)-1;
            o=chg_put(o,e,fixed[i]);
            if(i==R_SORT) o=chg_put(o,e,gl_sort_names[gl_sort_mode]);
            if(i==R_NET) o=chg_put(o,e,gl_net_names[gl_net_mode]);
            *o=0;
            if(i==selected) fill_rect(frame_buf,x+12,yy-3,576,36,40,120,210,240);
            draw_text(frame_buf,x+28,yy+4,row,2,255,255,255,255);
        }
        blit_fb(fd,fb);
        int hit=-1;
        while(hit<0){ for(int i=0;i<6;i++){int v=gs_pressed(pins[i]); if(v&&!old[i]) hit=pins[i]; old[i]=v;} wdt_disarm_and_kick(); mt6592_audio_pump(); sleep_ms(12); }
        if(hit==114) selected=(selected+R_COUNT-1)%R_COUNT; else if(hit==82) selected=(selected+1)%R_COUNT;
        else if(hit==92) return;
        else if(hit==167){
            int act=act_of[selected];
            if(act==-1){ game_info_panel(fd,fb); for(int i=0;i<6;i++) old[i]=gs_pressed(pins[i]); continue; }
            if(act==-2){
                gl_sort_mode=(gl_sort_mode+1)%GL_SORT_MODES; gl_save_prefs();
                char keep[128]; int k=0; while(file_paths[sub_sel][k]&&k<127){keep[k]=file_paths[sub_sel][k];k++;} keep[k]=0;
                gl_sort_files();
                for(int i=0;i<file_count;i++) if(p_str_eq(file_paths[i],keep)) sub_sel=i;
                continue;
            }
            if(act==-3){ gl_net_mode=(gl_net_mode+1)%GL_NET_MODES; gl_save_prefs(); continue; }
            if(act==0){ launch_game_file(file_paths[sub_sel]); return; }
            if(act==6) return;
            if(act==5){ if(gs_dialog(fd,fb,(const uint16_t*)0,"ELIMINARE QUESTO GIOCO?",file_list[sub_sel],"SI, ELIMINA","ANNULLA",1)==0){delete_game_pair(file_paths[sub_sel]); sc1(36,0); load_psp_files_for_selection(cur_cat,cur_item); if(sub_sel>=file_count)sub_sel=file_count?file_count-1:0;} return; }
            selected=act;
            const char *source=file_paths[sub_sel];
            int to_sd=(selected==1||selected==2);
            int source_sd = source[0]=='/' && source[1]=='m' && source[2]=='n' && source[3]=='t' && source[4]=='/' &&
                            source[5]=='s' && source[6]=='d' && source[7]=='c' && source[8]=='a' && source[9]=='r' && source[10]=='d' && source[11]=='/';
            if (source_sd == to_sd) {
                gs_dialog(fd,fb,(const uint16_t*)0,"GIOCO GIA SU QUESTA MEMORIA",file_list[sub_sel],"OK","INDIETRO",0);
                return;
            }
            const char *base=source; for(int j=0;source[j];j++) if(source[j]=='/') base=source+j+1;
            const char *kind=(p_strend_ci(source,".iso")||p_strend_ci(source,".cso"))?"ISO":(ps1_disc_extension(source)?"PS1":"PSP/GAME");
            char dst[128]; const char *root=to_sd?"/mnt/sdcard/":"/mnt/internal/";
            int at=0; while(root[at]&&at<127){dst[at]=root[at];at++;} int k=0; while(kind[k]&&at<110)dst[at++]=kind[k++]; dst[at++]='/'; k=0; while(base[k]&&at<127)dst[at++]=base[k++]; dst[at]=0;
            for (int plen=0; dst[plen]; plen++) if(dst[plen]=='/') { if(plen) { char save=dst[plen]; dst[plen]=0; sc3(39,(long)dst,0777,0); dst[plen]=save; } }
            int copied=copy_with_progress(source,dst);
            char side_src[128], side_dst[128];
            if (copied && p_strend_ci(source,".cue")) {
                char names[16][64], src_dir[128], dst_dir[128];
                int tracks=cue_track_names(source,names,16), z=0;
                while(source[z]&&z<127){src_dir[z]=source[z];z++;} src_dir[z]=0; while(z>0&&src_dir[z-1]!='/')z--; src_dir[z]=0;
                z=0; while(dst[z]&&z<127){dst_dir[z]=dst[z];z++;} dst_dir[z]=0; while(z>0&&dst_dir[z-1]!='/')z--; dst_dir[z]=0;
                for(int ti=0;ti<tracks&&copied;ti++){str_cat_path(side_src,sizeof(side_src),src_dir,names[ti]);str_cat_path(side_dst,sizeof(side_dst),dst_dir,names[ti]);copied=copy_with_progress(side_src,side_dst);}
            }
            if(copied && (selected==2||selected==4)) delete_game_pair(source);
            sc1(36,0); load_psp_files_for_selection(cur_cat,cur_item); return;
        }
    }
}


static void play_native_preview(const char *path) {
    xge_stop();
    /* The package at this path may have been replaced while browsing. */
    pgm_load_game_meta((const char *)0);
    pgm_load_game_meta(path);
    if (!pgm_preview_size) return;

    static const char clip[] = "/tmp/pbpx-preview.mpg";
    int fd = pgm_open_ro(path);
    if (fd < 0) return;
    int ready = pgm_seek_fd(fd, pgm_preview_off) == 0 &&
                copy_game_payload(fd, clip, pgm_preview_size, 0600);
    pgm_close_fd(fd);
    if (!ready) return;

    pcm_close();
    long pid = sc1(2, 0);
    if (pid == 0) {
        const char *argv[] = { "/bin/psp_media", "--preview", clip, (const char *)0 };
        const char *envp[] = { (const char *)0 };
        sc3(11, (long)argv[0], (long)argv, (long)envp);
        sc1(248, 127);
    }
    if (pid > 0) {
        int status = 0;
        unsigned start = now_ms();
        while (sc4(114, pid, (long)&status, 1, 0) == 0) {
            if (now_ms() - start > 10000u) {
                sc3(37, pid, 9 /* SIGKILL */, 0);
                sc4(114, pid, (long)&status, 0, 0);
                break;
            }
            wdt_disarm_and_kick();
            sleep_ms(25);
        }
    }
    sc1(10, (long)clip);
}


/* Rows shared with the phone settings. These actions run in either layout. */
static const struct { int tab, row; } xmb_advanced[] = {
    {2, 4}, {5, 3}, {4, 6}, {0, 5}, {7, 7},
    {7, 1}, {7, 2}, {7, 3}, {7, 4}, {7, 5}, {4, 5},
    {6, 4}, {6, 5}, {6, 6}, {6, 7}, {2, 5}, {5, 6},
    {8, 0}, {8, 1}, {8, 2}, {8, 3},
};
#define XMB_ADVANCED_COUNT ((int)(sizeof(xmb_advanced) / sizeof(xmb_advanced[0])))
static void p_charge_activate(int row);
static int p_settings_rows_for_tab(int tab, const char **labels, const char **vals);

enum { XMB_NET_APPLY = 6, XMB_NET_STATIC, XMB_NET_HIDDEN, XMB_NET_SAMBA, XMB_NET_REMOTE, XMB_NET_BASE };
static int xmb_wifi_edit;
static int xmb_saved_network = -1;
static int xmb_saved_action;
static int xmb_ipcfg_edit;
static void xmb_render_ipcfg(int px, int py, int pw, int ph);
static void xmb_ipcfg_key(int pin);
static void xmb_ipcfg_touch(int x, int y);
static void xmb_edit_saved_wifi(void);
static void xmb_open_hidden_wifi(void);
static void xmb_render_wifi_password(int px, int py);
static void xmb_wifi_password_touch(int x, int y, int px, int py);
static void xmb_open_wifi_password(int ap);

static void xmb_render_phone_sub(int px, int py, int pw, int ph);
static void xmb_confirm_phone_sub(void);
static int  xmb_max_phone_sub(void);

static void render_submenu_panel(void) {
    /* Authentic PSP right-side slide-in settings drawer using unified theme colors */
    const unified_theme_t *th = &themes[cur_theme];
    int px = 610, py = 96, pw = LW - px - 24, ph = LH - 148;
    fill_rect(frame_buf, px, py, pw, ph, th->title_r, th->title_g, th->title_b, 238);
    draw_border(frame_buf, px, py, pw, ph, 2, th->acc_r, th->acc_g, th->acc_b, 235);
    draw_text(frame_buf, px + 28, py + 24, cats[cur_cat].items[cur_item], 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    fill_rect(frame_buf, px + 24, py + 60, pw - 48, 2, th->acc_r, th->acc_g, th->acc_b, 180);

    if (xmb_wifi_edit) {
        xmb_render_wifi_password(px, py);
    } else if (xmb_ipcfg_edit) {
        xmb_render_ipcfg(px, py, pw, ph);
    } else if (xmb_saved_network >= 0 && xmb_saved_network < wifi_saved_cnt) {
        const char *actions[] = {"CONNETTI", "MODIFICA PASSWORD", "DIMENTICA RETE", "IMPOSTAZIONI IP (DHCP / STATICO)"};
        draw_text_cs(frame_buf, px + 28, py + 80, wifi_saved[xmb_saved_network].ssid,
                     2, th->txt_r, th->txt_g, th->txt_b, 255);
        for (int i = 0; i < 4; ++i)
            draw_text(frame_buf, px + 28, py + 132 + i * 44, actions[i], 2,
                      th->t_fg_r, th->t_fg_g, th->t_fg_b, i == xmb_saved_action ? 255 : 140);
    } else if (cur_cat == 0 && cur_item == 12) {
        int start = sub_sel >= 7 ? sub_sel - 6 : 0;
        for (int i = start; i < XMB_ADVANCED_COUNT && i < start + 7; ++i) {
            const char *labels[8], *values[8];
            int row = xmb_advanced[i].row;
            int tab = xmb_advanced[i].tab;
            if (tab == 8) {
                labels[0] = "STATO RICARICA"; values[0] = charge_summary();
                labels[1] = "LIMITE DA PORTA PC"; values[1] = chg_pc_limit_str[chg_pc_limit % 3];
                labels[2] = "CORRENTE DI CARICA"; values[2] = charge_current_str();
                labels[3] = "VALORI ANDROID ORIGINALI"; values[3] = "500 MA DA PC / 550 MA";
            } else {
                p_settings_rows_for_tab(tab, labels, values);
                if (tab == 6 && row == 5) values[row] = internal_format_status();
            }
            int y = py + 75 + (i - start) * 55;
            draw_text(frame_buf, px + 28, y, labels[row], 2,
                      th->t_fg_r, th->t_fg_g, th->t_fg_b, i == sub_sel ? 255 : 170);
            draw_text(frame_buf, px + 28, y + 22, values[row], 2,
                      th->acc_r, th->acc_g, th->acc_b, i == sub_sel ? 255 : 170);
        }
        draw_text(frame_buf, px + 28, py + ph - 40, "X:CAMBIA   O:INDIETRO",
                  2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
    } else if (cur_cat == 0 && cur_item == 1) {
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
            opt_tones    ? "TONI TASTI: ON" : "TONI TASTI: OFF",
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
        const char *opts[5] = {
            orient_mode ? "ROTAZIONE: AUTO (SENSORE)" : "ROTAZIONE: MANUALE",
            "NOME SISTEMA: PSP PHONE",
            "AGGIORNA DRIVER DA MEMORY STICK",
            "AGGIORNA FIRMWARE PSP PHONE",
            "RIAVVIA ORA"
        };
        for (int i = 0; i < 5; i++) {
            int y = py + 70 + i * 54;
            if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 8, pw - 40, 48, th->hi_r, th->hi_g, th->hi_b, 120);
            draw_text(frame_buf, px + 36, y + 4, opts[i], 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, i == sub_sel ? 255 : 195);
        }
        draw_text(frame_buf, px + 28, py + ph - 40, "X:CAMBIA/ESEGUI   O:INDIETRO", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
    } else if (cur_cat == 0 && cur_item == 4) {
        /* Data e Ora: NTP automatico + regolazione manuale */
        const char *lbl[5] = {"ORA AUTO (NTP)", "ORA (+1)", "MINUTI (+5)", "GIORNO (+1)", "MESE (+1)"};
        int vals[5] = {0, clk_hour, clk_min, clk_day, clk_mon};
        for (int i = 0; i < 5; i++) {
            int y = py + 84 + i * 62;
            if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 8, pw - 40, 46, 200, 240, 255, 55);
            draw_text(frame_buf, px + 36, y + 4, lbl[i], 3, 255, 255, 255, i == sub_sel ? 255 : 185);
            if (i == 0) draw_text(frame_buf, px + pw - 290, y + 8, ntp_status_str(), 2,
                                  opt_ntp ? 140 : 255, opt_ntp ? 255 : 190, opt_ntp ? 170 : 140, 255);
            else draw_2d(frame_buf, px + pw - 96, y + 4, vals[i], 3, 255, 240, 140, 255);
        }
        draw_text(frame_buf, px + 28, py + ph - 40, "X:CAMBIA/INCREMENTA   O:INDIETRO", 2, 185, 232, 255, 220);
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
        const char *popts[6] = {
            bstr[hw_bls_level % 5],
            opt_vibrate ? "VIBRAZIONE: ON" : "VIBRAZIONE: OFF",
            p_bat_pct ? "MOSTRA %: ON" : "MOSTRA %: OFF",
            "CALCOLO: MODELLO ANDROID",
            opt_key_unlock ? "SBLOCCO CON TASTI: SI" : "SBLOCCO CON TASTI: NO",
            "SPEGNI SCHERMO"
        };
        for (int i = 0; i < 6; i++) {
            int y = py + 82 + i * 43;
            if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 8, pw - 40, 46, th->hi_r, th->hi_g, th->hi_b, 120);
            draw_text(frame_buf, px + 36, y + 6, popts[i], 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, i == sub_sel ? 255 : 195);
            if (i == 5) draw_text(frame_buf, px + 292, y + 9, screensaver_labels[opt_screensaver],
                                  2, th->acc_r, th->acc_g, th->acc_b, 255);
        }
        draw_text(frame_buf, px + 28, py + 355, bg_status_text(), 2, th->acc_r, th->acc_g, th->acc_b, 255);
        draw_text(frame_buf, px + 28, py + 386, "CARICA STIMATA", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
        draw_text(frame_buf, px + 240, py + 386, battery_percent_text(), 2, th->acc_r, th->acc_g, th->acc_b, 255);
        draw_text(frame_buf, px + 28, py + ph - 40, "X:CAMBIA   O:INDIETRO", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
    } else if (cur_cat == 0 && cur_item == 6) {
        /* Audio (MT6592 AFE + MT6322 + GPIO119 Ext Amp) */
        const char *aopts[7] = {
            opt_tones ? "TONI TASTI: ON" : "TONI TASTI: OFF",
            audio_spk_on ? "USCITA: SPEAKER" : "USCITA: SOLO CUFFIE",
            "VOLUME HW (0..7):",
            "TEST AUDIO (MELODIA)",
            "SUONERIA:",
            "PROFILO:",
            "AVVISO PROFILO:"
        };
        for (int i = 0; i < 7; i++) {
            int y = py + 84 + i * 56;
            if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 8, pw - 40, 48, th->hi_r, th->hi_g, th->hi_b, 120);
            draw_text(frame_buf, px + 34, y + 4, aopts[i], 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, i == sub_sel ? 255 : 200);
            if (i == 2) draw_2d(frame_buf, px + 320, y + 4, audio_vol, 2, th->acc_r, th->acc_g, th->acc_b, 255);
            if (i == 4) draw_text(frame_buf, px + 200, y + 4, ringtone_names[opt_ringtone % RINGTONE_COUNT], 2, th->acc_r, th->acc_g, th->acc_b, 255);
            if (i == 5) draw_text(frame_buf, px + 200, y + 4, p_profiles[p_profile & 7], 2, th->acc_r, th->acc_g, th->acc_b, 255);
            if (i == 6) draw_text(frame_buf, px + 236, y + 4, ringer_mode_str(), 2, th->acc_r, th->acc_g, th->acc_b, 255);
        }
        draw_text(frame_buf, px + 28, py + 436, "BRANO COME SUONERIA: MUSICA > BRANO > TRIANGOLO", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 200);
        draw_text(frame_buf, px + 28, py + 470, audio_dma_running ? "AUDIO ALSA: IN RIPRODUZIONE" : "AUDIO ALSA: PRONTO", 2, th->acc_r, th->acc_g, th->acc_b, 240);
        draw_text(frame_buf, px + 28, py + ph - 40, "X:CAMBIA / SUONA   O:INDIETRO", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
    } else if (cur_cat == 0 && cur_item == 8) {
        /* Impostazioni di Rete: Wi-Fi, SSH/FTP, DHCP/Statico + IPv4/IPv6 — 100% nativo in XMB */
        static const char *const vnames[3] = {"PROTOCOLLO: SOLO IPV4", "PROTOCOLLO: SOLO IPV6", "PROTOCOLLO: IPV4 + IPV6"};
        const char *nopts[XMB_NET_BASE] = {
            wifi_enabled ? (wifi_state == WST_CONNECTED ? "WI-FI: ON (CONNESSO)" : "WI-FI: ON (ATTIVO)") : "WI-FI: OFF",
            wifi_scan_at > 0 ? "WI-FI: SCANSIONE IN CORSO..." : "SCANSIONA RETI WI-FI",
            remote_ssh_en ? "SSH SERVER (PORTA 22): ON" : "SSH SERVER (PORTA 22): OFF",
            remote_ftp_en ? "FTP SERVER (PORTA 21): ON" : "FTP SERVER (PORTA 21): OFF",
            net_mode == 0 ? "MODALITA: DHCP (AUTO)" : "MODALITA: STATICO (NORMALE)",
            vnames[net_ip_ver % 3],
            "APPLICA E CONNETTI ORA",
            net_static_preset == 0 ? "IP STATICO: 192.168.7.2" :
                (net_static_preset == 1 ? "IP STATICO: 192.168.1.50" : "IP STATICO: 10.0.0.50"),
            "AGGIUNGI RETE NASCOSTA",
            remote_smbd_pid > 0 && remote_nmbd_pid > 0 ? "SAMBA WINDOWS/LINUX: ON" : "SAMBA WINDOWS/LINUX: OFF",
            remote_view_pid > 0 ? "SCHERMO + COMANDI PC (:8080): ON" : "SCHERMO + COMANDI PC (:8080): OFF"
        };
        int total = XMB_NET_BASE + wifi_saved_cnt + (wifi_enabled ? wifi_ap_cnt : 0);
        int start = sub_sel >= 7 ? sub_sel - 6 : 0;
        for (int vi = 0; vi < 7 && start + vi < total; vi++) {
            int i = start + vi;
            int y = py + 72 + vi * 38;
            if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 4, pw - 40, 34, th->hi_r, th->hi_g, th->hi_b, 120);
            if (i < XMB_NET_BASE) {
                draw_text(frame_buf, px + 34, y + 3, nopts[i], 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, i == sub_sel ? 255 : 200);
            } else if (i < XMB_NET_BASE + wifi_saved_cnt) {
                int saved = i - XMB_NET_BASE;
                draw_text_cs(frame_buf, px + 34, y + 3, wifi_saved[saved].ssid, 2,
                             th->t_fg_r, th->t_fg_g, th->t_fg_b, i == sub_sel ? 255 : 205);
                draw_text(frame_buf, px + pw - 160, y + 3, "SALVATA", 2, th->acc_r, th->acc_g, th->acc_b, 235);
            } else {
                int ai = i - XMB_NET_BASE - wifi_saved_cnt;
                draw_text_cs(frame_buf, px + 34, y + 3, wifi_aps[ai].ssid, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, i == sub_sel ? 255 : 205);
                draw_text(frame_buf, px + pw - 160, y + 3, wifi_aps[ai].saved >= 0 ? "SALVATA" : "RETE", 2, th->acc_r, th->acc_g, th->acc_b, 235);
            }
        }
        draw_text(frame_buf, px + 28, py + 346, "IPV4:", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
        draw_text(frame_buf, px + 110, py + 346, net_ipv4_str, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        draw_text(frame_buf, px + 28, py + 372, "IPV6:", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
        draw_text(frame_buf, px + 110, py + 372, net_ipv6_str, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        draw_text(frame_buf, px + 28, py + 402, wifi_msg && wifi_msg[0] ? wifi_msg : net_status, 2, th->acc_r, th->acc_g, th->acc_b, 255);
        draw_text(frame_buf, px + 28, py + ph - 40, "X:CAMBIA / CONNETTI   O:INDIETRO", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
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
    } else if (cur_cat == 0 && cur_item == 9) {
        /* Impostazioni Bluetooth — 100% nativo in XMB! */
        const char *bopts[4] = {
            bt_enabled ? "BLUETOOTH: ON (ATTIVO)" : "BLUETOOTH: OFF",
            bt_discoverable ? "VISIBILE A TUTTI: ON" : "VISIBILE A TUTTI: OFF",
            bt_job_pid > 0 ? "SCANSIONE IN CORSO..." : "SCANSIONA DISPOSITIVI",
            bt_vol_str()
        };
        int total = 4 + (bt_enabled ? bt_dev_cnt : 0);
        int start = sub_sel >= 7 ? sub_sel - 6 : 0;
        for (int vi = 0; vi < 7 && start + vi < total; vi++) {
            int i = start + vi;
            int y = py + 76 + vi * 42;
            if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 4, pw - 40, 36, th->hi_r, th->hi_g, th->hi_b, 120);
            if (i < 4) {
                draw_text(frame_buf, px + 34, y + 4, bopts[i], 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, i == sub_sel ? 255 : 200);
            } else {
                int di = i - 4;
                draw_text(frame_buf, px + 34, y + 4, bt_devs[di].name, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, i == sub_sel ? 255 : 205);
                draw_text(frame_buf, px + pw - 190, y + 4, bt_devs[di].connected ? "SCOLLEGA" : "ABBINA", 2, th->acc_r, th->acc_g, th->acc_b, 235);
            }
        }
        draw_text(frame_buf, px + 28, py + 382, bt_msg[0] ? bt_msg : bt_state_str(), 2, th->acc_r, th->acc_g, th->acc_b, 245);
        draw_text(frame_buf, px + 28, py + ph - 40, "X:CAMBIA / CONNETTI   O:INDIETRO", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
    } else if (cur_cat == 6 && cur_item > 0) {
        xmb_render_phone_sub(px, py, pw, ph);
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
            int list_top = py + 114;
            int max_rows = 7;
            if (cur_cat == 4 && sub_sel >= 0 && sub_sel < file_count) {
                pgm_load_game_meta(file_paths[sub_sel]);
                if (pgm_has_icon) {
                    /* PSP EBOOT-style game preview: ICON0 (216x120) + title */
                    int ix = px + 28, iy = py + 106, iw = 216, ih = 120;
                    fill_rect(frame_buf, ix - 3, iy - 3, iw + 6, ih + 6, 255, 255, 255, 195);
                    if (!xge_draw_icon(frame_buf, ix, iy, iw, ih)) pgm_draw_icon(frame_buf, ix, iy, iw, ih);
                    const char *gtitle = pgm_title[0] ? pgm_title : file_list[sub_sel];
                    draw_text(frame_buf, ix + iw + 18, iy + 14, gtitle, 2, 255, 255, 255, 255);
                    draw_text(frame_buf, ix + iw + 18, iy + 84, "PREMI X PER AVVIARE", 2, 255, 235, 150, 240);
                    list_top = py + 242;
                    max_rows = 5;
                }
            }
            int start = sub_sel >= max_rows ? sub_sel - max_rows + 1 : 0;
            for (int i = start; i < file_count && i < start + max_rows; i++) {
                int y = list_top + (i - start) * 48;
                if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 6, pw - 40, 38, 200, 240, 255, 65);
                draw_text(frame_buf, px + 34, y + 4, file_list[i], 2, 255, 255, 255, i == sub_sel ? 255 : 195);
            }
        }
        if (launch_msg[0]) draw_text(frame_buf, px + 28, py + ph - 72, launch_msg, 2, 255, 220, 120, 255);
        draw_text(frame_buf, px + 28, py + ph - 40, cur_cat == 4 && cur_item <= 1 ? "X:AVVIA   TRIANGOLO:OPZIONI   O:INDIETRO"
                                                       : cur_cat == 4 && cur_item == 2 ? "X:INFORMAZIONI   TRIANGOLO:OPZIONI   O:INDIETRO"
                                                                         : "X:APRI   SEL:ELIMINA   O:INDIETRO", 2, 185, 232, 255, 220);
    } else {
        draw_text(frame_buf, px + 28, py + 100, cats[cur_cat].sub[cur_item], 2, 230, 248, 255, 255);
        if (cur_cat == 0 && (cur_item == 7 || cur_item == 8)) {
            draw_text(frame_buf, px + 28, py + 150, "CHIP MTK CONNSYS: DRIVER 6.18 NON", 2, 255, 220, 150, 240);
            draw_text(frame_buf, px + 28, py + 184, "ANCORA DISPONIBILE. USA USB OTG.", 2, 255, 220, 150, 240);
        }
        draw_text(frame_buf, px + 28, py + ph - 40, "O:INDIETRO", 2, 185, 232, 255, 220);
    }
}

static void draw_cellular_status_bar(uint16_t *dst, int x, int y) {
    const unified_theme_t *th = &themes[cur_theme];
    /* Mini antenna mast + waves */
    fill_rect(dst, x + 7, y + 6, 3, 22, th->txt_r, th->txt_g, th->txt_b, 235);
    fill_rect(dst, x + 2, y + 4, 13, 3, th->acc_r, th->acc_g, th->acc_b, 240);
    fill_rect(dst, x + 4, y + 9, 9, 2, th->acc_r, th->acc_g, th->acc_b, 210);
    /* 5 colored signal bars (red -> amber -> lime -> green) */
    int bars = opt_airplane ? 0 : (md_sig_bars > 5 ? 5 : md_sig_bars);
    static const uint8_t br[5] = { 245, 255, 195, 110,  55 };
    static const uint8_t bg[5] = {  85, 185, 240, 245, 245 };
    static const uint8_t bb[5] = {  65,  50,  65,  95, 130 };
    for (int b = 0; b < 5; b++) {
        int bh = 6 + b * 4;
        int bx = x + 22 + b * 8;
        int by = y + 28 - bh;
        int lit = (b < bars);
        fill_rect(dst, bx, by, 5, bh,
                  lit ? br[b] : 115, lit ? bg[b] : 125, lit ? bb[b] : 140, lit ? 255 : 115);
    }
    /* Operator name + RAT */
    const char *op = opt_airplane ? "AEREO" :
        ((md_sim_state[0] == SIM_ST_READY || md_sim_state[1] == SIM_ST_READY)
            ? md_sim_operator_label(md_first_ready_sim())
            : (md_ready ? "NESSUNA SIM" : "MODEM..."));
    draw_text(dst, x + 70, y + 6, op, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 245);
    int op_w = 0; while (op[op_w]) op_w++;
    int nx = x + 70 + op_w * 12 + 12;
    if (!opt_airplane && (md_actual_rat == 2 || md_actual_rat == 3)) {
        draw_text(dst, nx, y + 6, md_actual_rat == 3 ? "3G" : "2G", 2, th->acc_r, th->acc_g, th->acc_b, 245);
        nx += 34;
    }
    if (md_missed_cnt > 0) {
        fill_rect(dst, nx, y + 2, 92, 26, 205, 42, 48, 240);
        char mb[12];
        mb[0] = (char)('0' + (md_missed_cnt > 9 ? 9 : md_missed_cnt));
        mb[1] = ' '; mb[2] = 'P'; mb[3] = 'E'; mb[4] = 'R'; mb[5] = 'S'; mb[6] = md_missed_cnt == 1 ? 'A' : 'E'; mb[7] = 0;
        draw_text(dst, nx + 8, y + 7, mb, 2, 255, 255, 255, 255);
    }
    if (p_sms_unread > 0) {
        int sx = nx + (md_missed_cnt > 0 ? 104 : 0);
        fill_rect(dst, sx, y + 2, 92, 26, 40, 110, 205, 240);
        char sb[8];
        sb[0] = (char)('0' + (p_sms_unread > 9 ? 9 : p_sms_unread));
        sb[1] = ' '; sb[2] = 'S'; sb[3] = 'M'; sb[4] = 'S'; sb[5] = 0;
        draw_text(dst, sx + 8, y + 7, sb, 2, 255, 255, 255, 255);
    }
    if (wa_unread > 0 || wa_blink) {
        int wx = nx + (md_missed_cnt > 0 ? 104 : 0) + (p_sms_unread > 0 ? 104 : 0);
        int a = (!wa_blink || ((now_ms() / 400) & 1)) ? 245 : 90;
        fill_rect(dst, wx, y + 2, 92, 26, 37, 170, 90, a);
        char wb[8] = { (char)('0' + (wa_unread > 9 ? 9 : wa_unread)), ' ', 'W', 'A', 0 };
        draw_text(dst, wx + 8, y + 7, wb, 2, 255, 255, 255, a);
    }
    if (md_in_call) {
        fill_rect(dst, 430, y - 4, 330, 36, 26, 152, 74, 245);
        draw_border(dst, 430, y - 4, 330, 36, 2, 165, 255, 195, 255);
        draw_text(dst, 444, y + 6, "IN CHIAMATA", 2, 255, 255, 255, 255);
        fill_rect(dst, 640, y - 4, 120, 36, 200, 40, 40, 250);
        draw_text(dst, 664, y + 6, "CHIUDI", 2, 255, 255, 255, 255);
    }
}

static void draw_gps_status_icon(uint16_t *dst, int x, int y, int tick); /* psp_phone_ui.h */

static void render_xmb_landscape(int fd, uint16_t *fb, int tick) {
    const unified_theme_t *th = &themes[cur_theme];
    int use_pic1 = 0;
    if (sub_open && cur_cat == 4 && file_count > 0 && sub_sel >= 0 && sub_sel < file_count) {
        pgm_load_game_meta(file_paths[sub_sel]);
        if (pgm_has_pic1) { pgm_draw_pic1_land(frame_buf); use_pic1 = 1; }
    }
    if (!use_pic1) {
        uint32_t *d32 = (uint32_t *)frame_buf;
        const uint32_t *s32 = (const uint32_t *)bg_land;
        for (int i = 0; i < (PW * PH) / 2; i++) d32[i] = s32[i];
    }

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

    draw_cellular_status_bar(frame_buf, 34, 26);
    draw_clock(frame_buf, LW - 390, 32, 3);
    draw_battery(frame_buf, LW - 95, 30, tick);
    draw_wifi_status_icon(frame_buf, LW - 450, 30);
    draw_bt_status_icon(frame_buf, LW - 504, 30);
    draw_gps_status_icon(frame_buf, LW - 562, 30, tick);
    if (music_bg_pid > 0 && music_bg_name[0]) {
        char t[26] = "> ";
        int k = 2;
        for (int i = 0; music_bg_name[i] && k < 24; i++) t[k++] = music_bg_name[i];
        t[k] = 0;
        draw_text(frame_buf, LW - 920, 36, t, 2, th->acc_r, th->acc_g, th->acc_b, 235);
    }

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
        fill_rect(frame_buf, sub_x, y + 4, 24, 24, sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, sel ? 245 : 140);
        fill_rect(frame_buf, sub_x + 5, y + 9, 14, 14, th->title_r, th->title_g, th->title_b, 200);
        draw_text(frame_buf, sub_x + 40, y + 2, cats[cur_cat].items[i], 3,
                  sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, sel ? 255 : 175);
        if (sel && !sub_open) {
            draw_text(frame_buf, sub_x + 40, y + 29, cats[cur_cat].sub[i], 2, th->txt_r, th->txt_g, th->txt_b, 225);
        }
    }

    if (sub_open) render_submenu_panel();
    wa_draw_widget_xmb(frame_buf, tick);

    draw_text(frame_buf, 36, LH - 36, "X:APRI  O:INDIETRO  SWITCH PHONE:TELEFONO",
              2, th->txt_r, th->txt_g, th->txt_b, 215);
    draw_text(frame_buf, LW - 310, LH - 36, orient_mode ? "ROT:AUTO" : "ROT:MANUALE",
              2, th->acc_r, th->acc_g, th->acc_b, 235);

    blit_fb(fd, fb);
}

static int is_video_file(const char *path) {
    static const char *const extensions[] = {
        ".mpg", ".mpeg", ".mpe", ".mp4", ".m4v", ".mkv", ".webm", ".mov", ".qt",
        ".avi", ".divx", ".wmv", ".asf", ".flv", ".f4v", ".ts", ".m2ts", ".mts",
        ".vob", ".ogv", ".3gp", ".3g2", ".rm", ".rmvb", ".mxf", ".nut", ".m2v",
        ".h264", ".h265", ".hevc", ".ivf", ".mjpeg", ".mjpg"
    };
    for (unsigned i = 0; i < sizeof(extensions) / sizeof(extensions[0]); i++)
        if (p_strend_ci(path, extensions[i])) return 1;
    return 0;
}

/* An incoming call while a media player or the camera runs: stop it (video
 * players save their position on SIGTERM) so the main loop shows the call. */
static int media_call_poll(long pid, int *status) {
    static unsigned next;
    unsigned now = now_ms();
    if ((int)(now - next) < 0) return 0;
    next = now + 100u;
    md_poll(now);
    if (!md_ringing) return 0;
    gs_end(pid, status);
    launch_msg = "CHIAMATA IN ARRIVO";
    return 1;
}

/* Reads the track name the background player announced; 0 if none. */
static int music_bg_marker(void) {
    char b[192];
    int fd = (int)sc3(5, (long)MUSIC_BG_FILE, 0, 0);
    if (fd < 0) return 0;
    long n = sc3(3, fd, (long)b, sizeof(b) - 1);
    sc1(6, fd);
    if (n <= 0) return 0;
    b[n] = 0;
    const char *base = b;
    int end = 0;
    for (int i = 0; b[i] && b[i] != '\n'; i++) { if (b[i] == '/') base = b + i + 1; end = i + 1; }
    b[end] = 0;
    int dot = -1;
    for (int i = 0; base[i]; i++) if (base[i] == '.') dot = i;  /* drop the extension */
    int k = 0;
    while (base[k] && k != dot && k < (int)sizeof(music_bg_name) - 1) {
        char c = base[k];
        if (c >= 'a' && c <= 'z') c -= 32;
        music_bg_name[k++] = c;
    }
    music_bg_name[k] = 0;
    return 1;
}

static void music_bg_stop(void) {
    if (music_bg_pid > 0) {
        int st = 0;
        sc3(37, music_bg_pid, 18 /* SIGCONT */, 0);
        sc3(37, music_bg_pid, 15 /* SIGTERM */, 0);
        unsigned t0 = now_ms();
        while (sc4(114, music_bg_pid, (long)&st, 1, 0) != music_bg_pid) {
            if (now_ms() - t0 > 1000) { sc3(37, music_bg_pid, 9, 0); sc4(114, music_bg_pid, (long)&st, 0, 0); break; }
            sleep_ms(10);
        }
    }
    music_bg_pid = 0;
    music_bg_name[0] = 0;
    sc1(10, (long)MUSIC_BG_FILE);
}

/* Main loop: notice the end of the playlist, follow track changes, and stop
 * for an incoming call like the foreground player does. */
static void music_bg_poll(unsigned now) {
    static unsigned next;
    if (music_bg_pid <= 0 || (int)(now - next) < 0) return;
    next = now + 500u;
    int st = 0;
    if (sc4(114, music_bg_pid, (long)&st, 1, 0) == music_bg_pid) {
        music_bg_pid = 0;
        music_bg_name[0] = 0;
        sc1(10, (long)MUSIC_BG_FILE);
        return;
    }
    if (md_ringing) { music_bg_stop(); return; }
    music_bg_marker();
}

/* Waits on the music player in the foreground. Returns when it exits, or
 * when it goes to the background (then it keeps playing). */
static void music_wait_player(long pid, int resumed) {
    unsigned t0 = now_ms();
    int st = 0;
    for (;;) {
        if (sc4(114, pid, (long)&st, 1, 0) == pid) { music_bg_pid = 0; music_bg_name[0] = 0; break; }
        wdt_disarm_and_kick();
        if (media_call_poll(pid, &st)) { music_bg_pid = 0; music_bg_name[0] = 0; break; }
        /* the marker of the previous background run may linger a moment */
        if ((!resumed || now_ms() - t0 > 300) && music_bg_marker()) { music_bg_pid = pid; break; }
        sleep_ms(30);
    }
    if (!music_bg_pid) sc1(10, (long)MUSIC_BG_FILE);
    init_gpio_baseline();
}

static void launch_video_file(const char *path) {
    music_bg_stop();
    pcm_close();
    mt6592_set_cpu_clk(opt_cpu_game);
    long pid = sc1(2, 0);
    if (pid == 0) {
        const char *argv[] = { "/system/bin/psp_video", "--video", path, (const char *)0 };
        const char *envp[] = {
            "HOME=/persist",
            "LD_LIBRARY_PATH=/system/lib",
            "LIBGL_DRIVERS_PATH=/system/lib/dri",
            "GBM_BACKENDS_PATH=/system/lib/gbm",
            "MESA_SHADER_CACHE_DIR=/persist/apps/ppsspp/shader-cache",
            "SDL_VIDEODRIVER=kmsdrm",
            "SDL_KMSDRM_SURFACE_FORMAT=RGB565",
            "ALSA_CONFIG_PATH=/system/share/alsa/pspphone.conf",
            (const char *)0
        };
        sc3(11, (long)argv[0], (long)argv, (long)envp);
        argv[0] = "/bin/psp_media";
        sc3(11, (long)argv[0], (long)argv, (long)envp);
        sc1(248, 127);
    }
    if (pid > 0) {
        int status = 0, low_battery = 0;
        unsigned last = now_ms();
        while (sc4(114, pid, (long)&status, 1, 0) != pid) {
            wdt_disarm_and_kick();
            if (media_call_poll(pid, &status)) break;
            unsigned now = now_ms();
            if (now - last >= 1000) {
                last = now;
                fan5405_poll_charger();
                hw_poll_battery();
                if (chg_state != 1 && battery_sample_mv > 2800 && battery_sample_mv < 3480)
                    low_battery++;
                else
                    low_battery = 0;
                if (low_battery >= 3) {
                    gs_end(pid, &status); /* SIGTERM lets the player write its last position. */
                    sc1(36, 0);
                    fb_take_display(g_fbfd);
                    kpoc_draw(g_fbfd, g_fb, now_ms(), "BATTERIA SCARICA");
                    sleep_ms(1500);
                    kpoc_power_off();
                    break;
                }
            }
            sleep_ms(30);
        }
    }
    mt6592_set_cpu_clk(opt_cpu_xmb);
    restore_display_after_game();
    init_gpio_baseline();
}

#include "psp_phone_ui.h"

static void handle_submenu_confirm(void) {
        if (cur_cat == 0 && cur_item == 12 && sub_sel >= 0 && sub_sel < XMB_ADVANCED_COUNT) {
            int tab = xmb_advanced[sub_sel].tab, row = xmb_advanced[sub_sel].row;
            if (tab == 8) p_charge_activate(row);
            else if (!(tab == 6 && row == 4)) p_settings_activate(tab, row);
        } else if (cur_cat == 0 && cur_item == 1) {
            cur_theme = sub_sel;
            build_land_bg();
            cfg_save();
        } else if (cur_cat == 0 && cur_item == 2) {
        if (sub_sel == 0) md_set_airplane(!opt_airplane);
        else if (sub_sel == 1) opt_tones = !opt_tones;
        else if (sub_sel == 2) p_profile = (p_profile + 1) % 8;
        else if (sub_sel == 3) p_wallpaper = (p_wallpaper + 1) % 6;
        else if (sub_sel == 4) p_call_line = (p_call_line + 1) % 4;
        else if (sub_sel == 5) cycle_orient_mode();
        cfg_save();
    } else if (cur_cat == 0 && cur_item == 3) {
        if (sub_sel == 0) { cycle_orient_mode(); if (is_portrait) sub_open = 0; }
        else if (sub_sel == 2) start_driver_update();
        else if (sub_sel == 3) {
            if (gs_dialog(g_fbfd, g_fb, (const uint16_t *)0,
                          "AGGIORNARE IL FIRMWARE?", "Fai prima una copia dei dati",
                          "SI, AGGIORNA", "ANNULLA", 0) == 0)
                start_firmware_update();
        }
        else if (sub_sel == 4) do_reboot();
    } else if (cur_cat == 0 && cur_item == 4) {
        if (sub_sel == 0) { ntp_toggle(); cfg_save(); }
        else if (sub_sel == 1) clk_hour = (clk_hour + 1) % 24;
        else if (sub_sel == 2) clk_min = (clk_min + 5) % 60;
        else if (sub_sel == 3) clk_day = (clk_day % 31) + 1;
        else if (sub_sel == 4) clk_mon = (clk_mon % 12) + 1;
    } else if (cur_cat == 0 && cur_item == 0) {
        usb_mass_storage_toggle();
    } else if (cur_cat == 0 && cur_item == 5) {
        if (sub_sel == 0) hw_set_backlight_level(hw_bls_level + 1);
        else if (sub_sel == 2) toggle_battery_percent();
        else if (sub_sel == 4) { opt_key_unlock = !opt_key_unlock; cfg_save(); }
        else if (sub_sel == 5) { opt_screensaver = (opt_screensaver + 1) % SCREENSAVER_CHOICES; cfg_save(); }
        else if (sub_sel == 1) { opt_vibrate = !opt_vibrate; if (opt_vibrate) hw_vibrate_pulse(3); cfg_save(); }
    } else if (cur_cat == 0 && cur_item == 6) {
        if (sub_sel == 0) opt_tones = !opt_tones;
        else if (sub_sel == 1) audio_gpio119_speaker(!audio_spk_on);
        else if (sub_sel == 2) { audio_vol = (audio_vol + 1) % 8; audio_apply_hw_volume(); audio_play_xmb_confirm(); }
        else if (sub_sel == 3) audio_play_boot_chime();
        else if (sub_sel == 4) { opt_ringtone = (opt_ringtone + 1) % RINGTONE_COUNT; ringer_preview(); }
        else if (sub_sel == 5) { p_profile = (p_profile + 1) % 8; if (ringer_profile_vib()) hw_vibrate_pulse(3); }
        else if (sub_sel == 6) {
            /* this profile: ring and/or vibration (1..4), as in the phone settings */
            int m = ring_mode[p_profile & 7];
            ring_mode[p_profile & 7] = (unsigned char)(m >= 4 ? 1 : m + 1);
            if (ringer_profile_vib()) hw_vibrate_pulse(3);
        }
        cfg_save();
    } else if (cur_cat == 0 && cur_item == 8) {
        if (sub_sel == 0) { wifi_set_enabled(!wifi_enabled); }
        else if (sub_sel == 1) { if (!wifi_enabled) wifi_set_enabled(1); wifi_scan(); }
        else if (sub_sel == 2) { remote_ssh_toggle(); }
        else if (sub_sel == 3) { remote_ftp_toggle(); }
        else if (sub_sel == 4) { net_mode = !net_mode; }
        else if (sub_sel == 5) { net_ip_ver = (net_ip_ver + 1) % 3; }
        else if (sub_sel == XMB_NET_APPLY) { net_apply_settings(); }
        else if (sub_sel == XMB_NET_STATIC) { net_static_preset = (net_static_preset + 1) % 3; }
        else if (sub_sel == XMB_NET_HIDDEN) { xmb_open_hidden_wifi(); }
        else if (sub_sel == XMB_NET_SAMBA) { remote_samba_toggle(); }
        else if (sub_sel == XMB_NET_REMOTE) { remote_view_toggle(); }
        else if (sub_sel < XMB_NET_BASE + wifi_saved_cnt) {
            xmb_saved_network = sub_sel - XMB_NET_BASE;
            xmb_saved_action = 0;
        } else {
            int ai = sub_sel - XMB_NET_BASE - wifi_saved_cnt;
            if (ai >= 0 && ai < wifi_ap_cnt) {
                if (wifi_aps[ai].saved >= 0) wifi_connect_saved(wifi_aps[ai].saved);
                else if (wifi_aps[ai].sec == WSEC_OPEN) wifi_add_and_connect(wifi_aps[ai].ssid, WSEC_OPEN, "", 0);
                else xmb_open_wifi_password(ai);
            }
        }
    } else if (cur_cat == 0 && cur_item == 9) {
        /* Impostazioni Bluetooth — 100% nativo in XMB! */
        if (sub_sel == 0) bt_power_set(!bt_enabled);
        else if (sub_sel == 1) bt_toggle_vis();
        else if (sub_sel == 2) { if (!bt_enabled) bt_power_set(1); bt_scan(); }
        else if (sub_sel == 3) bt_volume_step();
        else if (sub_sel >= 4) {
            int di = sub_sel - 4;
            if (di >= 0 && di < bt_dev_cnt) bt_connect_dev(di);
        }
    } else if (cur_cat == 6 && cur_item > 0) {
        xmb_confirm_phone_sub();
    } else if (cur_cat == 0 && cur_item == 11) {
        do_reboot();
    } else if (cur_cat == 1 && file_count > 0 && sub_sel < file_count) {
        /* Official PSP Photo Viewer (/bin/psp_media --photo <file>) with L1/R1 gallery */
        pcm_close();
        long pid = sc1(2, 0);
        if (pid == 0) {
            const char *argv[] = { "/bin/psp_media", "--photo", file_paths[sub_sel], (const char *)0 };
            const char *envp[] = { (const char *)0 };
            sc3(11, (long)argv[0], (long)argv, (long)envp);
            sc1(248, 127);
        }
        if (pid > 0) {
            int st = 0;
            while (sc4(114, pid, (long)&st, 1, 0) != pid) { wdt_disarm_and_kick(); sleep_ms(30); }
        }
        init_gpio_baseline();
    } else if (cur_cat == 2 && file_count > 0 && sub_sel < file_count) {
        /* The track already playing in the background: bring the player back. */
        if (music_bg_pid > 0) {
            const char *b = file_paths[sub_sel];
            for (int i = 0; file_paths[sub_sel][i]; i++) if (file_paths[sub_sel][i] == '/') b = file_paths[sub_sel] + i + 1;
            char up[40]; int k = 0;
            while (b[k] && k < (int)sizeof(up) - 1) { char c = b[k]; if (c >= 'a' && c <= 'z') c -= 32; up[k++] = c; }
            up[k] = 0;
            int same = music_bg_name[0] != 0;
            for (int i = 0; same && music_bg_name[i]; i++) if (up[i] != music_bg_name[i]) same = 0;
            if (same) {
                long pid = music_bg_pid;
                sc1(10, (long)MUSIC_BG_FILE);
                pcm_close();
                xge_stop();
                sc3(37, pid, 10 /* SIGUSR1 */, 0);
                music_wait_player(pid, 1);
                return;
            }
            music_bg_stop();
        }
        /* FFmpeg music player for compressed/lossless codecs and MIDI; retain
         * the initramfs MP3/WAV player as a recovery fallback. */
        sc1(10, (long)MUSIC_BG_FILE);
        pcm_close();
        long pid = sc1(2, 0);
        if (pid == 0) {
            const char *argv[] = { "/system/bin/psp_audio", "--music", file_paths[sub_sel], (const char *)0 };
            const char *envp[] = { "LD_LIBRARY_PATH=/system/lib", (const char *)0 };
            sc3(11, (long)argv[0], (long)argv, (long)envp);
            argv[0] = "/bin/psp_media";
            envp[0] = (const char *)0;
            sc3(11, (long)argv[0], (long)argv, (long)envp);
            sc1(248, 127);
        }
        if (pid > 0) music_wait_player(pid, 0);
        else init_gpio_baseline();
    } else if (cur_cat == 3 && file_count > 0 && sub_sel < file_count) {
        launch_video_file(file_paths[sub_sel]);
    } else if (cur_cat == 4 && cur_item == 2 && file_count > 0 && sub_sel < file_count &&
               sv_is_psp_save(file_paths[sub_sel])) {
        save_info_panel(g_fbfd, g_fb, file_paths[sub_sel]);
    } else if (cur_cat == 4 && file_count > 0 && sub_sel < file_count) {
        launch_game_file(file_paths[sub_sel]);
    } else if (cur_cat == 5) {
        if (cur_item == 0) { sub_open = 0; p_open_browser(); }
        else if (cur_item == 1) {
            net_enable_usb_eth();
            if (!net_usb_eth_on) launch_msg = "USB OCCUPATA DA SHELL E MEMORIE";
        } else if (cur_item == 2) { sub_open = 0; p_open_maps(); }
    }
}

static int submenu_max_items(void) {
    if (cur_cat == 0 && cur_item == 1) return NUM_THEMES;
    if (cur_cat == 0 && cur_item == 12) return XMB_ADVANCED_COUNT;
    if (cur_cat == 0 && cur_item == 2) return 6;
    if (cur_cat == 0 && cur_item == 3) return 5;
    if (cur_cat == 0 && cur_item == 4) return 5;
    if (cur_cat == 0 && cur_item == 5) return 6;
    if (cur_cat == 0 && cur_item == 6) return 7;
    if (cur_cat == 0 && cur_item == 8) return XMB_NET_BASE + wifi_saved_cnt + (wifi_enabled ? wifi_ap_cnt : 0);
    if (cur_cat == 0 && cur_item == 9) return 4 + (bt_enabled ? bt_dev_cnt : 0);
    if (cur_cat == 6 && cur_item > 0) return xmb_max_phone_sub();
    if (cur_cat >= 1 && cur_cat <= 4) return file_count > 0 ? file_count : 1;
    return 1;
}

/* Persistent settings store (/persist/pspphone.cfg, fallback /mnt/internal/pspphone.cfg) */
typedef struct {
    uint32_t magic;
    int32_t theme, wallpaper, orient, vol, bls, tones, vibr, airplane, profile, call_line, net_mode, net_ver, net_preset, battery_percent;
    int32_t chg_pc_limit, chg_cur_code;   /* added 2026-12: charging settings */
    int32_t portrait;                     /* added 2026-12: remember portrait vs XMB landscape */
    int32_t ntp;                          /* added 2026-12: auto NTP time sync (default 1) */
    int32_t key_unlock;                   /* added 2026-12: unlock lockscreen with buttons (default 1) */
    int32_t cpu_xmb, cpu_game, gpu_clk, fps_mode; /* added 2026-12: CPU/GPU clock & FPS counter */
    int32_t screensaver;
    int32_t ppsspp_speed;              /* PPSSPP speed percentage; 0=normal */
    int32_t ppsspp_frameskip;          /* PPSSPP frameskip: 0=automatic, 1-3=manual */
    int32_t ringtone;                  /* incoming call ringtone (ringer.h) */
    int32_t mobile_data;               /* SIM data on/off (modem_ctl.h), default on */
    uint32_t ring_modes;               /* ringer.h ring_mode[], 4 bits per profile */
    int32_t wa_widget;                 /* wa_notify.h: 0 icon only, 1 widgets */
} psp_cfg_t;

static void cfg_save(void) {
    psp_cfg_t c = { 0x50535031u, cur_theme, p_wallpaper, orient_mode, audio_vol, hw_bls_level,
                    opt_tones, opt_vibrate, opt_airplane, p_profile, p_call_line, net_mode, net_ip_ver, net_static_preset, p_bat_pct,
                    chg_pc_limit, chg_cur_code, is_portrait, opt_ntp, opt_key_unlock,
                    opt_cpu_xmb, opt_cpu_game, opt_gpu_clk, opt_fps_mode, opt_screensaver,
                    opt_ppsspp_speed, opt_ppsspp_frameskip, opt_ringtone, md_data_enabled, ring_modes_pack(), opt_wa_widget };
    const char *path = persist_mounted ? "/persist/pspphone.cfg" : "/mnt/internal/pspphone.cfg";
    int fd = (int)sc3(5, (long)path, 1 | 64 | 512, 0644);
    if (fd >= 0) { sc3(4, fd, (long)&c, sizeof(c)); sc1(6, fd); }
    char fps[2] = { (char)('0' + (opt_fps_mode % 3)), '\n' };
    fd = (int)sc3(5, (long)"/tmp/pspphone-fps-mode", 1 | 64 | 512, 0644);
    if (fd >= 0) { sc3(4, fd, (long)fps, sizeof(fps)); sc1(6, fd); }
}

static void cfg_load(void) {
    psp_cfg_t c;
    int fd = (int)sc3(5, (long)"/persist/pspphone.cfg", 0, 0);
    if (fd < 0) fd = (int)sc3(5, (long)"/mnt/internal/pspphone.cfg", 0, 0);
    if (fd < 0) return;
    long n = sc3(3, fd, (long)&c, sizeof(c));
    sc1(6, fd);
    const long n_bat = (long)__builtin_offsetof(psp_cfg_t, chg_pc_limit);
    const long n_chg = (long)__builtin_offsetof(psp_cfg_t, portrait);
    const long n_por = (long)__builtin_offsetof(psp_cfg_t, ntp);
    const long n_ntp = (long)__builtin_offsetof(psp_cfg_t, key_unlock);
    const long n_key = (long)__builtin_offsetof(psp_cfg_t, cpu_xmb);
    if (n >= (long)__builtin_offsetof(psp_cfg_t, battery_percent) && c.magic == 0x50535031u) {
        if (n >= n_bat) p_bat_pct = !!c.battery_percent;
        if (n >= n_chg) {
            if (c.chg_pc_limit >= 0 && c.chg_pc_limit < 3) chg_pc_limit = c.chg_pc_limit;
            if (c.chg_cur_code >= 0 && c.chg_cur_code < CHG_CUR_STEPS) chg_cur_code = c.chg_cur_code;
            chg_reapply = 1;
        }
        if (n >= n_por) is_portrait = c.portrait ? 1 : 0;
        if (n >= n_ntp) opt_ntp = c.ntp ? 1 : 0;
        if (n >= n_key) opt_key_unlock = c.key_unlock ? 1 : 0;
        if (n >= (long)__builtin_offsetof(psp_cfg_t, screensaver)) {
            if (c.cpu_xmb >= 0 && c.cpu_xmb < CPU_CLK_STEPS) opt_cpu_xmb = c.cpu_xmb;
            if (c.cpu_game >= 0 && c.cpu_game < CPU_CLK_STEPS) opt_cpu_game = c.cpu_game;
            if (c.gpu_clk >= 0 && c.gpu_clk < GPU_CLK_STEPS) opt_gpu_clk = c.gpu_clk;
            if (c.fps_mode >= 0 && c.fps_mode < 3) opt_fps_mode = c.fps_mode;
        }
        if (n >= (long)__builtin_offsetof(psp_cfg_t, screensaver) + (long)sizeof(c.screensaver) &&
            c.screensaver >= 0 && c.screensaver < SCREENSAVER_CHOICES)
            opt_screensaver = c.screensaver;
        if (n >= (long)__builtin_offsetof(psp_cfg_t, ppsspp_speed) + (long)sizeof(c.ppsspp_speed) &&
            c.ppsspp_speed >= 0 && c.ppsspp_speed < PPSSPP_SPEED_STEPS)
            opt_ppsspp_speed = c.ppsspp_speed;
        if (n >= (long)__builtin_offsetof(psp_cfg_t, ppsspp_frameskip) + (long)sizeof(c.ppsspp_frameskip) &&
            c.ppsspp_frameskip >= 0 && c.ppsspp_frameskip < PPSSPP_FRAMESKIP_STEPS)
            opt_ppsspp_frameskip = c.ppsspp_frameskip;
        if (n >= (long)__builtin_offsetof(psp_cfg_t, ringtone) + (long)sizeof(c.ringtone) &&
            c.ringtone >= 0 && c.ringtone < RINGTONE_COUNT)
            opt_ringtone = c.ringtone;
        if (n >= (long)__builtin_offsetof(psp_cfg_t, mobile_data) + (long)sizeof(c.mobile_data))
            md_data_enabled = c.mobile_data ? 1 : 0;
        if (n >= (long)__builtin_offsetof(psp_cfg_t, ring_modes) + (long)sizeof(c.ring_modes))
            for (int i = 0; i < 8; i++) {
                unsigned m = (c.ring_modes >> (i * 4)) & 15u;
                ring_mode[i] = (unsigned char)(m <= 4 ? m : 0);
            }
        if (n >= (long)__builtin_offsetof(psp_cfg_t, wa_widget) + (long)sizeof(c.wa_widget))
            opt_wa_widget = c.wa_widget ? 1 : 0;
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
    gs_write_ppsspp_speed_mode();
    gs_write_ppsspp_frameskip_mode();
}

enum display_mode { DISPLAY_ACTIVE, DISPLAY_OFF, DISPLAY_LOCK };
static enum display_mode display_mode;
static unsigned last_activity;

static unsigned now_ms(void) {
    long ts[2] = {0, 0};
    sc3(263, 1, (long)ts, 0); /* ARM clock_gettime(CLOCK_MONOTONIC) */
    return (unsigned)ts[0] * 1000u + ts[1] / 1000000;
}

/* FAN5405 in host mode: if nobody writes TMR_RST for 32 s the chip reloads its
 * defaults (OREG 3.54 V, input limit 100 mA) and stops charging at ~3.55 V.
 * Android's charging_hw_init() rewrites the full setup every battery cycle
 * (~10 s). Values from the stock register dump taken while charging
 * (drivers/live-root/dmesg.txt): 00=50 01=78 02=aa 04=8a 05=03 06=77.
 * 0x06 (safety limits) must be the first write after a reset, and bit 7 of
 * 0x04 is RESET, so it is written as 0x0a, like fan5405_config_interface(). */
static unsigned fan5405_last_setup;
/* Stock charging_hw_init(): GPIO19 (GPIO_SWCHARGER_EN_PIN = 19|0x80000000,
 * mode 0, output 0) enables the FAN5405; the custom firmware never drove it.
 * GPIO block 0x10005000: mode 0x630 bits 14:12, DIR set 0x014, DOUT clr 0x418. */
static void fan5405_enable_pin(void) {
    if (!gpio_base) return;
    volatile uint32_t *g = (volatile uint32_t *)gpio_base;
    g[0x630 / 4] = g[0x630 / 4] & ~(7u << 12);
    g[0x418 / 4] = 1u << 3;   /* DOUT = 0 */
    g[0x014 / 4] = 1u << 3;   /* DIR = out */
}
static void fan5405_disable_pin(void) {
    if (!gpio_base) return;
    volatile uint32_t *g = (volatile uint32_t *)gpio_base;
    g[0x630 / 4] = g[0x630 / 4] & ~(7u << 12);
    g[0x414 / 4] = 1u << 3;   /* GPIO19 high: hardware charger-enable off */
    g[0x014 / 4] = 1u << 3;   /* DIR = out */
}

/* A PC that enumerated the gadget limits us to USB 500 mA, as stock
 * (USB_CHARGER_CURRENT 500 mA: CON1 0x78, CON4 code 0). Anything else is a
 * wall charger: stock AC profile, input limit off (CON1 bits 7:6 = 11) and
 * AC_CHARGER_CURRENT 650 mA (CON4 0x1A). */
static int usb_host_configured(void) {
    char udc[64], path[112], state[16];
    find_first_udc(udc, sizeof(udc));
    if (!udc[0]) return 0;
    str_cat_path(path, sizeof(path), "/sys/class/udc", udc);
    int e = 0; while (path[e]) e++;
    const char suffix[] = "/state";
    for (unsigned i = 0; i < sizeof(suffix) && e + i < sizeof(path); i++) path[e + i] = suffix[i];
    int fd = (int)sc3(5, (long)path, 0, 0);
    if (fd < 0) return 0;
    long n = sc3(3, fd, (long)state, sizeof(state) - 1);
    sc1(6, fd);
    return n > 0 && state[0] == 'c';
}

static void fan5405_keep_charging(unsigned now);

static void fan5405_keep_charging(unsigned now) {
    static unsigned last_measure;
    static int last_full_latch = -1;
    if (!last_measure || now - last_measure >= 3000) { last_measure = now ? now : 1; charge_measure(); }
    /* FAN5405 status 2 means charge complete. The battery gauge is rounded,
     * so keep charging inhibited after 100% until it has fallen to 96%; this
     * prevents repeated start/stop cycles around the displayed 100% value. */
    if (chg_full_latch) {
        if (hw_bat_pct >= 0 && hw_bat_pct <= 96) chg_full_latch = 0;
    } else if (chg_state == 2 || hw_bat_pct >= 100) {
        chg_full_latch = 1;
    }
    if (last_full_latch != chg_full_latch) { last_full_latch = chg_full_latch; chg_reapply = 1; }
    int pc = usb_host_configured();
    if (pc != chg_last_pc) chg_reapply = 1;      /* plugged into PC <-> wall charger */
    if (!chg_reapply && fan5405_last_setup && now - fan5405_last_setup < 10000) return;
    chg_reapply = 0;
    chg_last_pc = pc;
    fan5405_last_setup = now ? now : 1;
    int temperature = chg_meas_temp;
    int inhibit = chg_full_latch || (temperature != 255 && (temperature < 0 || temperature > 45));
    /* Stop at both control points: FAN5405 CE# and the board's active-low
     * GPIO19 enable. This prevents a charger re-init from restarting current
     * after the displayed gauge has reached 100%. */
    if (inhibit) fan5405_disable_pin();
    else fan5405_enable_pin();
    /* GPIO19 remains a hardware stop even if the I2C controller could not be
     * mapped. Never skip the 100% cutoff just because register programming
     * is unavailable; leave the last FAN5405 configuration untouched. */
    if (!i2c1_mmio) { chg_reapply = 1; return; }
    /* Input limit: from a PC as chosen in IMPOSTAZIONI > BATTERIA > RICARICA
     * (default 800 mA; the FAN5405 lowers the current by itself if the port
     * voltage sags, VSP = CON5). Wall charger: no input limit. */
    uint8_t con1 = 0x38;                         /* VLOWV 3.7 V, TE=1 */
    int lim = pc ? chg_pc_limit_ma[chg_pc_limit % 3] : 0;
    con1 |= lim == 500 ? 0x40 : (lim == 800 ? 0x80 : 0xC0);
    if (inhibit) con1 |= 0x04; /* CE# stops charge at 100% / unsafe temp */
    int code = chg_cur_code;
    if (code < 0 || code >= CHG_CUR_STEPS) code = 0;
    chg_hot_limited = temperature != 255 && temperature > 40 && code > 0;
    if (chg_hot_limited) code = 0;               /* warm battery: back to 550 mA */
    const uint8_t setup[6][2] = {
        { 0x06, 0x77 },              /* ISAFE 1250 mA, VSAFE 4.34 V (stock binary) */
        { 0x00, 0xC0 },              /* TMR_RST + EN_STAT */
        { 0x01, con1 },
        { 0x02, 0xAA },              /* OREG 4.34 V */
        { 0x05, 0x03 },
        { 0x04, (uint8_t)(0x0A | (code << 4)) },  /* IOCHARGE, ITERM code 2, RESET clear */
    };
    fan5405_setup_result = 0;
    for (int i = 0; i < 6; i++) {
        int r = mtk_i2c_pio_write(i2c1_mmio, 0x6A, setup[i], 2);
        if (r < 0) fan5405_setup_result = r;
    }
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

static void sec_lock_now(void);
static void set_display(enum display_mode mode, unsigned now) {
    if (mode != DISPLAY_ACTIVE && !md_in_call && !md_ringing) sec_lock_now();
    display_mode = mode;
    last_activity = now;
    if (mode == DISPLAY_ACTIVE) hw_set_backlight_level(hw_bls_level);
    else hw_set_backlight_duty(mode == DISPLAY_OFF ? 0 : 100);
}

static void restore_display_after_game(void) {
    fb_take_display(g_fbfd);
    set_display(DISPLAY_ACTIVE, now_ms());
}

static void draw_locked(int fd, uint16_t *fb, unsigned now) {
    for (int i = 0; i < PW*PH; i++) frame_buf[i] = 0;
    if (display_mode == DISPLAY_LOCK) {
        int w = is_portrait ? PW : LW, h = is_portrait ? PH : LH;
        int y = h / 3 + (int)((now / 4000) % 4) * 18;
        draw_clock(frame_buf, w / 2 - 140, y, 4);
        /* Battery & charging status line */
        char bstr[40];
        char *o = bstr, *e = bstr + sizeof(bstr) - 1;
        uint8_t cr = 175, cg = 195, cb = 215;
        if (chg_state == 1 && !chg_full_latch) {
            o = chg_put(o, e, "IN CARICA");
            cr = 90; cg = 235; cb = 130;
        } else if (chg_state == 2 || chg_full_latch) {
            o = chg_put(o, e, "BATTERIA CARICA");
            cr = 100; cg = 225; cb = 240;
        } else if (hw_bat_pct >= 0 && hw_bat_pct <= 15) {
            o = chg_put(o, e, "BATTERIA SCARICA");
            cr = 255; cg = 100; cb = 85;
        } else {
            o = chg_put(o, e, "BATTERIA");
        }
        if (hw_bat_pct >= 0) {
            o = chg_put(o, e, " ");
            o = chg_put_int(o, e, hw_bat_pct);
            o = chg_put(o, e, "%");
        }
        *o = 0;
        int blen = (int)(o - bstr);
        draw_text(frame_buf, w / 2 - blen * 6, y + 66, bstr, 2, cr, cg, cb, 240);
        draw_text(frame_buf, w / 2 - (opt_key_unlock ? 198 : 114), y + 102,
                  opt_key_unlock ? "TOCCA O PREMI TASTO PER SBLOCCARE" : "TOCCA PER SBLOCCARE",
                  2, 180, 200, 225, 220);
    }
    blit_fb(fd, fb);
}

#include "kpoc.h"

static void play_psp_coldboot_splash(int fd, uint16_t *fb, int boot_portrait) {
    if (!fb) return;
    int saved = is_portrait;
    is_portrait = boot_portrait ? 1 : 0;
    int w = is_portrait ? PW : LW;
    int h = is_portrait ? PH : LH;
    audio_play_boot_chime();
    for (int f = 0; f < 42; f++) {
        int lum = f < 10 ? (150 + (f * 105) / 10) : (f > 32 ? (255 - ((f - 32) * 255) / 10) : 255);
        if (lum < 0) lum = 0;
        if (lum > 255) lum = 255;
        uint16_t bg_c = rgb565(lum, lum, lum);
        uint32_t bg32 = ((uint32_t)bg_c << 16) | bg_c;
        uint32_t *d32 = (uint32_t *)frame_buf;
        for (int i = 0; i < (PW * PH) / 2; i++) d32[i] = bg32;
        int txt_a = f < 8 ? (f * 255) / 8 : (f > 32 ? ((42 - f) * 255) / 10 : 255);
        if (txt_a > 0) {
            const char *title = "PSP PHONE";
            const char *subtitle = "PLAYSTATION OS";
            int title_scale = 5, subtitle_scale = 2, gap = 16;
            int top = (h - (7 * (title_scale + subtitle_scale) + gap)) / 2;
            draw_text(frame_buf, centered_text_x(w, title, title_scale), top,
                      title, title_scale, 24, 32, 48, txt_a);
            draw_text(frame_buf, centered_text_x(w, subtitle, subtitle_scale),
                      top + 7 * title_scale + gap, subtitle, subtitle_scale, 70, 95, 130, txt_a);
        }
        blit_fb(fd, fb);
        for (int s = 0; s < 3; s++) { mt6592_audio_pump(); sleep_ms(10); }
    }
    is_portrait = saved;
}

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

    init_select_gpio();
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
    mt6592_audio_init(mfd);
    mt6592_hw_init(mfd);
    mt6592_clk_init(mfd);
    mount_persist();
    hw_poll_battery();
    if (kpoc) {
        usb_gadget_start(); /* serial debug shell also while charging with the phone off */
        kpoc_run(fd, fb);   /* never returns: reboot or power off */
    }
    mount_storage();
    recover_driver_update();
    cfg_load();
    sec_load();
    mt6592_set_cpu_clk(opt_cpu_xmb);
    mt6592_set_gpu_clk(opt_gpu_clk);
    int boot_portrait = is_portrait;
    {
        int ax = 0, ay = 0;
        if (mpu6050_read_accel(&ax, &ay) == 0) {
            int aax = ax < 0 ? -ax : ax, aay = ay < 0 ? -ay : ay;
            if (aay > aax + 2000) boot_portrait = 1;
            else if (aax > aay + 2000) boot_portrait = 0;
            if (orient_mode == 1) is_portrait = boot_portrait;
        }
    }
    if (sec_locked) {
        sec_return_screen = p_screen;
        sec_return_portrait = is_portrait;
        sec_lock_entry();
        is_portrait = 1;
    }
    set_display(DISPLAY_ACTIVE, now_ms());
    play_psp_coldboot_splash(fd, fb, boot_portrait);
    /* First frame immediately in the saved/sensed orientation (no portrait flash in XMB!). */
    if (is_portrait) render_psp_phone_portrait(fd, fb, 0);
    else render_xmb_landscape(fd, fb, 0);
    usb_gadget_start(); /* serial debug shell from boot; disks only in USB mode */
    wifi_autoload(now_ms());
    wifi_init();
    remote_init();
    bt_init();
    p_load_calls_and_sms();
    p_sms_new_load();
    wa_notify_read(0);
    p_import_android();
    spam_load();

    int tick = 0, sec_div = 0, prev_touch = 0, prev_chg_plug = 0, prev_portrait = is_portrait;
    for (;;) {
        if (is_portrait != prev_portrait) { prev_portrait = is_portrait; cfg_save(); }
        mt6592_audio_pump();
        hw_vibrate_tick();
        ringer_tick(now_ms());
        if ((tick & 3) == 0) {
            wifi_poll(now_ms());
            hw_gps_poll();
            if (md_ringing || md_in_call || md_init_step < 23) md_poll(now_ms());
        }
        if ((tick & 31) == 0) {
            wdt_disarm_and_kick();
            fan5405_keep_charging(now_ms());
            sd_hotplug_poll();
            wifi_autoload_poll(now_ms());
            ntp_poll(now_ms());
            remote_poll();
            poll_firmware_update();
            md_poll(now_ms());
            sec_poll(now_ms());
            bt_poll();
            br_poll(now_ms());
            if (md_missed_event) {
                md_missed_event = 0;
                p_log_call_missed(md_last_missed_num);
            }
            {
                /* USB debug test hook: /tmp/invia-sms = "NUMBER TEXT" sends one SMS. */
                static unsigned next_sms_test;
                unsigned tnow = now_ms();
                if ((int)(tnow - next_sms_test) >= 0) {
                    next_sms_test = tnow + 2000u;
                    int tfd = (int)sc3(5, (long)"/tmp/invia-sms", 0, 0);
                    if (tfd >= 0) {
                        char buf[200];
                        long tn = sc3(3, tfd, (long)buf, sizeof(buf) - 1);
                        sc1(6, tfd);
                        sc1(10, (long)"/tmp/invia-sms");
                        if (tn > 0) {
                            buf[tn] = 0;
                            while (tn > 0 && (buf[tn - 1] == '\n' || buf[tn - 1] == '\r')) buf[--tn] = 0;
                            int sp = 0;
                            while (buf[sp] && buf[sp] != ' ') sp++;
                            if (buf[sp] == ' ') {
                                buf[sp] = 0;
                                p_strcpy(p_compose_num, buf, sizeof(p_compose_num));
                                p_strcpy(p_compose_name, buf, sizeof(p_compose_name));
                                p_strcpy(p_compose_txt, buf + sp + 1, sizeof(p_compose_txt));
                                p_compose_len = p_strlen(p_compose_txt);
                                p_send_composed_sms();
                                md_at_log("SMS TEST");
                                md_at_log_until = now_ms() + 120000u;   /* CMGS reply and the +CMT that follows */
                            }
                        }
                    }
                }
            }
            {
                /* USB debug test hook: /tmp/invia-ussd = "*122#"; the answer goes to /tmp/md-ussd.txt */
                static unsigned next_ussd_test;
                static int ussd_logging;
                unsigned tnow = now_ms();
                if ((int)(tnow - next_ussd_test) >= 0) {
                    next_ussd_test = tnow + 2000u;
                    int tfd = (int)sc3(5, (long)"/tmp/invia-ussd", 0, 0);
                    if (tfd >= 0) {
                        char buf[40];
                        long tn = sc3(3, tfd, (long)buf, sizeof(buf) - 1);
                        sc1(6, tfd);
                        sc1(10, (long)"/tmp/invia-ussd");
                        if (tn > 0) {
                            buf[tn] = 0;
                            while (tn > 0 && (buf[tn - 1] == '\n' || buf[tn - 1] == '\r')) buf[--tn] = 0;
                            ussd_logging = md_ussd_send(buf);
                            write_file_str("/tmp/md-ussd.txt", ussd_logging ? "INVIATO\n" : "NON INVIATO\n");
                            if (ussd_logging) md_ussd_event = 1;
                        }
                    }
                /* /tmp/invia-at = one AT command; replies for 8 s in /tmp/md-at.log */
                tfd = (int)sc3(5, (long)"/tmp/invia-at", 0, 0);
                if (tfd >= 0) {
                    char buf[100];
                    long tn = sc3(3, tfd, (long)buf, sizeof(buf) - 1);
                    sc1(6, tfd);
                    sc1(10, (long)"/tmp/invia-at");
                    if (tn > 0) {
                        buf[tn] = 0;
                        while (tn > 0 && (buf[tn - 1] == '\n' || buf[tn - 1] == '\r')) buf[--tn] = 0;
                        md_at_log(buf[0] ? buf : "(vuoto)");
                        md_at_log_until = now_ms() + 8000u;
                        md_send_at(buf);
                    }
                }
                /* /tmp/avvia-app = path of a game or app to launch (USB tests) */
                tfd = (int)sc3(5, (long)"/tmp/avvia-app", 0, 0);
                if (tfd >= 0) {
                    static char apath[128];
                    long tn = sc3(3, tfd, (long)apath, sizeof(apath) - 1);
                    sc1(6, tfd);
                    sc1(10, (long)"/tmp/avvia-app");
                    if (tn > 0) {
                        apath[tn] = 0;
                        while (tn > 0 && (apath[tn - 1] == '\n' || apath[tn - 1] == '\r')) apath[--tn] = 0;
                        if (is_video_file(apath)) launch_video_file(apath);
                        else launch_game_file(apath);
                    }
                }
                }
                if (md_ussd_event) {
                    ussd_popup();
                    ussd_logging = 0;
                }
            }
            wa_notify_poll(now_ms(), !md_in_call && !md_ringing);
            if (wa_notify_event) {
                /* new WhatsApp message found by the background check */
                wa_notify_event = 0;
                if (!md_in_call && ringer_profile_ring() && audio_ok) {
                    au_ctl_write("Speaker Playback Switch", audio_spk_on);
                    snd_freq1 = 1568; snd_freq2 = 2093;
                    snd_samples_left = UI_RATE / 5;
                    snd_amp = 8000;
                }
                if (ringer_profile_vib() && pwrap_mmio) {
                    pmic_wrap_write(pwrap_mmio, 0x0542, 0x8000);
                    hw_vibr_ticks = 15;
                }
            }
            if (md_sms_rx_event) {
                md_sms_rx_event = 0;
                p_sms_received(md_sms_rx_num, md_sms_rx_text);
                set_display(DISPLAY_ACTIVE, now_ms());
                if (!md_in_call && ringer_profile_ring() && audio_ok) {
                    /* two short notes, also with key tones off */
                    au_ctl_write("Speaker Playback Switch", audio_spk_on);
                    snd_freq1 = 1318; snd_freq2 = 1760;
                    snd_samples_left = UI_RATE / 4;
                    snd_amp = 9000;
                }
                if (ringer_profile_vib() && pwrap_mmio) {
                    pmic_wrap_write(pwrap_mmio, 0x0542, 0x8000);
                    hw_vibr_ticks = 25;
                }
            }
            if (md_external_call_event) {
                /* call found by +CLCC (not started from this UI) */
                md_external_call_event = 0;
                const char *cname = p_contact_find_by_num(md_call_number);
                p_strcpy(p_call_name, cname[0] ? cname : "CHIAMATA", sizeof(p_call_name));
                p_strcpy(p_call_num, md_call_number, sizeof(p_call_num));
                set_display(DISPLAY_ACTIVE, now_ms());
                is_portrait = 1;
                p_screen = PS_CALLING;
            }
            if (gs_susp_enter) {
                /* call answered during a game: the normal in-call screen */
                gs_susp_enter = 0;
                const char *cname = p_contact_find_by_num(md_call_number);
                p_strcpy(p_call_name, cname[0] ? cname : "CHIAMATA", sizeof(p_call_name));
                p_strcpy(p_call_num, md_call_number, sizeof(p_call_num));
                set_display(DISPLAY_ACTIVE, now_ms());
                is_portrait = 1;
                p_screen = PS_CALLING;
            }
            if (gs_susp_pid > 0 && !md_in_call && !md_ringing &&
                (!md_call_end_ms || now_ms() - md_call_end_ms > 3000u)) {
                /* call over: back to the frozen game (asks to continue) */
                md_call_end_msg[0] = 0;
                md_call_end_ms = 0;
                p_screen = PS_HOME;
                gs_resume_suspended(g_fbfd, g_fb);
            }
            if (p_screen == PS_CALLING && !md_in_call &&
                (!md_call_end_ms || now_ms() - md_call_end_ms > 3000u)) {
                /* call over: leave the reason on screen for 3 s, then home */
                md_call_end_msg[0] = 0;
                md_call_end_ms = 0;
                p_screen = PS_HOME;
            }
            if (md_ringing && !md_call_answered && p_screen != PS_INCOMING) {
                set_display(DISPLAY_ACTIVE, now_ms());
                p_open_incoming_call();
            } else if (p_screen == PS_INCOMING && md_ringing && md_caller_id[0] &&
                       !(md_starts(p_call_num, md_caller_id) && md_starts(md_caller_id, p_call_num))) {
                /* +CLIP arrived after RING: show (and log) the real number */
                const char *cname = p_contact_find_by_num(md_caller_id);
                p_strcpy(p_call_num, md_caller_id, sizeof(p_call_num));
                p_strcpy(p_call_name, cname[0] ? cname : "CHIAMATA IN ARRIVO", sizeof(p_call_name));
            } else if (p_screen == PS_INCOMING && !md_ringing && !md_in_call) {
                is_portrait = p_inc_prev_portrait;
                p_screen = p_inc_prev_scr;
            }
            spam_tick();
            sec_enforce();
            if (md_pin_pending_sim >= 0) {
                int s = md_pin_pending_sim;
                md_pin_pending_sim = -1;
                is_portrait = 1;
                if (sec_locked) {
                    sec_sim_unlock_active = 1;
                    sec_sim_unlock_slot = s;
                }
                p_open_sim_pin(s);
            }
            fan5405_poll_charger();
            hw_poll_battery();
            /* Stock shuts down at 0 % (SYSTEM_OFF_VOLTAGE 3400 mV) instead of
             * letting the PMIC cut power: about 10 s below 3.4 V while not
             * charging -> sync and power off cleanly. */
            static int low_bat_polls;
            if (chg_state != 1 && battery_sample_mv > 2800 && battery_sample_mv < 3400) low_bat_polls++;
            else low_bat_polls = 0;
            if (low_bat_polls >= 20) {
                set_display(DISPLAY_ACTIVE, now_ms());
                kpoc_draw(fd, fb, now_ms(), "BATTERIA SCARICA");
                sc1(36, 0); /* sync */
                sleep_ms(3000);
                kpoc_power_off();
            }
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
            if (cur_theme == THEME_MONTHLY && theme_monthly_update(clk_mon)) build_land_bg();
            if (++clk_sec >= 60) {
                clk_sec = 0;
                if (++clk_min >= 60) { clk_min = 0; clk_hour = (clk_hour + 1) % 24; }
            }
        }

        /* Touch handling */
        int tx = 0, ty = 0;
        int physical_touching = ft5336_read(&tx, &ty);
        /* A PC browser can tap the mirrored display. The remote service writes
         * normalized framebuffer coordinates into this shared state. Its
         * sequence counter preserves quick mouse taps between UI poll frames. */
        int remote_tx = 0, remote_ty = 0;
        int remote_touching = remote_view_touch_read(&remote_tx, &remote_ty);
        if (!physical_touching && remote_touching) { tx = remote_tx; ty = remote_ty; }
        int touching = physical_touching || remote_touching;
        int touch_edge = remote_touching || (physical_touching && !prev_touch);
        unsigned now = now_ms();
        int power = power_pressed();
        int consume_input = display_mode != DISPLAY_ACTIVE || power;
        if (power) {
            set_display(display_mode == DISPLAY_OFF ? DISPLAY_ACTIVE : DISPLAY_OFF, now);
        } else if (touch_edge && display_mode == DISPLAY_LOCK) {
            set_display(DISPLAY_ACTIVE, now);
        } else if (touch_edge && display_mode == DISPLAY_OFF) {
            set_display(DISPLAY_ACTIVE, now);
        }
        if (!consume_input && touching) last_activity = now;
        int panel_available = !consume_input && !sec_locked && is_portrait &&
                              p_screen != PS_INCOMING && p_screen != PS_CALLING;
        int panel_touch = quick_poll(panel_available, physical_touching, prev_touch, tx, ty);
        if (panel_available && remote_touching && !physical_touching && quick_height) {
            quick_tap(remote_tx, remote_ty);
            panel_touch = 1;
        }
        if (!panel_touch && !consume_input && !sec_locked && is_portrait && p_screen == PS_MAPS) {
            p_maps_touch(touching, touch_edge, tx, ty);
            if (!physical_touching && remote_touching) p_maps_touch(0, 0, tx, ty);
        }
        if (!panel_touch && !consume_input && !sec_locked && p_screen == PS_BROWSER)
            br_web_touch_poll(physical_touching, tx, ty);
        if (!panel_touch && !consume_input && touch_edge) {
            int lx = ty, ly = (PW - 1) - tx;
            if (sec_locked && sec_call_screen()) {
                p_handle_touch(tx, ty);
                sec_enforce();
            } else if (sec_locked) {
                if (sec_sim_unlock_active && p_screen == PS_SIM_PIN) p_sim_pin_touch(tx, ty);
                else sec_lock_touch(tx, ty);
            } else if (is_portrait) {
                p_handle_touch(tx, ty);
            } else if (p_screen == PS_BROWSER) {
                p_browser_touch(lx, ly);
            } else if (sub_open && cur_cat == 0 && cur_item == 8) {
                int x = ty, y = PW - 1 - tx;
                if (xmb_wifi_edit) xmb_wifi_password_touch(x, y, 610, 96);
                else if (xmb_ipcfg_edit) xmb_ipcfg_touch(x, y);
                else if (x >= 634 && x < LW - 24) {
                    if (xmb_saved_network >= 0) {
                        if (y >= 228 && y < 404) {
                            xmb_saved_action = (y - 228) / 44;
                            xmb_edit_saved_wifi();
                        }
                    } else if (y >= 168 && y < 168 + 7 * 38) {
                        int start = sub_sel >= 7 ? sub_sel - 6 : 0;
                        int row = start + (y - 168) / 38;
                        if (row < XMB_NET_BASE + wifi_saved_cnt + (wifi_enabled ? wifi_ap_cnt : 0)) {
                            sub_sel = row;
                            handle_submenu_confirm();
                        }
                    }
                } else {
                    xmb_saved_network = -1;
                    sub_open = 0;
                }
            } else if (sub_open) {
                if (lx >= 620) {
                    xmb_wifi_edit = 0;
                    if (cur_cat == 6 && cur_item == 5 && xmb_sms_touch(lx, ly)) {
                        /* Messaggi: list, message, reply keyboard */
                    } else if (cur_cat == 6 && cur_item == 1 && xmb_pb_touch(lx, ly)) {
                        /* Rubrica: search bar, keyboard and filtered list */
                    } else if (cur_cat >= 1 && cur_cat <= 4 && file_count > 0) {
                        int list_top = 210, rows = 7;
                        if (cur_cat == 4 && sub_sel >= 0 && sub_sel < file_count) {
                            pgm_load_game_meta(file_paths[sub_sel]);
                            if (pgm_has_icon) { list_top = 338; rows = 5; }
                        }
                        if (cur_cat == 4 && ly >= 196 && ly < 326 && file_count > 0) {
                            handle_submenu_confirm(); /* tap the large game preview */
                        } else if (ly >= list_top - 8 && ly < list_top + rows * 48) {
                            int start = sub_sel >= rows ? sub_sel - rows + 1 : 0;
                            int row = (ly - list_top + 24) / 48;
                            int index = start + row;
                            if (index >= 0 && index < file_count) {
                                sub_sel = index;
                                handle_submenu_confirm();
                            }
                        }
                    } else {
                        int first = 174, step = 52;
                        if (cur_cat == 0) {
                            if (cur_item == 1) { first = 174; step = 58; }
                            else if (cur_item == 2) { first = 178; step = 62; }
                            else if (cur_item == 3) { first = 166; step = 54; }
                            else if (cur_item == 4) { first = 180; step = 62; }
                            else if (cur_item == 5) { first = 178; step = 43; }
                            else if (cur_item == 6) { first = 180; step = 64; }
                            else if (cur_item == 8) { first = 168; step = 38; }
                            else if (cur_item == 9) { first = 172; step = 42; }
                            else if (cur_item == 12) { first = 171; step = 55; }
                            else first = 188;
                        } else if (cur_cat == 6) {
                            if (cur_item == 1 || cur_item == 2) { first = 170; step = 44; }
                            else { first = 174; step = 52; }
                        }
                        int count = submenu_max_items();
                        int start = sub_sel >= 7 ? sub_sel - 6 : 0;
                        int index = start + (ly - first + step / 2) / step;
                        if (ly >= first - 8 && index >= 0 && index < count) {
                            sub_sel = index;
                            if (cur_cat == 6 && cur_item > 0) xmb_confirm_phone_sub();
                            else handle_submenu_confirm();
                        }
                    }
                } else {
                    xmb_saved_network = -1;
                    format_armed_at = 0;
                    sub_open = 0;
                }
            } else {
                if (wa_xmb_widget_on() && lx >= WA_XW_X && lx < WA_XW_X + WA_XW_W &&
                    ly >= WA_XW_Y && ly < WA_XW_Y + WA_XW_H) {
                    audio_play_xmb_confirm();
                    wa_open();
                } else if (md_in_call && ly < 76 && lx >= 636 && lx <= 780) {
                    md_hangup(); audio_play_xmb_back();
                } else if (md_in_call && ly < 76 && lx >= 420 && lx <= 780) {
                    is_portrait = 1; p_screen = PS_CALLING; sub_open = 0; audio_play_xmb_confirm();
                } else if (ly >= 96 && ly < 270) {
                    int best = cur_cat, dist = 10000;
                    int anchor = 390;
                    for (int i = 0; i < NUM_CATS; i++) {
                        int cx = anchor + ((i * 256 - anim_cat_x) * 168) / 256;
                        int d = cx > lx ? cx - lx : lx - cx;
                        if (d < dist) { dist = d; best = i; }
                    }
                    if (best != cur_cat) { cur_cat = best; cur_item = 0; anim_item_y = 0; }
                    else if (cur_cat == 6 && cur_item == 0) {
                        is_portrait = 1; p_screen = PS_HOME; sub_open = 0;
                    }
                    audio_play_xmb_confirm();
                } else if (ly >= 270 && ly < LH - 72) {
                    int item = (ly - 330 + (anim_item_y * 72) / 256 + 36) / 72;
                    if (item < 0) item = 0;
                    if (item >= cats[cur_cat].count) item = cats[cur_cat].count - 1;
                    cur_item = item;
                    if (cur_cat == 6 && cur_item == 0) {
                        is_portrait = 1; p_screen = PS_HOME; sub_open = 0;
                    } else {
                        if (cur_cat >= 1 && cur_cat <= 4) load_psp_files_for_selection(cur_cat, cur_item);
                        sub_open = 1; sub_sel = 0; xmb_sms_view = 0; xmb_sms_kbd = 0; xmb_pb_kbd = 0; xmb_ipcfg_edit = 0;
                    }
                    audio_play_xmb_confirm();
                } else {
                    if (cur_cat == 1 && cur_item == 2) hw_launch_camera();
                    else if (cur_cat == 5 && cur_item == 0) { sub_open = 0; p_open_browser(); }
                    else if (cur_cat == 5 && cur_item == 2) { sub_open = 0; p_open_maps(); }
                    else if (cur_cat >= 1 && cur_cat <= 4) {
                        load_psp_files_for_selection(cur_cat, cur_item); sub_open = 1; sub_sel = 0; xmb_sms_view = 0; xmb_sms_kbd = 0; xmb_pb_kbd = 0; xmb_ipcfg_edit = 0;
                    } else { sub_open = 1; sub_sel = 0; xmb_sms_view = 0; xmb_sms_kbd = 0; xmb_pb_kbd = 0; xmb_ipcfg_edit = 0; }
                    audio_play_xmb_confirm();
                }
            }
        }
        prev_touch = physical_touching;

        /* MPU6050 auto-rotate ONLY when explicitly enabled (orient_mode == 1) */
        if ((tick & 7) == 0 && orient_mode == 1 && !xmb_wifi_edit && p_screen != PS_BROWSER && p_screen != PS_MAPS && !quick_height) {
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
                uint8_t v = remote_view_key_down(p) ? (uint8_t)!idle_gpio[p] : (uint8_t)gpio_read_raw(p);
                if (v != prev_gpio[p]) {
                    if (v != idle_gpio[p]) hit_pin = p;
                    prev_gpio[p] = v;
                }
            }
        }
        /* D-pad held down: repeat it, as on the PSP (after 0.4 s, then
         * faster the longer it is held), so long lists scroll quickly. */
        {
            static int rep_pin = -1;
            static unsigned rep_start, rep_next;
            if (hit_pin == 82 || hit_pin == 114 || hit_pin == 83 || hit_pin == 81) {
                rep_pin = hit_pin; rep_start = now; rep_next = now + 400u;
            } else if (hit_pin >= 0) rep_pin = -1;
            else if (rep_pin >= 0 && gpio_base) {
                if (prev_gpio[rep_pin] == idle_gpio[rep_pin]) rep_pin = -1;
                else if ((int)(now - rep_next) >= 0) {
                    hit_pin = rep_pin;
                    rep_next = now + (now - rep_start > 2000u ? 45u : 110u);
                }
            }
        }
        if (hit_pin < 0) hit_pin = hw_poll_joystick_dir();
        if (hit_pin >= 0 && consume_input && !power && opt_key_unlock) {
            if (display_mode == DISPLAY_LOCK) { set_display(DISPLAY_ACTIVE, now); audio_play_xmb_confirm(); }
            else if (display_mode == DISPLAY_OFF) { set_display(DISPLAY_ACTIVE, now); }
        }
        if (hit_pin >= 0 && !consume_input) {
            last_activity = now;
            if (sec_locked && sec_call_screen()) {
                p_handle_key(hit_pin);
                sec_enforce();
            } else if (sec_locked) {
                if (sec_sim_unlock_active && p_screen == PS_SIM_PIN) {
                    p_sim_pin_key_input(hit_pin);
                    if (p_screen != PS_SIM_PIN) {
                        sec_sim_unlock_active = 0;
                        p_screen = PS_SECURITY_INPUT;
                        is_portrait = 1;
                    }
                } else sec_lock_key(hit_pin);
            } else if (quick_height) {
                quick_height = quick_tracking = 0;
            } else if (hit_pin == 5 && sub_open && cur_cat == 2 && music_bg_pid > 0) {
                music_bg_stop();          /* TRIANGLE in MUSICA: stop the music */
            } else if (hit_pin == 5 && !is_portrait && sub_open && cur_cat == 4 && file_count > 0 && sub_sel < file_count) {
                if (cur_item == 2 && sv_is_psp_save(file_paths[sub_sel])) save_context_menu(fd, fb);
                else if (cur_item == 2) ps1_resume_menu(fd, fb);
                else game_context_menu(fd, fb);
            } else if (hit_pin == 5 && !is_portrait && sub_open && cur_cat == 2 && file_count > 0 && sub_sel < file_count) {
                /* TRIANGLE on a song: use it as the ringtone, as the phone file manager does */
                if (gs_dialog(fd, fb, (const uint16_t *)0, "USARE COME SUONERIA?",
                              file_list[sub_sel], "SI", "ANNULLA", 0) == 0)
                    p_set_ringtone_file(file_paths[sub_sel]);
            } else if (p_screen == PS_MAPS) {
                p_handle_key(hit_pin);
            } else if (!is_portrait && sub_open && cur_cat == 6 && cur_item == 5 &&
                       (xmb_sms_view || xmb_sms_kbd || hit_pin == 5 || hit_pin == PSP_PIN_SELECT)) {
                xmb_sms_key(hit_pin);   /* XMB Messaggi: options, search, reading, reply keyboard */
            } else if (!is_portrait && sub_open && cur_cat == 6 && cur_item == 1 &&
                       (xmb_pb_kbd || hit_pin == 5 || hit_pin == PSP_PIN_SELECT)) {
                /* XMB Rubrica: TRIANGLE options (call, search, delete), keyboard keys */
                if (xmb_pb_kbd) xmb_pb_kbd_key(hit_pin);
                else if (hit_pin == 5) xmb_pb_options();
                else xmb_pb_ask_delete();
            } else if (is_portrait && (p_confirm || (hit_pin == 5 && (p_screen == PS_MSG_READ ||
                       (p_screen == PS_MESSAGES && p_msg_tab < 2))))) {
                p_handle_key(hit_pin);  /* Messaggi: TRIANGLE searches / deletes instead of switching to XMB */
            } else if (hit_pin == 5) { /* TRIANGLE -> manual switch shortcut */
                is_portrait = !is_portrait; sub_open = 0;
            } else if (is_portrait) {
                p_handle_key(hit_pin);
            } else if (p_screen == PS_BROWSER) {
                p_browser_key_input(hit_pin);
            } else if (sub_open) {
                int n = submenu_max_items();
                if (xmb_wifi_edit) {
                    if (hit_pin == 74 && p_wpass_hidden) p_wpass_field = !p_wpass_field;
                    else p_wpass_key_input(hit_pin);
                    if (p_screen != PS_WIFI_PASS) xmb_wifi_edit = 0;
                } else if (xmb_ipcfg_edit) {
                    xmb_ipcfg_key(hit_pin);
                } else if (xmb_saved_network >= 0) {
                    if (hit_pin == 92 || hit_pin == 6) xmb_saved_network = -1;
                    else if (hit_pin == 82) xmb_saved_action = (xmb_saved_action + 1) % 4;
                    else if (hit_pin == 114 || hit_pin == 168) xmb_saved_action = (xmb_saved_action + 3) % 4;
                    else if (hit_pin == 167) xmb_edit_saved_wifi();
                } else if (hit_pin == 92 || hit_pin == 6) { format_armed_at = 0; sub_open = 0; audio_play_xmb_back(); } /* CIRCLE / BACK */
                else if (hit_pin == 82 && n > 1) { sub_sel = (sub_sel + 1) % n; audio_play_xmb_click(); }
                else if ((hit_pin == 114 || hit_pin == 168) && n > 1) { sub_sel = (sub_sel + n - 1) % n; audio_play_xmb_click(); }
                else if (hit_pin == PSP_PIN_SELECT && cur_cat >= 1 && cur_cat <= 4 && file_count > 0 && sub_sel < file_count) {
                    if (gs_dialog(fd, fb, (const uint16_t *)0, "ELIMINARE QUESTO FILE?",
                                  file_list[sub_sel], "SI, ELIMINA", "ANNULLA", 1) == 0) {
                        if (cur_cat == 4) delete_game_pair(file_paths[sub_sel]);
                        else sc1(10, (long)file_paths[sub_sel]);
                        sc1(36, 0); /* sync */
                        load_psp_files_for_selection(cur_cat, cur_item);
                        if (sub_sel >= file_count) sub_sel = file_count > 0 ? file_count - 1 : 0;
                        audio_play_xmb_confirm();
                    }
                }
                else if (hit_pin == 167) { audio_play_xmb_confirm(); handle_submenu_confirm(); }
            } else {
                if (hit_pin == 83 || hit_pin == 117) { cur_cat = (cur_cat + NUM_CATS - 1) % NUM_CATS; cur_item = 0; anim_item_y = 0; audio_play_xmb_click(); } /* LEFT / L1 */
                else if (hit_pin == 81 || hit_pin == 118) { cur_cat = (cur_cat + 1) % NUM_CATS; cur_item = 0; anim_item_y = 0; audio_play_xmb_click(); } /* RIGHT / R1 */
                else if (hit_pin == 82) { cur_item = (cur_item + 1) % cats[cur_cat].count; audio_play_xmb_click(); } /* DOWN */
                else if (hit_pin == 114 || hit_pin == 168) { cur_item = (cur_item + cats[cur_cat].count - 1) % cats[cur_cat].count; audio_play_xmb_click(); } /* UP */
                else if (hit_pin == PSP_PIN_SELECT) { vsh_menu_run(fd, fb, (const uint16_t *)0, 0); }
                else if (hit_pin == 3) { is_portrait = 1; p_screen = PS_HOME; sub_open = 0; audio_play_xmb_confirm(); } /* HOME -> Phone */
                else if (hit_pin == 167) {
                    audio_play_xmb_confirm();
                    if (cur_cat == 6 && cur_item == 0) {
                        /* SWITCH PHONE -> Torna a PSP Phone (verticale) */
                        is_portrait = 1;
                        p_screen = PS_HOME;
                        sub_open = 0;
                    } else if (cur_cat == 1 && cur_item == 2) {
                        hw_launch_camera();
                    } else if (cur_cat == 5 && cur_item == 0) {
                        /* RETE -> BROWSER PER INTERNET (keeps landscape orientation!) */
                        sub_open = 0;
                        p_open_browser();
                    } else if (cur_cat == 5 && cur_item == 2) {
                        sub_open = 0;
                        p_open_maps();
                    } else {
                        if (cur_cat >= 1 && cur_cat <= 4) load_psp_files_for_selection(cur_cat, cur_item);
                        else if (cur_cat == 0 && cur_item == 9) mount_storage();
                        sub_open = 1;
                        sub_sel = (cur_cat == 0 && cur_item == 1) ? cur_theme : 0;
                    }
                }
            }
        }

        /* Input can synchronously launch an app or a dialog. Count idle time
         * from its return, using a fresh monotonic sample. */
        int active_input = !consume_input && (touching || hit_pin >= 0);
        now = now_ms();
        if (active_input) last_activity = now;
        /* Keep the display/feed alive while the optional PC mirror is enabled. */
        if (remote_view_pid > 0) {
            if (display_mode != DISPLAY_ACTIVE) set_display(DISPLAY_ACTIVE, now);
            last_activity = now;
        }
        unsigned timeout = screensaver_seconds[opt_screensaver] * 1000u;
        if (display_mode == DISPLAY_ACTIVE && timeout && now - last_activity >= timeout)
            set_display(DISPLAY_LOCK, now);
        /* While charging the lock screen goes dark sooner: the panel is most of
         * the load, and what it does not use goes into the battery. */
        if (display_mode == DISPLAY_LOCK && now - last_activity >= (chg_state == 1 ? 5000u : 15000u))
            set_display(DISPLAY_OFF, now);
        music_bg_poll(now);
        /* PSP game music and animated icon for the game under the cursor */
        xge_tick((display_mode == DISPLAY_ACTIVE && !is_portrait && !sec_locked && sub_open &&
                  cur_cat == 4 && cur_item <= 1 && p_screen != PS_BROWSER &&
                  sub_sel >= 0 && sub_sel < file_count) ? file_paths[sub_sel] : (const char *)0);
        if (display_mode != DISPLAY_ACTIVE) draw_locked(fd, fb, now);
        else if (sec_locked && sec_sim_unlock_active && p_screen == PS_SIM_PIN) {
            p_render_sim_pin(tick);
            blit_fb(fd, fb);
        }
        else if (sec_locked && !sec_call_screen()) sec_draw_lockscreen(tick);
        else if (is_portrait) render_psp_phone_portrait(fd, fb, tick);
        else if (p_screen == PS_BROWSER) { p_render_browser(tick); blit_fb(fd, fb); }
        else render_xmb_landscape(fd, fb, tick);
        draw_firmware_update_overlay(fd, fb);

        tick = (tick + 2) & 255;
        for (int slice = 0; slice < 3; slice++) { sleep_ms(11); mt6592_audio_pump(); }
    }
}
