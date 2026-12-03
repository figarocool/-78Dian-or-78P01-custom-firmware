/* One snapshot per activation, shown as the PSPDIAG CD (lun.2 of the
 * composite gadget). Live debugging goes through the serial shell instead. */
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

static void note_number(int value) {
    if (value < 0) { note("non disponibile"); return; }
    char digits[12];
    int i = sizeof(digits) - 1;
    digits[i] = 0;
    do {
        digits[--i] = '0' + value % 10;
        value /= 10;
    } while (value);
    note(digits + i);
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

static int save_report(const char *path) {
    int fd = sc3(5, (long)path, 01101, 0644);
    if (fd < 0) return 0;
    int ok = diag_write(fd, report, used);
    if (ok) ok = sc1(118, fd) == 0; /* fsync before removing the card */
    sc1(6, fd);
    return ok;
}

static int diag_path_exists(const char *path) {
    int fd = sc3(5, (long)path, ARM_O_DIRECTORY, 0);
    if (fd < 0) return 0;
    sc1(6, fd);
    return 1;
}

static const char *diag_usb_state(void) {
    if (!diag_active) return diag_status;
    char udc[64], path[112], state[32];
    find_first_udc(udc, sizeof(udc));
    if (!*udc) return "ATTIVA - UDC PERSO";
    str_cat_path(path, sizeof(path), "/sys/class/udc", udc);
    int end = 0;
    while (path[end]) end++;
    const char suffix[] = "/state";
    for (unsigned i = 0; i < sizeof(suffix); i++) path[end + i] = suffix[i];
    int fd = sc3(5, (long)path, 0, 0);
    if (fd < 0) return diag_status;
    long n = sc3(3, fd, (long)state, sizeof(state) - 1);
    sc1(6, fd);
    if (n <= 0) return diag_status;
    state[n] = 0;
    if (n >= 10 && state[0] == 'c') return "ATTIVA - PC CONFIGURATO";
    if (state[0] == 'n') return "ATTIVA - PC NON RILEVATO";
    return "ATTIVA - ENUMERAZIONE USB";
}

static const char *usb_probe_status(void) {
    if (!diag_path_exists("/sys/bus/platform/devices/11200000.usb"))
        return "USB: NODO ASSENTE";
    if (!diag_path_exists("/sys/bus/platform/devices/11210000.t-phy/driver"))
        return "USB: PHY NON ASSOCIATO";
    if (!diag_path_exists("/sys/bus/platform/devices/11200000.usb/driver"))
        return "USB: DRIVER NON ASSOCIATO";
    char udc[64];
    find_first_udc(udc, sizeof(udc));
    return *udc ? "USB: UDC PRESENTE" : "USB: DRIVER OK, UDC ASSENTE";
}

static int prepare_report(const char *udc) {
    used = 0;
    note("MUCH 78P01 - diagnostica al momento dell'attivazione\nUDC: ");
    note(*udc ? udc : "assente");
    if (!*udc) { note("\n"); note(usb_probe_status()); }
    note("\nTouch I2C: "); note(touch_ok ? "lettura riuscita" : "nessuna lettura valida");
    note("\nTouch ultimo errore I2C: "); note_number(-i2c0_err);
    note("\nFAN5405 programmazione (0=ok, 1=mai, altro=errno): ");
    note_number(fan5405_setup_result < 0 ? -fan5405_setup_result : fan5405_setup_result);
    fan5405_poll_charger();
    hw_poll_battery();
    note("\nFAN5405 registro 0 (decimale): "); note_number(charger_register);
    note("\nFAN5405 stato: "); note_number(charger_sample);
    note("\nFAN5405 codice guasto: "); note_number(charger_sample == 3 ? charger_register & 7 : -1);
    note("\nTensione batteria (mV): "); note_number(battery_sample_mv);
    note("\nBATON1 sensore temperatura (mV): ");
    int sensor_mv = hw_read_battery_adc(5, 0x071a, 1800);
    note_number(sensor_mv);
    int temperature = hw_battery_temperature(sensor_mv);
    note("\nTemperatura batteria (C): ");
    if (temperature == 255) note("non disponibile");
    else if (temperature < 0) { note("-"); note_number(-temperature); }
    else note_number(temperature);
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
    int saved_persist = persist_mounted && save_report("/persist/diagnostica.txt");
    if (emmc_mounted) save_report("/mnt/internal/diagnostica.txt");
    int saved_sd = sd_mounted && save_report("/mnt/sdcard/diagnostica.txt");
    if (!*udc) {
        diag_status = saved_sd ? "UDC ASSENTE - DOC SU SD" :
                      saved_persist ? "UDC ASSENTE - SALVATO" : "UDC ASSENTE";
        return 1;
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
        ug_lun_eject(2);
        diag_active = 0;
        diag_status = "AVVIA";
        return;
    }
    char udc[64];
    find_first_udc(udc, sizeof(udc));
    if (!prepare_report(udc)) { diag_status = "ERRORE REPORT"; return; }
    if (!*udc) return;
    if (!usb_gadget_start()) { diag_status = usb_gadget_error; return; }
    if (!ug_lun_insert(2, "/diag.iso")) { diag_status = "ERRORE IMMAGINE USB"; return; }
    diag_active = 1;
    diag_status = "ATTIVA - TERMINA";
}
