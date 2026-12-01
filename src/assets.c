#include "charter.h"

static GHashTable *icon_cache;

GdkTexture *app_load_icon(CharterApp *app, const char *name, int size) {
    (void)app;
    if (!icon_cache) icon_cache = g_hash_table_new_full(g_str_hash, g_str_equal,
                                                       g_free, g_object_unref);
    char *key = g_strdup_printf("%s:%d", name, size);
    GdkTexture *cached = g_hash_table_lookup(icon_cache, key);
    if (cached) { g_free(key); return cached; }
    char *resource = g_strconcat("/network/supers/charter/icons/", name, NULL);
    GError *error = NULL;
    GdkPixbuf *pixels = gdk_pixbuf_new_from_resource(resource, &error);
    g_free(resource);
    if (!pixels) {
        g_warning("Could not load Charter icon %s: %s", name, error->message);
        g_clear_error(&error);
        g_free(key);
        return NULL;
    }
    int width = gdk_pixbuf_get_width(pixels), height = gdk_pixbuf_get_height(pixels);
    if (MAX(width, height) > size) {
        double ratio = (double)size / MAX(width, height);
        GdkPixbuf *scaled = gdk_pixbuf_scale_simple(pixels, MAX(1, (int)(width * ratio)),
            MAX(1, (int)(height * ratio)), GDK_INTERP_HYPER);
        g_object_unref(pixels);
        pixels = scaled;
    }
    GdkTexture *texture = gdk_texture_new_for_pixbuf(pixels);
    g_object_unref(pixels);
    g_hash_table_insert(icon_cache, key, texture);
    return texture;
}

const char *app_icon_fallback(const char *name) {
    static const struct { const char *asset, *symbol; } icons[] = {
        {"home.png", "user-home-symbolic"},
        {"downloads.png", "folder-download-symbolic"},
        {"settings.png", "preferences-system-symbolic"},
        {"folder.png", "folder-symbolic"},
        {"add.png", "list-add-symbolic"},
        {"trash.png", "user-trash-symbolic"},
        {"pencil.png", "document-edit-symbolic"},
        {"refresh.png", "view-refresh-symbolic"},
        {"loop.png", "media-playlist-repeat-symbolic"},
        {"shuffle.png", "media-playlist-shuffle-symbolic"},
        {"smart.png", "media-playlist-shuffle-symbolic"},
        {"star.png", "starred-symbolic"},
        {"heart.png", "emblem-favorite-symbolic"},
        {"blacklist.png", "action-unavailable-symbolic"},
        {"close.png", "window-close-symbolic"},
        {"search.png", "system-search-symbolic"},
        {"youtube.png", "video-x-generic-symbolic"},
        {"charter.png", "application-x-executable-symbolic"}
    };
    for (guint i = 0; i < G_N_ELEMENTS(icons); i++)
        if (g_str_equal(name, icons[i].asset)) return icons[i].symbol;
    return "audio-x-generic-symbolic";
}
