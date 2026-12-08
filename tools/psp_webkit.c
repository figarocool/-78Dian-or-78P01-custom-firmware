/*
 * psp_webkit.c - Full-featured HTML5/CSS3/JS/Images WebKitGTK 4.1 browser
 * for MUCH 78P01 PSP Phone OS (runs inside Xorg fbdev).
 */
#include <gtk/gtk.h>
#include <gdk/gdkx.h>
#include <X11/Xlib.h>
#include <webkit2/webkit2.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

#include "../ui/gps_nmea.h"

static WebKitWebView  *g_view;
static GtkEntry       *g_entry;
static GtkProgressBar *g_prog;
static GtkWidget      *g_btn_rel;
static gboolean        g_loading = FALSE;
static WebKitGeolocationManager *g_geo_manager;
static int              g_gps_fd = -1;
static guint            g_gps_timer;
static struct gps_nmea  g_gps_nmea;

static gboolean gps_poll(gpointer data) {
    WebKitGeolocationManager *manager = WEBKIT_GEOLOCATION_MANAGER(data);
    char bytes[256];
    ssize_t n;
    unsigned now = (unsigned)(g_get_monotonic_time() / 1000);

    if (g_gps_fd < 0) return G_SOURCE_CONTINUE;
    while ((n = read(g_gps_fd, bytes, sizeof(bytes))) > 0) {
        for (ssize_t i = 0; i < n; ++i)
            gps_nmea_feed(&g_gps_nmea, bytes[i], now);
    }
    if (g_gps_nmea.has_fix && now - g_gps_nmea.last_fix_ms < 5000u) {
        WebKitGeolocationPosition *position = webkit_geolocation_position_new(
            g_gps_nmea.latitude, g_gps_nmea.longitude, 10.0);
        webkit_geolocation_position_set_timestamp(position,
            (guint64)(g_get_real_time() / 1000));
        webkit_geolocation_manager_update_position(manager, position);
        webkit_geolocation_position_free(position);
    }
    return G_SOURCE_CONTINUE;
}

static gboolean on_geolocation_start(WebKitGeolocationManager *manager, gpointer data) {
    (void)data;
    g_geo_manager = manager;
    if (g_gps_fd < 0) g_gps_fd = open("/tmp/psp-gps-nmea", O_RDONLY | O_NONBLOCK);
    if (g_gps_fd < 0) {
        webkit_geolocation_manager_failed(manager, "GPS non disponibile");
        return TRUE;
    }
    if (!g_gps_timer) g_gps_timer = g_timeout_add(200, gps_poll, manager);
    return TRUE; /* This app provides location updates from the MTK GPS HAL. */
}

static void on_geolocation_stop(WebKitGeolocationManager *manager, gpointer data) {
    (void)manager; (void)data;
    if (g_gps_timer) { g_source_remove(g_gps_timer); g_gps_timer = 0; }
    if (g_gps_fd >= 0) { close(g_gps_fd); g_gps_fd = -1; }
}

static gboolean on_permission_request(WebKitWebView *view,
                                      WebKitPermissionRequest *request,
                                      gpointer data) {
    (void)data;
    if (WEBKIT_IS_GEOLOCATION_PERMISSION_REQUEST(request)) {
        const char *uri = webkit_web_view_get_uri(view);
        GError *error = NULL;
        GUri *parsed = uri ? g_uri_parse(uri, G_URI_FLAGS_NONE, &error) : NULL;
        const char *host = parsed ? g_uri_get_host(parsed) : NULL;
        gboolean maps_host = host &&
            (g_strcmp0(host, "google.com") == 0 ||
             g_strcmp0(host, "maps.google.com") == 0 ||
             g_str_has_suffix(host, ".google.com") ||
             g_strcmp0(host, "google.it") == 0 ||
             g_str_has_suffix(host, ".google.it"));
        if (maps_host) webkit_permission_request_allow(request);
        else webkit_permission_request_deny(request);
        if (parsed) g_uri_unref(parsed);
        if (error) g_error_free(error);
        return TRUE;
    }
    return FALSE;
}

static void load_user_url(const char *raw) {
    if (!raw || !raw[0]) return;
    if (g_str_has_prefix(raw, "http://") || g_str_has_prefix(raw, "https://") ||
        g_str_has_prefix(raw, "file://") || g_str_has_prefix(raw, "data:") ||
        g_str_has_prefix(raw, "about:")) {
        webkit_web_view_load_uri(g_view, raw);
        return;
    }
    if (strchr(raw, '.') && !strchr(raw, ' ')) {
        gchar *u = g_strdup_printf("https://%s", raw);
        webkit_web_view_load_uri(g_view, u);
        g_free(u);
    } else {
        gchar *esc = g_uri_escape_string(raw, NULL, FALSE);
        gchar *u = g_strdup_printf("https://duckduckgo.com/?q=%s", esc);
        webkit_web_view_load_uri(g_view, u);
        g_free(esc);
        g_free(u);
    }
}

