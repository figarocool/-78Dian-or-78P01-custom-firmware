#ifndef U32_ZAP_H
#define U32_ZAP_H

/*
 * Z1010 Application Package (.ZAP) - Formato pacchetto & ABI SDK v1
 *
 * Ogni app/gioco esterno e' un singolo file .ZAP composto da:
 *   [z1010_zap_header_t: 2144 byte] + [codice ARM Thumb-2]
 * I nuovi ZAP vengono linkati a 0x83000000 con una finestra da 10 MiB.
 * I pacchetti legacy continuano a usare 0x83C80000 / 512 KiB.
 *
 * Categorie:
 *   ZAP_CAT_APP  (0) -> installata in PlayNow
 *   ZAP_CAT_GAME (1) -> installata in Giochi
 *
 * Flag:
 *   ZAP_FLAG_MAIN_MENU (1) -> aggiunge l'icona 32x32 anche al Menu Principale (scrollabile)
 *   ZAP_FLAG_HAS_ICON  (2) -> usa icon_rgb565[32*32] dell'header (0xF81F = trasparente)
 */

#ifndef U32SDK_H
typedef unsigned char      uint8_t;
typedef signed char        int8_t;
typedef unsigned short     uint16_t;
typedef signed short       int16_t;
typedef unsigned int       uint32_t;
typedef signed int         int32_t;
#endif

#define ZAP_MAGIC_0 'Z'
#define ZAP_MAGIC_1 'A'
#define ZAP_MAGIC_2 'P'
#define ZAP_MAGIC_3 '1'

#define ZAP_PACKAGE_VERSION  15u
#define ZAP_ABI_VERSION      16u
#define ZAP_LEGACY_LOAD_ADDR 0x83C80000u
#define ZAP_LEGACY_MAX_CODE_SIZE (512u * 1024u)
#define ZAP_LOAD_ADDR        0x83000000u
#define ZAP_EXT_LOAD_ADDR    ZAP_LOAD_ADDR
#define ZAP_EXT_MAX_CODE_SIZE (10u * 1024u * 1024u)
#define ZAP_EXT_ENTRY_FLAG   0x80000000u
#define ZAP_MAX_CODE_SIZE    ZAP_EXT_MAX_CODE_SIZE
#define ZAP_ICON_W           32
#define ZAP_ICON_H           32
#define ZAP_ICON_TRANSPARENT 0xF81Fu

#define ZAP_CAT_APP          0u
#define ZAP_CAT_GAME         1u

#define ZAP_FLAG_MAIN_MENU   0x01u
#define ZAP_FLAG_HAS_ICON    0x02u

#define ZAP_MAX_INSTALLED    12

typedef struct __attribute__((packed)) {
    uint8_t  magic[4];       /* "ZAP1" */
    uint16_t abi_version;    /* formato pacchetto ZAP */
    uint8_t  category;       /* 0 = App (PlayNow), 1 = Gioco (Giochi) */
    uint8_t  flags;          /* bit 0 = Main Menu icon, bit 1 = custom 32x32 icon */
    char     name[24];       /* Nome visualizzato (null-terminated) */
    char     author[24];     /* Autore / versione (null-terminated) */
    uint32_t code_size;      /* Dimensione payload binario in byte */
    uint32_t entry_offset;   /* offset entry; bit 31 seleziona la finestra estesa */
    uint32_t checksum;       /* Somma XOR/FNV semplice del payload */
    uint32_t bss_offset;     /* offset BSS dal load address (0 per ZAP legacy) */
    uint32_t bss_size;       /* byte BSS da azzerare all'avvio */
    uint8_t  reserved[20];   /* Riservato (totale metadati = 96 byte) */
    uint16_t icon_rgb565[ZAP_ICON_W * ZAP_ICON_H]; /* 2048 byte */
} z1010_zap_header_t;

/* Tabella API passata in r0 all'entry point di ogni app .ZAP:
 *   void zap_main(const z1010_api_t *api);
 */
typedef struct {
    char label[16];          /* app/provider name shown when calling, e.g. "Messagenet" */
    char user[24], pass[40], domain[48];
    uint16_t port;
    uint8_t mode;            /* 0 off, 1 receive only, 2 receive + outgoing */
    uint8_t out_default;     /* 0 ask SIM/VoIP, 1 always VoIP */
} z1010_voip_cfg_t;

