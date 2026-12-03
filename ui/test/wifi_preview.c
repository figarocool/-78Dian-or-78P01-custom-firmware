/* Renders the Wi-Fi screens with sample data into raw RGB565 files
 * (run with qemu-arm-static; tools: ui/test/wifi_preview.py). */
#define _start xmb_real_start
#include "../xmb_fb.c"
#undef _start

static void dump(const char *path) {
    int fd = (int)sc3(5, (long)path, 01101, 0644);
    sc3(4, fd, (long)frame_buf, PW * PH * 2);
    sc1(6, fd);
}

void _start(void) {
    init_sin();
    is_portrait = 1;
    wifi_enabled = 1;
    wifi_state = WST_CONNECTED;
    wifi_strcpy(wifi_cur_ssid, "TIM-22771181", 33);
    wifi_strcpy(wifi_ip, "192.168.1.37", 20);
    wifi_cur_signal = -62;
    static const struct { const char *s; int sig, sec; } aps[] = {
        {"TIM-22771181", -62, WSEC_WPA2}, {"Vodafone-A1B2C3", -70, WSEC_WPA_WPA2},
        {"FASTWEB-Casa_5G", -79, WSEC_WPA2_WPA3}, {"Bar dello Sport", -84, WSEC_OPEN},
        {"vecchio_router", -88, WSEC_WEP}, {"Ufficio-WPA3", -73, WSEC_WPA3},
        {"TIM-56190447", -91, WSEC_WPA2},
    };
    wifi_ap_cnt = 7;
    for (int i = 0; i < 7; i++) {
        wifi_strcpy(wifi_aps[i].ssid, aps[i].s, 33);
        wifi_aps[i].signal = aps[i].sig; wifi_aps[i].sec = aps[i].sec; wifi_aps[i].saved = -1;
    }
    wifi_saved_cnt = 2;
    wifi_strcpy(wifi_saved[0].ssid, "TIM-22771181", 33); wifi_saved[0].sec = WSEC_WPA2;
    wifi_strcpy(wifi_saved[1].ssid, "CasaMare", 33); wifi_saved[1].sec = WSEC_WPA2;
    wifi_aps[0].saved = 0;
    p_screen = PS_WIFI; p_wifi_sel = 4;
    p_render_wifi(0);
    dump("wifi_list.raw");
    p_wifi_sel = 3; p_wifi_opt = 3; p_wifi_opt_sel = 0;
    p_render_wifi(0);
    dump("wifi_opts.raw");
    p_wifi_opt = -1;
    p_wifi_open_pass("Vodafone-A1B2C3", WSEC_WPA_WPA2, 0, "Pa55w0rd!");
    p_wpass_show = 1; p_wpass_key = 15;
    p_render_wifi_pass(16);
    dump("wifi_pass.raw");
    p_wpass_layer = 2; p_wpass_show = 0; p_wpass_key = 23; p_wpass_err = "WPA: DA 8 A 63 CARATTERI";
    p_render_wifi_pass(0);
    dump("wifi_pass_sym.raw");
    p_render_home(0);
    dump("wifi_home.raw");
    sc1(1, 0);
}