static GtkWidget *g_keyboard;
static GtkWidget *g_key_labels[4][10];
static gboolean g_upper, g_symbols, g_address_target;

static const char *const key_rows[2][4] = {
    {"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm,."},
    {"!@#$%^&*()", "-_+=[]{}:/", "\\|;'\"<>?", "~`.,€"},
};

static void keyboard_update(void) {
    for (unsigned r = 0; r < 4; ++r) {
        const char *p = key_rows[g_symbols][r];
        for (unsigned c = 0; c < 10; ++c) {
            GtkWidget *button = g_key_labels[r][c];
            if (!*p) { gtk_widget_hide(button); continue; }
            gunichar ch = g_utf8_get_char(p);
            if (g_upper && !g_symbols) ch = g_unichar_toupper(ch);
            char label[8] = {0};
            g_unichar_to_utf8(ch, label);
            gtk_button_set_label(GTK_BUTTON(button), label);
            gtk_widget_show(button);
            p = g_utf8_next_char(p);
        }
    }
}

static void keyboard_event(guint keyval) {
    GtkWidget *target = g_address_target ? GTK_WIDGET(g_entry) : GTK_WIDGET(g_view);
    GdkWindow *window = gtk_widget_get_window(target);
    if (!window) return;
    GdkKeymapKey *codes = NULL;
    gint count = 0;
    gdk_keymap_get_entries_for_keyval(gdk_keymap_get_for_display(gtk_widget_get_display(target)),
                                     keyval, &codes, &count);
    for (int type = GDK_KEY_PRESS; type <= GDK_KEY_RELEASE; ++type) {
        GdkEvent *event = gdk_event_new(type);
        event->key.window = g_object_ref(window);
        event->key.send_event = TRUE;
        event->key.keyval = keyval;
        event->key.string = g_strdup("");
        if (count) {
            event->key.hardware_keycode = codes[0].keycode;
            event->key.group = codes[0].group;
            if (codes[0].level == 1) event->key.state = GDK_SHIFT_MASK;
        }
        GdkSeat *seat = gdk_display_get_default_seat(gtk_widget_get_display(target));
        if (seat) gdk_event_set_device(event, gdk_seat_get_keyboard(seat));
        gtk_widget_event(target, event);
        gdk_event_free(event);
    }
    g_free(codes);
}

static void keyboard_key(GtkButton *button, gpointer data) {
    guint keyval = GPOINTER_TO_UINT(data);
    if (!keyval) keyval = gdk_unicode_to_keyval(g_utf8_get_char(gtk_button_get_label(button)));
    if (g_address_target) {
        if (keyval == GDK_KEY_Return) {
            gtk_widget_hide(g_keyboard);
            load_user_url(gtk_entry_get_text(g_entry));
        } else {
            GtkEditable *edit = GTK_EDITABLE(g_entry);
            gint start, end;
            if (gtk_editable_get_selection_bounds(edit, &start, &end)) {
                gtk_editable_delete_text(edit, start, end);
                gtk_editable_set_position(edit, start);
                if (keyval == GDK_KEY_BackSpace) return;
            }
            gint pos = gtk_editable_get_position(edit);
            if (keyval == GDK_KEY_BackSpace) {
                if (pos > 0) gtk_editable_delete_text(edit, pos - 1, pos);
            } else {
                char text[8] = {0};
                gint len = g_unichar_to_utf8(gdk_keyval_to_unicode(keyval), text);
                gtk_editable_insert_text(edit, text, len, &pos);
                gtk_editable_set_position(edit, pos);
            }
        }
    } else {
        keyboard_event(keyval);
    }
}

static void keyboard_action(GtkButton *button, gpointer data) {
    (void)button;
    switch (GPOINTER_TO_INT(data)) {
    case 0: g_upper = !g_upper; break;
    case 1: g_symbols = !g_symbols; break;
    default: gtk_widget_hide(g_keyboard); return;
    }
    keyboard_update();
}

static GtkWidget *keyboard_button(GtkWidget *row, const char *label, GCallback callback, gpointer data) {
    GtkWidget *button = gtk_button_new_with_label(label);
    gtk_style_context_add_class(gtk_widget_get_style_context(button), "osk-key");
    gtk_widget_set_can_focus(button, FALSE);
    gtk_box_pack_start(GTK_BOX(row), button, TRUE, TRUE, 0);
    g_signal_connect(button, "clicked", callback, data);
    return button;
}

