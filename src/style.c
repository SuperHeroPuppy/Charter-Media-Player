#include "charter.h"

static char *theme_blend(const char *from, const char *to, int percent) {
    GdkRGBA a, b;
    gdk_rgba_parse(&a, from);
    gdk_rgba_parse(&b, to);
    CGapiColor result = cgapi_color_blend(
        (CGapiColor){a.red * 255, a.green * 255, a.blue * 255, 255},
        (CGapiColor){b.red * 255, b.green * 255, b.blue * 255, 255}, percent);
    return g_strdup_printf("#%02X%02X%02X", result.red, result.green, result.blue);
}

char *app_theme_stylesheet(CharterApp *app) {
    const char *const *c = (const char *const *)app->theme_colors;
    char *starred = theme_blend(c[0], c[6], 13);
    char *active = theme_blend(c[2], c[6], 22);
    GString *css = g_string_new(NULL);
    g_string_append_printf(css,
        ".media-row.starred-row { background:%s; box-shadow:inset 3px 0 %s; }"
        "listview.charter-list row:selected .media-row { background:transparent; }"
        "window { background:%s; color:%s; font:14px '%s'; }"
        ".main-page,listview.charter-list { background:%s; }"
        ".sidebar { background:%s; border-right:1px solid %s; }"
        ".brand-title { font-size:16px; font-weight:700; }"
        ".brand-subtitle,.page-subtitle,.media-count,.media-artist,.player-artist,"
        ".card-note { color:%s; font-size:12px; }"
        ".sidebar-heading { font-size:11px; font-weight:700; color:%s; }"
        ".page-title { font-size:22px; font-weight:700; }"
        ".page-subtitle { margin-top:1px; }"
        "button { background:%s; color:%s; border:1px solid %s; border-radius:4px;"
        " min-height:22px; padding:6px 12px; box-shadow:none; text-shadow:none; }"
        "button:hover { background:%s; border-color:%s; }"
        "button:active { background:%s; }"
        "button:disabled { opacity:.45; }"
        "button label { font-weight:600; }"
        "entry,searchentry { background:%s; color:%s; caret-color:%s;"
        " border:1px solid %s; border-radius:4px; min-height:24px; padding:6px 10px; }"
        "entry text,searchentry text { color:%s; }"
        "entry:focus-within,searchentry:focus-within { border-color:%s; }"
        "button.suggested-action { background:%s; border-color:%s; color:%s; }"
        "button.suggested-action:hover { background:%s; }"
        "button.suggested-action:active { background:%s; }",
        starred, c[6], c[0], c[3], app->theme_font ? app->theme_font : "Sans", c[0], c[1], c[12],
        c[4], c[13], c[2], c[3], c[12], c[10], c[5], c[11],
        c[2], c[3], c[3], c[5], c[3], c[6], c[6], c[6], c[16], c[14], c[15]);
    g_string_append_printf(css,
        "button.nav-button,button.playlist-nav { background:transparent;"
        " border:1px solid transparent; border-left:3px solid transparent;"
        " min-height:24px; padding:8px 12px; }"
        "button.nav-button:hover,button.playlist-nav:hover { background:%s; }"
        "button.nav-button.active-nav,button.playlist-nav.active-nav {"
        " background:%s; border-left-color:%s; }"
        ".library-toolbar button { padding:7px 12px; }"
        ".list-header { background:%s; color:%s; font-size:12px; font-weight:600;"
        " min-height:24px; padding:0; }"
        "listview.charter-list row { background:%s; border:0; border-bottom:1px solid %s;"
        " padding:0; min-height:56px; }"
        "listview.charter-list row:hover { background:%s; }"
        "listview.charter-list row:selected { background:%s; border-left:3px solid %s; }"
        "listview.charter-list row:not(:selected) { border-left:3px solid transparent; }"
        ".media-row { padding:0; min-height:56px; }"
        ".media-title,.player-title { font-weight:700; }"
        ".media-detail { color:%s; font-size:11px; }"
        ".media-row.blacklisted-row { background:%s; }"
        ".cover-placeholder { background:%s; color:%s; border-radius:4px; }"
        ".media-row .cover-placeholder { background:transparent; }"
        "button.icon-button { background:transparent; border:1px solid transparent;"
        " min-width:20px; min-height:20px; padding:5px; }"
        "button.icon-button:hover { background:%s; }"
        "button.icon-button.active-action { background:alpha(%s,.28); }"
        "button.icon-button.blacklisted-action { background:%s; }",
        c[10], c[10], c[6], c[17], c[4], c[0], c[12], c[9], c[7], c[6],
        c[13], c[21], c[2], c[3], c[10], c[6], c[20]);
    g_string_append_printf(css,
        ".player-bar { background:%s; border-top:1px solid %s; padding:0; }"
        ".player-title { font-size:14px; }"
        ".player-time { color:%s; font-size:11px; }"
        "button.transport-button { min-width:26px; min-height:26px; padding:4px; }"
        "button.transport-button.play-control { min-width:34px; min-height:34px; }"
        "button.transport-button.active-control { background:%s; border-color:%s; }"
        ".smart-shuffle { color:%s; }"
        "scale { margin:0; padding:0; min-height:24px; }"
        "scale trough { background:%s; border:0; min-height:4px; border-radius:2px; }"
        "scale highlight { background:%s; border:0; min-height:4px; border-radius:2px; }"
        "scale slider { background:%s; border:0; box-shadow:none;"
        " min-width:10px; min-height:10px; border-radius:50%%; margin:-3px 0; }"
        ".settings-card,.download-card { background:%s; border:1px solid %s;"
        " border-radius:6px; padding:16px; }"
        ".download-card { background:%s; }"
        ".search-result { background:%s; border-radius:4px; padding:8px; }"
        ".card-title { font-size:16px; font-weight:700; }"
        ".charter-menu contents { background:%s; color:%s; padding:6px;"
        " border:1px solid %s; border-radius:6px; box-shadow:0 3px 12px alpha(black,.25); }"
        "button.menu-item { background:transparent; border:0; min-height:22px; padding:6px 10px; }"
        "button.menu-item label { font-weight:400; }"
        "button.menu-item:hover { background:%s; }"
        "separator { background:%s; min-height:1px; margin:4px 0; }"
        ".charter-video { background:#000; }",
        c[18], c[19], c[4], active, c[6], c[6], c[22], c[6], c[3],
        c[8], c[12], c[9], c[2], c[8], c[3], c[5], c[10], c[12]);
    g_free(starred); g_free(active);
    return g_string_free(css, FALSE);
}

void app_apply_theme(CharterApp *app) {
    char *css = app_theme_stylesheet(app);
    if (!app->css_provider) {
        app->css_provider = gtk_css_provider_new();
        gtk_style_context_add_provider_for_display(gdk_display_get_default(),
            GTK_STYLE_PROVIDER(app->css_provider), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }
    gtk_css_provider_load_from_string(app->css_provider, css);
    g_free(css);
}
