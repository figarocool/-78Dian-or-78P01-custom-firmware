/*
 * psp_webkit.c - Full-featured HTML5/CSS3/JS/Images WebKitGTK 4.1 browser
 * for MUCH 78P01 PSP Phone OS (runs inside Xorg fbdev).
 */
#include <gtk/gtk.h>
#include <webkit2/webkit2.h>
#include <string.h>

static WebKitWebView  *g_view;
static GtkEntry       *g_entry;
static GtkProgressBar *g_prog;
static GtkWidget      *g_btn_rel;
static gboolean        g_loading = FALSE;

static void load_user_url(const char *raw) {
    if (!raw || !raw[0]) return;
    if (g_str_has_prefix(raw, "http://") || g_str_has_prefix(raw, "https://")) {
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

static void on_entry_activate(GtkEntry *e, gpointer ud) {
    (void)ud;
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
    const char *uri = webkit_web_view_get_uri(v);
    fprintf(stderr, "[psp_webkit] load_changed ev=%d uri=%s\n", (int)ev, uri ? uri : "(null)");
    fflush(stderr);
    if (uri && g_entry && !g_str_has_prefix(uri, "about:"))
        gtk_entry_set_text(g_entry, uri);
    if (ev == WEBKIT_LOAD_STARTED) {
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
    gchar *html = g_strdup_printf(
        "<html><body style='background:#0d1726;color:#eaf2ff;font-family:sans-serif;padding:32px'>"
        "<h2 style='color:#ff6b6b'>Impossibile caricare la pagina</h2>"
        "<p style='color:#9ec5fe;word-break:break-all'>%s</p>"
        "<p style='color:#ffd166'>Errore: %s</p>"
        "<p style='color:#8aa0bc'>Verifica che il Wi-Fi sia connesso, poi premi <b>R</b> per riprovare "
        "o <b>HOME</b> / <b>ESCI</b> per tornare alla XMB.</p>"
        "</body></html>",
        uri ? uri : "", err ? err->message : "Errore di rete");
    webkit_web_view_load_html(v, html, uri);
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

int main(int argc, char **argv) {
    gtk_init(&argc, &argv);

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
    gtk_window_fullscreen(GTK_WINDOW(win));
    g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    /* Dark PSP-style toolbar + bright cyan loading progress bar CSS */
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
        "window, box { background-color: #0e1828; color: #eef6ff; }"
        "button { background: #1a2d4c; color: #eef6ff; border: 1px solid #4fa8e8; "
        "         border-radius: 6px; padding: 6px 14px; font-weight: bold; font-size: 16px; }"
        "button.exit-btn { background: #7a1f2b; border-color: #ff6b7a; }"
        "entry { background: #142238; color: #ffffff; border: 1px solid #4fa8e8; "
        "        border-radius: 6px; padding: 6px 10px; font-size: 15px; }"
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
    GtkWidget *btn_exit = gtk_button_new_with_label("ESCI");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_exit), "exit-btn");
    GtkWidget *entry    = gtk_entry_new();
    g_entry = GTK_ENTRY(entry);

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
    gtk_box_pack_start(GTK_BOX(bar), btn_exit,  FALSE, FALSE, 0);

    WebKitWebsiteDataManager *dm = webkit_website_data_manager_new(
        "base-data-directory",  "/persist/apps/browser/data",
        "base-cache-directory", "/persist/apps/browser/cache",
        NULL);
    WebKitWebContext *ctx = webkit_web_context_new_with_website_data_manager(dm);
    webkit_web_context_set_tls_errors_policy(ctx, WEBKIT_TLS_ERRORS_POLICY_IGNORE);

    g_view = WEBKIT_WEB_VIEW(webkit_web_view_new_with_context(ctx));
    WebKitSettings *s = webkit_web_view_get_settings(g_view);
    webkit_settings_set_enable_javascript(s, TRUE);
    webkit_settings_set_auto_load_images(s, TRUE);
    webkit_settings_set_enable_webgl(s, FALSE);
    webkit_settings_set_enable_smooth_scrolling(s, FALSE);
    webkit_settings_set_enable_html5_local_storage(s, TRUE);
    webkit_settings_set_hardware_acceleration_policy(s,
        WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER);
    webkit_settings_set_user_agent(s,
        "Mozilla/5.0 (Linux; Android 11; Mobile) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Mobile Safari/537.36");

    g_signal_connect(g_view, "notify::estimated-load-progress", G_CALLBACK(on_progress), NULL);
    g_signal_connect(g_view, "load-changed",           G_CALLBACK(on_load_changed), NULL);
    g_signal_connect(g_view, "load-failed",            G_CALLBACK(on_load_failed), NULL);
    g_signal_connect(g_view, "web-process-terminated", G_CALLBACK(on_web_process_terminated), NULL);
    g_signal_connect(g_view, "create",                 G_CALLBACK(on_create), NULL);

    gtk_box_pack_start(GTK_BOX(vbox), bar,               FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), prog,              FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), GTK_WIDGET(g_view), TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(win), vbox);
    gtk_widget_show_all(win);

    const char *start_url = (argc > 1 && argv[1][0]) ? argv[1] : "https://www.google.com/";
    gtk_entry_set_text(g_entry, start_url);
    load_user_url(start_url);

    gtk_main();
    return 0;
}