static GtkWidget *keyboard_create(void) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    gtk_container_set_border_width(GTK_CONTAINER(box), 5);
    for (unsigned r = 0; r < 4; ++r) {
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 3);
        gtk_box_set_homogeneous(GTK_BOX(row), TRUE);
        gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 0);
        for (unsigned c = 0; c < 10; ++c)
            g_key_labels[r][c] = keyboard_button(row, "", G_CALLBACK(keyboard_key), NULL);
    }
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 3);
    gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 0);
    keyboard_button(row, "MAIUSC", G_CALLBACK(keyboard_action), GINT_TO_POINTER(0));
    keyboard_button(row, "#+=", G_CALLBACK(keyboard_action), GINT_TO_POINTER(1));
    keyboard_button(row, "SPAZIO", G_CALLBACK(keyboard_key), GUINT_TO_POINTER(GDK_KEY_space));
    keyboard_button(row, "CANC", G_CALLBACK(keyboard_key), GUINT_TO_POINTER(GDK_KEY_BackSpace));
    keyboard_button(row, "INVIO", G_CALLBACK(keyboard_key), GUINT_TO_POINTER(GDK_KEY_Return));
    keyboard_button(row, "CHIUDI", G_CALLBACK(keyboard_action), GINT_TO_POINTER(2));
    return box;
}

static void keyboard_show(gboolean address) {
    g_address_target = address;
    keyboard_update();
    gtk_widget_show(g_keyboard);
}

static gboolean on_address_tap(GtkWidget *widget, GdkEventButton *event, gpointer data) {
    (void)widget; (void)event; (void)data;
    keyboard_show(TRUE);
    return FALSE;
}

static int g_embed, g_editing;
static void embed_status_changed(void);
static void embed_editable(WebKitUserContentManager *content, WebKitJavascriptResult *result, gpointer data);

static void on_editable_changed(WebKitUserContentManager *content, WebKitJavascriptResult *result, gpointer data) {
    if (g_embed) { embed_editable(content, result, data); return; }
    (void)content; (void)data;
    JSCValue *value = webkit_javascript_result_get_js_value(result);
    if (jsc_value_is_boolean(value) && jsc_value_to_boolean(value)) {
        if (gtk_widget_has_focus(GTK_WIDGET(g_view))) keyboard_show(FALSE);
    } else if (!g_address_target) {
        gtk_widget_hide(g_keyboard);
    }
}

static void keyboard_watch_fields(WebKitUserContentManager *content) {
    const char *world = "psp-keyboard";
    static const char script[] =
        "(() => {"
        "const editable = e => e && !e.disabled && !e.readOnly && "
        "(e.isContentEditable || e.tagName === 'TEXTAREA' || "
        "(e.tagName === 'INPUT' && /^(text|search|email|url|tel|password|number)$/.test(e.type)));"
        "const notify = e => window.webkit.messageHandlers.pspEditable.postMessage(!!editable(e));"
        "document.addEventListener('focusin', e => notify(e.composedPath()[0]), true);"
        "document.addEventListener('click', e => notify(e.composedPath()[0]), true);"
        "document.addEventListener('focusout', () => setTimeout(() => {"
        "if (!editable(document.activeElement) && document.activeElement?.tagName !== 'IFRAME') notify(null);"
        "}, 0), true);"
        "})();";
    g_signal_connect(content, "script-message-received::pspEditable", G_CALLBACK(on_editable_changed), NULL);
    if (!webkit_user_content_manager_register_script_message_handler_in_world(content, "pspEditable", world))
        return;
    WebKitUserScript *watch = webkit_user_script_new_for_world(
        script, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START,
        world, NULL, NULL);
    webkit_user_content_manager_add_script(content, watch);
    webkit_user_script_unref(watch);
}

/* The MT6592 decodes H.264 in hardware (GStreamer element pspvdech264), VP9
 * and AV1 only run in software: like the h264ify extension, tell pages that
 * VP9/AV1 are not supported so YouTube & co. send H.264. Runs in the page's
 * own world, before its scripts. PSP_WEBKIT_H264=0 turns it off. */
static void prefer_h264(WebKitUserContentManager *content) {
    const char *helper = g_getenv("PSP_VDEC_HELPER") ? g_getenv("PSP_VDEC_HELPER") : "/system/bin/psp_vdec_helper";
    if (access(helper, X_OK) != 0 || g_strcmp0(g_getenv("PSP_VIDEO_HW"), "0") == 0 ||
        g_strcmp0(g_getenv("PSP_WEBKIT_H264"), "0") == 0)
        return;
    static const char script[] =
        "(() => {"
        "const no = /vp0?9|av0?1/i;"
        "for (const M of [window.MediaSource, window.ManagedMediaSource, window.WebKitMediaSource]) {"
        "if (!M || !M.isTypeSupported) continue;"
        "const f = M.isTypeSupported.bind(M);"
        "M.isTypeSupported = t => no.test(t) ? false : f(t);"
        "}"
        "const p = window.HTMLMediaElement && HTMLMediaElement.prototype;"
        "if (p && p.canPlayType) { const g = p.canPlayType; p.canPlayType = function (t) { return no.test(t) ? '' : g.call(this, t); }; }"
        "const mc = navigator.mediaCapabilities;"
        "if (mc && mc.decodingInfo) {"
        "const d = mc.decodingInfo.bind(mc);"
        "mc.decodingInfo = c => (c && c.video && no.test(c.video.contentType || '')) ?"
        " Promise.resolve({ supported: false, smooth: false, powerEfficient: false }) : d(c);"
        "}"
        "})();";
    WebKitUserScript *h264 = webkit_user_script_new(
        script, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, NULL, NULL);
    webkit_user_content_manager_add_script(content, h264);
    webkit_user_script_unref(h264);
}