typedef struct {
    uint32_t abi_version;
    uint16_t screen_w;
    uint16_t screen_h;
    uint16_t *fb;            /* Framebuffer principale 240x320 RGB565 */
    uint16_t *sub_fb;        /* Framebuffer esterno 128x160 RGB565 */

    /* Grafica & UI Z1010 */
    void (*clear)(uint16_t color);
    void (*rect)(int x, int y, int w, int h, uint16_t color);
    void (*draw_text)(int x, int y, const char *s, uint16_t fg, int scale);
    void (*draw_chrome)(const char *title, const char *left_sk, const char *right_sk);
    void (*draw_grid_bg)(void);
    void (*popup_message)(const char *title, const char *l1, const char *l2, int is_err);
    void (*present)(void);
    void (*present_sub)(void);

    /* Input, tempo, lingua, sistema */
    uint32_t (*poll_key)(void);
    uint32_t (*get_tick)(void);
    void (*sleep_ms)(uint32_t ms);
    int (*get_lang)(void);   /* 0=IT, 1=EN, 2=FR */
    int (*get_battery)(uint8_t *pct, uint8_t *chg);

    /* Audio & vibrazione */
    int (*play_midi)(uint8_t idx, uint8_t vol);
    int (*stop_audio)(void);
    int (*vibrate)(uint16_t ms);
    void (*play_tone)(uint32_t tone_id, uint32_t ms);

    /* Filesystem UDisk D:\ (path UTF-16LE) */
    uint32_t (*fs_open)(const uint16_t *path, uint32_t mode);
    uint32_t (*fs_read)(uint32_t h, void *buf, uint32_t len, uint32_t *got);
    uint32_t (*fs_write)(uint32_t h, const void *buf, uint32_t len, uint32_t *written);
    void (*fs_close)(uint32_t h);

    /* ABI v2: Rete 4G (PDP + DNS + TCP), Input Testo T9/123, Orologio, Servizio Background */
    uint32_t (*net_ensure_pdp)(void);
    uint32_t (*net_resolve_ipv4)(const char *host);
    int32_t  (*sock_open_tcp)(void);
    int32_t  (*sock_connect_ipv4)(int32_t so, uint32_t ip_be, uint16_t port);
    int32_t  (*sock_send)(int32_t so, const void *buf, int32_t len);
    int32_t  (*sock_recv)(int32_t so, void *buf, int32_t len);
    void     (*sock_close)(int32_t so);
    int      (*text_input)(const char *title, char *buf, int cap, int numeric_default);
    uint32_t (*get_unix_time)(void);
    void     (*set_bg_notify)(uint8_t unread_count, uint8_t alert_now);
    /* Registra questa app come servizio notifiche. Il firmware usa l'icona
     * 32x32 gia' inclusa nel suo ZAP per badge e standby. */
    void     (*register_bg_service)(int enable);
    uint8_t  is_bg_poll;     /* 0 = avvio interattivo, 1 = controllo silenzioso in background */

    /* ABI v3: Registrazione microfono & riproduzione audio (AMR/WAV/MP3) */
    void    *(*audio_rec_start)(uint16_t *out_path, int max_chars);
    void     (*audio_rec_stop)(void *handle);
    void    *(*audio_play_start)(const uint16_t *path, uint32_t vol);
    void     (*audio_play_stop)(void *handle);

    /* ABI v4: Rubrica Z1010 (ricerca nome da numero + salvataggio contatto) */
    int      (*contact_lookup)(const char *phone, char *out_name, int cap);
    int      (*contact_add)(const char *name, const char *phone);

    /* ABI v5: timeout di lettura e scrittura del socket. */
    int      (*sock_io_timeout)(int32_t so, uint32_t ms);
    uint8_t  opened_from_notice; /* ABI v6 */
    /* ABI v7: mono PCM 16 kHz. NULL when firmware has no decoder. */
    int (*opus_begin)(void);
    int (*opus_packet_samples)(const uint8_t *, uint32_t);
    int (*opus_decode_packet)(const uint8_t *, uint32_t, int16_t *, uint32_t);
    /* ABI v8: voice call through the phone's normal call screen (SIM choice,
     * airplane/no-SIM checks). Returns after the call ends. */
    int (*make_call)(const char *number, const char *name);
    /* ABI v9: UDP sockets (for STUN / voice relays). Use sock_io_timeout
     * on the socket before recvfrom, and sock_close to release it. */
    int32_t (*sock_open_udp)(void);
    int32_t (*sock_sendto_ipv4)(int32_t so, const void *buf, int32_t len, uint32_t ip_be, uint16_t port);
    int32_t (*sock_recvfrom_ipv4)(int32_t so, void *buf, int32_t len, uint32_t *ip_be, uint16_t *port);
    /* ABI v10 (experimental): live microphone PCM, 16-bit mono. start returns
     * 0 or <0 (-1 audio busy); read is non-blocking; stats gives totals. */
    int  (*mic_pcm_start)(void);
    int  (*mic_pcm_read)(int16_t *dst, int max_samples);
    void (*mic_pcm_stop)(void);
    uint32_t (*mic_pcm_stats)(uint32_t *callbacks, uint32_t *dropped);
    void (*debug_log)(const char *line);   /* appends to D:\\Z1010\\MICLOG.TXT */
    /* ABI v11: ring like a normal incoming call (profile ringtone, vibration,
     * external display). Returns 1 green key, 0 rejected, 2 no answer (30 s). */
    int (*app_incoming_call)(const char *app_label, const char *name, const char *number);
    /* ABI v12 (experimental): live speaker PCM, 16-bit mono at `rate` Hz.
     * write is non-blocking (returns samples queued); stats: pulls, underruns. */
    int  (*spk_pcm_start)(uint32_t rate);
    int  (*spk_pcm_write)(const int16_t *src, int n);
    void (*spk_pcm_stop)(void);
    uint32_t (*spk_pcm_stats)(uint32_t *pulls, uint32_t *underruns);
    void (*audio_route_speaker)(int on);
    /* ABI v13: VoIP line kept alive by the firmware (SIP over UDP) for an
     * installed VoIP app. The app saves its account with voip_configure; the
     * firmware then registers in background, rings incoming calls as
     * "Chiamata VoIP" and offers the line (named label) next to SIM 1/SIM 2.
     * The line works only while the app named `label` is installed. */
    int  (*voip_configure)(const z1010_voip_cfg_t *cfg);   /* save + restart, 0 = ok */
    int  (*voip_get_config)(z1010_voip_cfg_t *out);        /* 1 = a saved config exists */
    int  (*voip_status)(char *text, int cap);              /* 1 = registered */
    void (*voip_call)(const char *name, const char *number);
    /* multi-tap with lower/upper/123 modes and e-mail symbols; masked = password */
    int  (*text_input_ex)(const char *title, char *value, int capacity, int masked, int mode);
    /* ABI v14: photo picker / camera capture for apps (mode: 0=gallery, 1=camera+gallery).
     * Writes UTF-16LE path to out_path and returns 1 on selection, 0 if cancelled. */
    int  (*pick_photo)(int mode, uint16_t *out_path, int max_chars);
    /* ABI v15: hardware VoLTE full-duplex 8 kHz PCM (160 samples = 20 ms) + Opus 8 kHz */
    int  (*volte_start)(void);
    int  (*volte_read_pcm)(int16_t *pcm160);
    int  (*volte_write_pcm)(const int16_t *pcm160);
    void (*volte_stop)(void);
    int  (*opus_8k_begin)(void);
    int  (*opus_8k_encode)(const int16_t *pcm, int samples, uint8_t *out, int cap);
    int  (*opus_8k_decode)(const uint8_t *pkt, int len, int16_t *pcm, int cap);
    /* ABI v16: open the firmware screen with this app's notification sound
     * (SMS tone / short tone / ringtone / silent / audio file) and vibration. */
    void (*notify_settings)(void);
    /* ABI v16: keys held right now (up to 4, keypad codes as poll_key); returns
     * the count. Call poll_key() regularly so the firmware sees the keypad. */
    int  (*keys_held)(uint32_t *codes, int max);
    /* ABI v16: directory listing. pattern e.g. u"E:\\NES\\*.nes"; index 0,1,2...
     * Returns 1 with the file name (UTF-16) and size, 0 when there are no more. */
    int  (*fs_find)(const uint16_t *pattern, int index, uint16_t *name, int cap, uint32_t *size);
} z1010_api_t;

typedef void (*z1010_zap_entry_t)(const z1010_api_t *api);

static inline uint32_t zap_compute_checksum(const uint8_t *data, uint32_t len) {
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < len; i++) {
        h ^= data[i];
        h *= 16777619u;
    }
    return h;
}

#endif /* U32_ZAP_H */
