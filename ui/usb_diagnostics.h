/* One snapshot per activation. The computer sees only the diagnostic CD. */
#define DG "/sys/kernel/config/usb_gadget/diag"
#define LUN DG "/functions/mass_storage.0/lun.0"
static const char *diag_status = "AVVIA";
static char report[65536];
static int used;
static long report_offset = -1;

static int diag_write(int fd, const char *data, int size) {
    while (size > 0) {
        long n = sc3(4, fd, (long)data, size);
        if (n <= 0) return 0;
        data += n;
        size -= n;
    }
    return 1;
}

static void note(const char *s) {
    while (*s && used < (int)sizeof(report)-1) report[used++] = *s++;
}

static void probe(const char *path) {
    note("\n"); note(path); note("\n");
    int fd = sc3(5, (long)path, 0, 0);
    if (fd < 0) { note("Non disponibile\n"); return; }
    int limit = 4096;
    while (limit && used + limit < (int)sizeof(report)) {
        long n = sc3(3, fd, (long)(report + used), limit);
        if (n < 0) { note("Errore lettura\n"); break; }
        if (!n) break;
        used += n;
        limit -= n;
    }
    sc1(6, fd);
}

static int attribute(const char *path, const char *value) {
    int fd = sc3(5, (long)path, 1, 0);
    if (fd < 0) return 0;
    int n = 0;
    while (value[n]) n++;
    int ok = diag_write(fd, value, n);
    sc1(6, fd);
    return ok;
}

static int prepare_report(const char *udc) {
    used = 0;
    note("MUCH 78P01 - diagnostica al momento dell'attivazione\nUDC: ");
    note(*udc ? udc : "assente");
    note("\nTouch I2C: "); note(touch_ok ? "lettura riuscita" : "nessuna lettura valida");
    note("\nBatteria stimata: "); note(battery_percent_text());
    probe("/proc/version");
    probe("/proc/modules");
    note("\nModem MD1 - interfaccia mailbox del kernel");
    probe("/sys/class/misc/mt6592_ccci/dev");
    probe("/sys/class/misc/mt6592_ccci/boot_maps");
    probe("/sys/class/misc/mt6592_ccci/firmware_stage");
    int md = sc3(5, (long)"/system/lib/firmware/modem_1_wg_n.img", 0, 0);
    note(md >= 0 ? "Firmware MD1 presente su system\n" : "Firmware MD1 assente su system\n");
    if (md >= 0) sc1(6, md);
    note("Porta del modem stock");
    probe("/sys/class/tty/ttyC0/dev");
    probe("/proc/net/dev");
    probe("/sys/class/net/wlan0/operstate");
    probe("/proc/net/wireless");
    probe("/proc/bus/input/devices");
    note("\nAudio ALSA: "); note(audio_ok ? "scheda MT6592 presente" : "driver assente");
    probe("/proc/asound/cards");
    probe("/proc/asound/card0/pcm0p/sub0/hw_params");
    probe("/proc/asound/card0/pcm1p/sub0/status");
    note("\nLettore WAV: "); note(wav_status); note("\n");
    probe("/proc/asound/cards");
    probe("/proc/partitions");
    probe("/proc/mounts");
    probe("/sys/class/graphics/fb0/name");
    note("\nLog kernel (ultimi messaggi)\n");
    long n = sc3(103, 3, (long)(report + used), sizeof(report)-used-1);
    if (n > 0) used += n;
    else note("Log non disponibile\n");
    note("\n");
    if (persist_mounted) {
        int out = sc3(5, (long)"/persist/diagnostica.txt", 01101, 0644);
        if (out >= 0) { diag_write(out, report, used); sc1(6, out); }
    }
    int fd = sc3(5, (long)"/diag.iso", 2, 0);
    if (fd < 0) return 0;
    if (report_offset < 0) {
        char block[2048];
        const char marker[] = "78P01-DIAG-REPORT";
        for (int offset = 0; sc3(3, fd, (long)block, sizeof(block)) == sizeof(block); offset += sizeof(block)) {
            int i = 0;
            while (marker[i] && block[i] == marker[i]) i++;
            if (!marker[i]) { report_offset = offset; break; }
        }
    }
    while (used < (int)sizeof(report)) report[used++] = ' ';
    int ok = report_offset >= 0 && sc3(19, fd, report_offset, 0) == report_offset &&
             diag_write(fd, report, sizeof(report));
    sc1(6, fd);
    return ok;
}

static void diag_toggle(void) {
    if (diag_active) {
        if (!attribute(DG "/UDC", "\n")) { diag_status = "ERRORE USCITA"; return; }
        diag_active = 0;
        attribute(LUN "/file", "\n");
        diag_status = "AVVIA";
        return;
    }
    if (usb_active) { diag_status = "SCOLLEGA USB DISCO"; return; }
    char udc[64];
    find_first_udc(udc, sizeof(udc));
    if (!prepare_report(udc)) { diag_status = "ERRORE REPORT"; return; }
    if (!*udc) { diag_status = "UDC ASSENTE"; return; }
    sc5(21, (long)"configfs", (long)"/sys/kernel/config", (long)"configfs", 0, 0);
    sc3(39, (long)DG, 0755, 0);
    sc3(39, (long)DG "/configs/c.1", 0755, 0);
    sc3(39, (long)DG "/functions/mass_storage.0", 0755, 0);
    long link = sc3(83, (long)DG "/functions/mass_storage.0", (long)DG "/configs/c.1/disk", 0);
    if ((link < 0 && link != -17) || !attribute(DG "/idVendor", "0x1d6b") ||
        !attribute(DG "/idProduct", "0x0104") || !attribute(LUN "/cdrom", "1") ||
        !attribute(LUN "/ro", "1") || !attribute(LUN "/file", "/diag.iso") ||
        !attribute(DG "/UDC", udc)) {
        attribute(LUN "/file", "\n");
        diag_status = "ERRORE GADGET USB";
        return;
    }
    diag_active = 1;
    diag_status = "ATTIVA - TERMINA";
}