static void on_entry_activate(GtkEntry *e, gpointer ud) {
    (void)ud;
    if (g_keyboard) gtk_widget_hide(g_keyboard);
    load_user_url(gtk_entry_get_text(e));
}

static void on_back(GtkButton *b, gpointer ud) {
    (void)b; (void)ud;
    if (webkit_web_view_can_go_back(g_view)) webkit_web_view_go_back(g_view);
}

static void on_fwd(GtkButton *b, gpointer ud) {
    (void)b; (void)ud;
    if (webkit_web_view_can_go_forward(g_view)) webkit_web_view_go_forward(g_view);
}

static void on_reload(GtkButton *b, gpointer ud) {
    (void)b; (void)ud;
    if (g_loading) webkit_web_view_stop_loading(g_view);
    else webkit_web_view_reload(g_view);
}

static void on_zoom(GtkButton *button, gpointer data) {
    (void)button;
    int direction = GPOINTER_TO_INT(data);
    double zoom = webkit_web_view_get_zoom_level(g_view);
    webkit_web_view_set_zoom_level(g_view, CLAMP(zoom + direction * 0.125, 0.75, 2.5));
}

static void on_close(GtkButton *b, gpointer ud) {
    (void)b; (void)ud;
    gtk_main_quit();
}

static void on_progress(WebKitWebView *v, GParamSpec *ps, gpointer ud) {
    (void)ps; (void)ud;
    if (!g_prog) return;
    gdouble p = webkit_web_view_get_estimated_load_progress(v);
    if (p < 0.05) p = 0.05;
    gtk_progress_bar_set_fraction(g_prog, p);
}

static void on_load_changed(WebKitWebView *v, WebKitLoadEvent ev, gpointer ud) {
    (void)ud;
    embed_status_changed();
    const char *uri = webkit_web_view_get_uri(v);
    fprintf(stderr, "[psp_webkit] load_changed ev=%d uri=%s\n", (int)ev, uri ? uri : "(null)");
    fflush(stderr);
    if (uri && g_entry && !g_str_has_prefix(uri, "about:"))
        gtk_entry_set_text(g_entry, uri);
    if (ev == WEBKIT_LOAD_STARTED) {
        if (g_keyboard) gtk_widget_hide(g_keyboard);
        g_loading = TRUE;
        if (g_btn_rel) gtk_button_set_label(GTK_BUTTON(g_btn_rel), "STOP");
        if (g_prog) {
            gtk_progress_bar_set_fraction(g_prog, 0.08);
            gtk_widget_show(GTK_WIDGET(g_prog));
        }
    } else if (ev == WEBKIT_LOAD_COMMITTED) {
        if (g_prog) gtk_progress_bar_set_fraction(g_prog, 0.45);
    } else if (ev == WEBKIT_LOAD_FINISHED) {
        g_loading = FALSE;
        g_editing = 0;
        if (g_btn_rel) gtk_button_set_label(GTK_BUTTON(g_btn_rel), "R");
        if (g_prog) {
            gtk_progress_bar_set_fraction(g_prog, 1.0);
            gtk_widget_hide(GTK_WIDGET(g_prog));
        }
    }
}

static gboolean on_load_failed(WebKitWebView *v, WebKitLoadEvent ev,
                               const gchar *uri, GError *err, gpointer ud) {
    (void)ev; (void)ud;
    fprintf(stderr, "[psp_webkit] load_failed uri=%s code=%d msg=%s\n",
            uri ? uri : "(null)", err ? err->code : -1, err ? err->message : "(none)");
    fflush(stderr);
    if (err && err->code == WEBKIT_NETWORK_ERROR_CANCELLED) return TRUE;
    gchar *html = g_markup_printf_escaped(
        "<html><body style='background:#0d1726;color:#eaf2ff;font-family:sans-serif;padding:32px'>"
        "<h2 style='color:#ff6b6b'>Impossibile caricare la pagina</h2>"
        "<p style='color:#9ec5fe;word-break:break-all'>%s</p>"
        "<p style='color:#ffd166'>Errore: %s</p>"
        "<p style='color:#8aa0bc'>Verifica che il Wi-Fi sia connesso, poi premi <b>R</b> per riprovare "
        "o <b>HOME</b> / <b>ESCI</b> per tornare alla XMB.</p>"
        "</body></html>",
        uri ? uri : "", err ? err->message : "Errore di rete");
    webkit_web_view_load_alternate_html(v, html, uri, NULL);
    g_free(html);
    return TRUE;
}

