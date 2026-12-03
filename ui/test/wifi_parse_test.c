/* Parsing checks for mt6592_wifi.h on real wpa_cli output formats. */
#define _start xmb_real_start
#include "../xmb_fb.c"
#undef _start
static void say(const char *s) { sc3(4, 1, (long)s, wifi_strlen(s)); }
static void sayn(int v) { char b[12]; int i = 11; b[i] = 0; int neg = v < 0; if (neg) v = -v; do b[--i] = '0' + v % 10; while (v /= 10); if (neg) b[--i] = '-'; say(b + i); }
static int fails;
static void check(const char *what, int ok) { say(ok ? "OK   " : "FAIL "); say(what); say("\n"); if (!ok) fails++; }
void _start(void) {
    static char res[] =
        "bssid / frequency / signal level / flags / ssid\n"
        "10:13:31:5b:75:ed\t2437\t-67\t[WPA2-PSK-CCMP][ESS]\tTIM-22771181\n"
        "c0:49:43:fd:31:1e\t2412\t-91\t[WPA-PSK-CCMP+TKIP][WPA2-PSK-CCMP+TKIP][WPS][ESS]\tTIM-56190447\n"
        "aa:bb:cc:dd:ee:01\t2462\t-70\t[WEP][ESS]\tvecchio\\x20router\n"
        "aa:bb:cc:dd:ee:02\t2462\t-80\t[ESS]\tBar \\\"Sport\\\"\n"
        "aa:bb:cc:dd:ee:03\t2462\t-60\t[WPA2-SAE-CCMP][ESS]\tSoloWPA3\n"
        "aa:bb:cc:dd:ee:04\t2462\t-58\t[WPA2-PSK+SAE-CCMP][ESS]\tMisto\n"
        "aa:bb:cc:dd:ee:05\t2462\t-75\t[WPA2-EAP-CCMP][ESS]\tAzienda\n"
        "10:13:31:5b:75:ee\t2437\t-50\t[WPA2-PSK-CCMP][ESS]\tTIM-22771181\n"
        "aa:bb:cc:dd:ee:06\t2462\t-75\t[WPA2-PSK-CCMP][ESS]\t\n";
    wifi_parse_results(res);
    check("7 reti uniche (duplicato e SSID vuoto scartati)", wifi_ap_cnt == 7);
    check("ordinate per segnale, TIM migliore -50", wifi_streq(wifi_aps[0].ssid, "TIM-22771181") && wifi_aps[0].signal == -50);
    for (int i = 0; i < wifi_ap_cnt; i++) { say("  "); say(wifi_aps[i].ssid); say(" "); sayn(wifi_aps[i].signal); say(" "); say(wifi_sec_names[wifi_aps[i].sec]); say("\n"); }
    int idx;
    #define FIND(n) (idx = -1, ({ for (int i = 0; i < wifi_ap_cnt; i++) if (wifi_streq(wifi_aps[i].ssid, n)) idx = i; idx; }))
    check("WPA2", FIND("TIM-22771181") >= 0 && wifi_aps[idx].sec == WSEC_WPA2);
    check("WPA/WPA2", FIND("TIM-56190447") >= 0 && wifi_aps[idx].sec == WSEC_WPA_WPA2);
    check("WEP + SSID con \\x20", FIND("vecchio router") >= 0 && wifi_aps[idx].sec == WSEC_WEP);
    check("aperta + SSID con virgolette", FIND("Bar \"Sport\"") >= 0 && wifi_aps[idx].sec == WSEC_OPEN);
    check("WPA3 solo SAE", FIND("SoloWPA3") >= 0 && wifi_aps[idx].sec == WSEC_WPA3 && !wifi_sec_supported(WSEC_WPA3));
    check("WPA2/WPA3 transizione supportata", FIND("Misto") >= 0 && wifi_aps[idx].sec == WSEC_WPA2_WPA3 && wifi_sec_supported(WSEC_WPA2_WPA3));
    check("Enterprise", FIND("Azienda") >= 0 && wifi_aps[idx].sec == WSEC_ENT);
    static char st[] = "bssid=10:13:31:5b:75:ed\nfreq=2437\nssid=TIM-22771181\nid=0\nmode=station\npairwise_cipher=CCMP\nkey_mgmt=WPA2-PSK\nwpa_state=COMPLETED\naddress=00:08:22:ac:ed:fc\n";
    char v[40];
    wifi_field(st, "wpa_state", v, sizeof(v)); check("status wpa_state", wifi_streq(v, "COMPLETED"));
    wifi_field(st, "ssid", v, sizeof(v)); check("status ssid (non bssid)", wifi_streq(v, "TIM-22771181"));
    check("tacche -50=4 -62=3 -70=2 -80=1 -95=0", wifi_bars(-50) == 4 && wifi_bars(-62) == 3 && wifi_bars(-70) == 2 && wifi_bars(-80) == 1 && wifi_bars(-95) == 0);
    /* wpa.conf generation */
    wifi_saved_cnt = 3;
    wifi_strcpy(wifi_saved[0].ssid, "Casa \"Mia\"", 33); wifi_strcpy(wifi_saved[0].pass, "pa\"ss w0rd!", 65); wifi_saved[0].sec = WSEC_WPA2;
    wifi_strcpy(wifi_saved[1].ssid, "vecchio", 33); wifi_strcpy(wifi_saved[1].pass, "1234567890", 65); wifi_saved[1].sec = WSEC_WEP;
    wifi_strcpy(wifi_saved[2].ssid, "Bar", 33); wifi_saved[2].pass[0] = 0; wifi_saved[2].sec = WSEC_OPEN; wifi_saved[2].hidden = 1;
    sc3(39, (long)"persist", 0755, 0);
    say("--- wpa.conf ---\n");
    wifi_write_conf();
    sc1(1, fails);
}