static int g_crash_retries = 0;

static void on_web_process_terminated(WebKitWebView *v,
                                      WebKitWebProcessTerminationReason reason,
                                      gpointer ud) {
    (void)ud;
    fprintf(stderr, "[psp_webkit] web_process_terminated reason=%d retries=%d\n", (int)reason, g_crash_retries);
    fflush(stderr);
    if (++g_crash_retries <= 2) {
        WebKitSettings *settings = webkit_web_view_get_settings(v);
        webkit_settings_set_enable_webgl(settings, FALSE);
        webkit_settings_set_hardware_acceleration_policy(settings, WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER);
        const char *uri = webkit_web_view_get_uri(v);
        if (uri && uri[0]) webkit_web_view_reload(v);
    }
}

static WebKitWebView *on_create(WebKitWebView *v, WebKitNavigationAction *act, gpointer ud) {
    (void)v; (void)ud;
    WebKitURIRequest *req = webkit_navigation_action_get_request(act);
    const char *uri = req ? webkit_uri_request_get_uri(req) : NULL;
    if (uri) webkit_web_view_load_uri(g_view, uri);
    return NULL; /* open popups in the same full-screen view */
}


/* ------------------------------------------------------------------------
 * Embedded mode (psp_webkit --embed URL): runs on Xvfb, whose screen the
 * phone UI copies into its own browser view. No GTK chrome here: the UI
 * draws the address bar, buttons and keyboard, and drives this process
 * with one-line commands on EMBED_CMD; page state goes to EMBED_STATUS.
 *   G url | B | F | R | D x y | M x y | U x y | S dy | T text | K BS|RET
 *   H height | Q          (x, y, dy, height in screen pixels)
 * ---------------------------------------------------------------------- */
#define EMBED_CMD    "/tmp/psp_web.cmd"
#define EMBED_STATUS "/tmp/psp_web.st"

static GtkWidget *g_win;
static int        g_scale = 2, g_status_seq;
static guint      g_status_idle;

static void embed_ensure_x11_focus(void) {
    if (!g_embed || !g_win) return;
    GdkWindow *gw = gtk_widget_get_window(g_win);
    if (!gw) return;
    Display *dpy = GDK_WINDOW_XDISPLAY(gw);
    Window xid = GDK_WINDOW_XID(gw);
    if (dpy && xid) {
        XSetInputFocus(dpy, xid, RevertToParent, CurrentTime);
        XFlush(dpy);
    }
    if (g_view && !gtk_widget_has_focus(GTK_WIDGET(g_view)))
        gtk_widget_grab_focus(GTK_WIDGET(g_view));
}

static gboolean embed_write_status(gpointer data) {
    (void)data;
    g_status_idle = 0;
    const char *uri = webkit_web_view_get_uri(g_view);
    const char *title = webkit_web_view_get_title(g_view);
    gchar *txt = g_strdup_printf(
        "seq=%d\nload=%d\nprog=%d\nedit=%d\nback=%d\nfwd=%d\nurl=%s\ntitle=%s\n",
        ++g_status_seq, g_loading ? 1 : 0,
        (int)(webkit_web_view_get_estimated_load_progress(g_view) * 100.0),
        g_editing, webkit_web_view_can_go_back(g_view) ? 1 : 0,
        webkit_web_view_can_go_forward(g_view) ? 1 : 0,
        uri ? uri : "", title ? title : "");
    for (char *c = txt; *c; c++) if (*c == '\r') *c = ' ';
    g_file_set_contents(EMBED_STATUS, txt, -1, NULL);
    g_free(txt);
    return G_SOURCE_REMOVE;
}

static void embed_status_changed(void) {
    if (g_embed && !g_status_idle) g_status_idle = g_timeout_add(60, embed_write_status, NULL);
}

static void embed_notify(GObject *o, GParamSpec *ps, gpointer d) {
    (void)o; (void)ps; (void)d;
    embed_status_changed();
}

static GdkDevice *embed_pointer(void) {
    GdkSeat *seat = gdk_display_get_default_seat(gdk_display_get_default());
    return seat ? gdk_seat_get_pointer(seat) : NULL;
}

static void embed_pointer_event(GdkEventType type, double x, double y) {
    GdkWindow *window = gtk_widget_get_window(GTK_WIDGET(g_view));
    if (!window) return;
    GdkEvent *ev = gdk_event_new(type);
    guint32 t = (guint32)(g_get_monotonic_time() / 1000);
    x /= g_scale; y /= g_scale;
    if (type == GDK_MOTION_NOTIFY) {
        ev->motion.window = g_object_ref(window);
        ev->motion.send_event = TRUE;
        ev->motion.time = t;
        ev->motion.x = ev->motion.x_root = x;
        ev->motion.y = ev->motion.y_root = y;
        ev->motion.state = GDK_BUTTON1_MASK;
    } else {
        ev->button.window = g_object_ref(window);
        ev->button.send_event = TRUE;
        ev->button.time = t;
        ev->button.x = ev->button.x_root = x;
        ev->button.y = ev->button.y_root = y;
        ev->button.button = 1;
        ev->button.state = type == GDK_BUTTON_RELEASE ? GDK_BUTTON1_MASK : 0;
    }
    GdkDevice *dev = embed_pointer();
    if (dev) gdk_event_set_device(ev, dev);
    gtk_main_do_event(ev);
    gdk_event_free(ev);
}

static void embed_scroll(double dy) {
    GdkWindow *window = gtk_widget_get_window(GTK_WIDGET(g_view));
    if (!window) return;
    GdkEvent *ev = gdk_event_new(GDK_SCROLL);
    ev->scroll.window = g_object_ref(window);
    ev->scroll.send_event = TRUE;
    ev->scroll.time = (guint32)(g_get_monotonic_time() / 1000);
    ev->scroll.x = ev->scroll.x_root = gtk_widget_get_allocated_width(GTK_WIDGET(g_view)) / 2.0;
    ev->scroll.y = ev->scroll.y_root = gtk_widget_get_allocated_height(GTK_WIDGET(g_view)) / 2.0;
    ev->scroll.direction = GDK_SCROLL_SMOOTH;
    ev->scroll.delta_y = dy / g_scale / 40.0;   /* WebKit: one delta unit = 40 px */
    GdkDevice *dev = embed_pointer();
    if (dev) gdk_event_set_device(ev, dev);
    gtk_main_do_event(ev);
    gdk_event_free(ev);
}

static gboolean embed_reveal_focus(gpointer d) {
    (void)d;
    webkit_web_view_evaluate_javascript(g_view,
        "document.activeElement && document.activeElement.scrollIntoView && "
        "document.activeElement.scrollIntoView({block:'center'})",
        -1, NULL, NULL, NULL, NULL, NULL);
    return G_SOURCE_REMOVE;
}

static void embed_command(char *line) {
    char *arg = line[0] && line[1] == ' ' ? line + 2 : line + 1;
    double x = 0, y = 0;
    switch (line[0]) {
    case 'G': load_user_url(arg); break;
    case 'B': if (webkit_web_view_can_go_back(g_view)) webkit_web_view_go_back(g_view); break;
    case 'F': if (webkit_web_view_can_go_forward(g_view)) webkit_web_view_go_forward(g_view); break;
    case 'R': on_reload(NULL, NULL); break;
    case 'D': case 'M': case 'U':
        if (sscanf(arg, "%lf %lf", &x, &y) == 2) {
            embed_ensure_x11_focus();
            if (line[0] == 'D') {
                embed_pointer_event(GDK_MOTION_NOTIFY, x, y);
                embed_pointer_event(GDK_BUTTON_PRESS, x, y);
            } else if (line[0] == 'M') {
                embed_pointer_event(GDK_MOTION_NOTIFY, x, y);
            } else {
                embed_pointer_event(GDK_BUTTON_RELEASE, x, y);
            }
        }
        break;
    case 'S': embed_scroll(atof(arg)); break;
    case 'T':
        g_address_target = FALSE;
        embed_ensure_x11_focus();
        for (const char *p = arg; *p; p = g_utf8_next_char(p))
            keyboard_event(gdk_unicode_to_keyval(g_utf8_get_char(p)));
        break;
    case 'K':
        g_address_target = FALSE;
        embed_ensure_x11_focus();
        keyboard_event(!strcmp(arg, "BS") ? GDK_KEY_BackSpace :
                       !strcmp(arg, "SP") ? GDK_KEY_space : GDK_KEY_Return);
        break;
    case 'H': {
        int h = atoi(arg);
        if (h > 64) {
            gtk_window_resize(GTK_WINDOW(g_win), 720 / g_scale, h / g_scale);
            g_timeout_add(250, embed_reveal_focus, NULL);
        }
        break;
    }
    case 'Q': gtk_main_quit(); break;
    }
}

static gboolean embed_cmd_ready(GIOChannel *ch, GIOCondition cond, gpointer d) {
    (void)cond; (void)d;
    gchar *line = NULL;
    gsize len = 0;
    while (g_io_channel_read_line(ch, &line, &len, NULL, NULL) == G_IO_STATUS_NORMAL && line) {
        g_strchomp(line);
        embed_command(line);
        g_free(line);
        line = NULL;
    }
    return G_SOURCE_CONTINUE;
}

static void embed_editable(WebKitUserContentManager *content, WebKitJavascriptResult *result, gpointer data) {
    (void)content; (void)data;
    JSCValue *value = webkit_javascript_result_get_js_value(result);
    g_editing = jsc_value_is_boolean(value) && jsc_value_to_boolean(value);
    embed_status_changed();
}

int main(int argc, char **argv) {
    gtk_init(&argc, &argv);
    if (argc > 1 && !strcmp(argv[1], "--embed")) {
        g_embed = 1;
        argv++; argc--;
        const char *sc = getenv("GDK_SCALE");
        if (sc && atoi(sc) > 0) g_scale = atoi(sc);
    }

    GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "PSP Browser");
    gtk_window_set_decorated(GTK_WINDOW(win), FALSE);
    {
        GdkScreen *scr = gdk_screen_get_default();
        int sw = scr ? gdk_screen_get_width(scr) : 720;
        int sh = scr ? gdk_screen_get_height(scr) : 1280;
        gtk_window_set_default_size(GTK_WINDOW(win), sw, sh);
        gtk_window_resize(GTK_WINDOW(win), sw, sh);
        gtk_window_move(GTK_WINDOW(win), 0, 0);
    }
    if (!g_embed)
        gtk_window_fullscreen(GTK_WINDOW(win));
    g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    /* Dark PSP-style toolbar + bright cyan loading progress bar CSS */
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
        "window, box { background-color: #0e1828; color: #eef6ff; }"
        "button { background: #1a2d4c; color: #eef6ff; border: 1px solid #4fa8e8; "
        "         border-radius: 6px; padding: 6px 14px; font-weight: bold; font-size: 16px; }"
        "button.osk-key { padding: 5px 3px; font-size: 15px; }"
        "button.exit-btn { background: #7a1f2b; border-color: #ff6b7a; }"
        "entry { background: #142238; color: #ffffff; border: 1px solid #4fa8e8; "
        "        border-radius: 6px; padding: 6px 10px; font-size: 19px; }"
        "progressbar trough { min-height: 6px; background: #102036; border: none; }"
        "progressbar progress { min-height: 6px; background: #38b6ff; border: none; }",
        -1, NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(),
        GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget *bar  = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(bar), 4);

    GtkWidget *btn_back = gtk_button_new_with_label("<");
    GtkWidget *btn_fwd  = gtk_button_new_with_label(">");
    g_btn_rel           = gtk_button_new_with_label("R");
    GtkWidget *btn_zoom_out = gtk_button_new_with_label("−");
    GtkWidget *btn_zoom_in = gtk_button_new_with_label("+");
    g_signal_connect(btn_zoom_out, "clicked", G_CALLBACK(on_zoom), GINT_TO_POINTER(-1));
    g_signal_connect(btn_zoom_in, "clicked", G_CALLBACK(on_zoom), GINT_TO_POINTER(1));
    GtkWidget *btn_exit = gtk_button_new_with_label("ESCI");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_exit), "exit-btn");
    GtkWidget *entry    = gtk_entry_new();
    g_entry = GTK_ENTRY(entry);
    g_signal_connect(entry, "button-release-event", G_CALLBACK(on_address_tap), NULL);

    GtkWidget *prog = gtk_progress_bar_new();
    g_prog = GTK_PROGRESS_BAR(prog);
    gtk_progress_bar_set_fraction(g_prog, 0.05);

    g_signal_connect(btn_back,  "clicked",  G_CALLBACK(on_back), NULL);
    g_signal_connect(btn_fwd,   "clicked",  G_CALLBACK(on_fwd), NULL);
    g_signal_connect(g_btn_rel, "clicked",  G_CALLBACK(on_reload), NULL);
    g_signal_connect(btn_exit,  "clicked",  G_CALLBACK(on_close), NULL);
    g_signal_connect(entry,     "activate", G_CALLBACK(on_entry_activate), NULL);

    gtk_box_pack_start(GTK_BOX(bar), btn_back,  FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), btn_fwd,   FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), g_btn_rel, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), entry,     TRUE,  TRUE,  0);
    gtk_box_pack_start(GTK_BOX(bar), btn_zoom_out, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), btn_zoom_in, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), btn_exit,  FALSE, FALSE, 0);

    WebKitWebsiteDataManager *dm = webkit_website_data_manager_new(
        "base-data-directory",  "/persist/apps/browser/data",
        "base-cache-directory", "/persist/apps/browser/cache",
        NULL);
    /* Cookies live only in memory unless given a file: logins and the
     * cookie banners' choices would be lost every time the browser closes. */
    webkit_cookie_manager_set_persistent_storage(
        webkit_website_data_manager_get_cookie_manager(dm),
        "/persist/apps/browser/data/cookies.sqlite",
        WEBKIT_COOKIE_PERSISTENT_STORAGE_SQLITE);
    webkit_cookie_manager_set_accept_policy(
        webkit_website_data_manager_get_cookie_manager(dm),
        WEBKIT_COOKIE_POLICY_ACCEPT_NO_THIRD_PARTY);
    WebKitWebContext *ctx = webkit_web_context_new_with_website_data_manager(dm);
    webkit_web_context_set_tls_errors_policy(ctx, WEBKIT_TLS_ERRORS_POLICY_IGNORE);

    g_view = WEBKIT_WEB_VIEW(webkit_web_view_new_with_context(ctx));
    g_signal_connect(g_view, "permission-request", G_CALLBACK(on_permission_request), NULL);
    g_geo_manager = webkit_web_context_get_geolocation_manager(ctx);
    g_signal_connect(g_geo_manager, "start", G_CALLBACK(on_geolocation_start), NULL);
    g_signal_connect(g_geo_manager, "stop", G_CALLBACK(on_geolocation_stop), NULL);
    keyboard_watch_fields(webkit_web_view_get_user_content_manager(g_view));
    prefer_h264(webkit_web_view_get_user_content_manager(g_view));
    webkit_web_view_set_zoom_level(g_view, 1.25);
    WebKitSettings *s = webkit_web_view_get_settings(g_view);
    webkit_settings_set_enable_javascript(s, TRUE);
    webkit_settings_set_auto_load_images(s, TRUE);
    gboolean use_gl = g_strcmp0(g_getenv("PSP_WEBKIT_GL"), "1") == 0;
    webkit_settings_set_enable_webgl(s, use_gl);
    webkit_settings_set_enable_smooth_scrolling(s, FALSE);
    webkit_settings_set_enable_html5_local_storage(s, TRUE);
    webkit_settings_set_hardware_acceleration_policy(s,
        use_gl ? WEBKIT_HARDWARE_ACCELERATION_POLICY_ALWAYS : WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER);
    webkit_settings_set_user_agent(s,
        "Mozilla/5.0 (Linux; Android 11; Mobile) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Mobile Safari/537.36");

    g_signal_connect(g_view, "notify::estimated-load-progress", G_CALLBACK(on_progress), NULL);
    g_signal_connect(g_view, "load-changed",           G_CALLBACK(on_load_changed), NULL);
    g_signal_connect(g_view, "load-failed",            G_CALLBACK(on_load_failed), NULL);
    g_signal_connect(g_view, "web-process-terminated", G_CALLBACK(on_web_process_terminated), NULL);
    g_signal_connect(g_view, "create",                 G_CALLBACK(on_create), NULL);

    if (g_embed) {
        /* Only the page: the phone UI draws everything else. */
        g_win = win;
        gtk_container_add(GTK_CONTAINER(win), GTK_WIDGET(g_view));
        g_signal_connect(g_view, "notify::uri", G_CALLBACK(embed_notify), NULL);
        g_signal_connect(g_view, "notify::title", G_CALLBACK(embed_notify), NULL);
        g_signal_connect(g_view, "notify::estimated-load-progress", G_CALLBACK(embed_notify), NULL);
        unlink(EMBED_CMD);
        mkfifo(EMBED_CMD, 0600);
        int cfd = open(EMBED_CMD, O_RDWR | O_NONBLOCK);   /* RDWR: never sees EOF */
        GIOChannel *ch = g_io_channel_unix_new(cfd);
        g_io_channel_set_encoding(ch, NULL, NULL);
        g_io_channel_set_flags(ch, G_IO_FLAG_NONBLOCK, NULL);
        g_io_add_watch(ch, G_IO_IN, embed_cmd_ready, NULL);
        gtk_widget_show_all(win);
        gtk_window_present(GTK_WINDOW(win));
        embed_ensure_x11_focus();
        webkit_web_view_set_zoom_level(g_view, 1.0);
        load_user_url((argc > 1 && argv[1][0]) ? argv[1] : "https://www.google.com/");
        embed_status_changed();
        gtk_main();
        unlink(EMBED_CMD);
        return 0;
    }
    gtk_box_pack_start(GTK_BOX(vbox), bar,               FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), prog,              FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), GTK_WIDGET(g_view), TRUE, TRUE, 0);
    g_keyboard = keyboard_create();
    gtk_box_pack_end(GTK_BOX(vbox), g_keyboard, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(win), vbox);
    gtk_widget_show_all(win);
    gtk_widget_hide(g_keyboard);

    const char *start_url = (argc > 1 && argv[1][0]) ? argv[1] : "https://www.google.com/";
    gtk_entry_set_text(g_entry, start_url);
    load_user_url(start_url);

    gtk_main();
    return 0;
}
