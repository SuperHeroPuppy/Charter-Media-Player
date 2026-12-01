#include "charter.h"

/* Decode the shipped resources without starting GTK or opening a display.
   The test runs outside the source directory to catch loose-file dependencies. */
int main(void) {
    const char *names[] = {"charter.png", "home.png", "downloads.png", "settings.png",
        "folder.png", "add.png", "trash.png", "pencil.png", "refresh.png", "loop.png",
        "shuffle.png", "smart.png", "star.png", "heart.png", "blacklist.png", "musical.png",
        "close.png", "search.png", "youtube.png"};
    GHashTable *images = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (guint i = 0; i < G_N_ELEMENTS(names); i++) {
        GdkTexture *icon = app_load_icon(NULL, names[i], 24);
        g_assert_nonnull(icon);
        g_assert_true(icon == app_load_icon(NULL, names[i], 24));
        int width = gdk_texture_get_width(icon), height = gdk_texture_get_height(icon);
        g_assert_cmpint(width, >, 0);
        g_assert_cmpint(height, >, 0);
        g_assert_cmpint(width, <=, 24);
        g_assert_cmpint(height, <=, 24);
        gsize size = width * height * 4;
        guchar *pixels = g_malloc0(size);
        gdk_texture_download(icon, pixels, width * 4);
        gboolean visible = FALSE;
        for (gsize n = 3; n < size; n += 4) visible |= pixels[n] != 0;
        g_assert_true(visible);
        char *hash = g_compute_checksum_for_data(G_CHECKSUM_SHA256, pixels, size);
        g_assert_true(g_hash_table_add(images, hash));
        g_free(pixels);
        if (!g_str_equal(names[i], "musical.png"))
            g_assert_cmpstr(app_icon_fallback(names[i]), !=, "audio-x-generic-symbolic");
    }
    g_hash_table_unref(images);
    /* A large logical request must not enlarge an original 48px bitmap.
       The widget retains this source and performs the final render at display scale. */
    GdkTexture *source = app_load_icon(NULL, "loop.png", 256);
    g_assert_cmpint(gdk_texture_get_width(source), ==, 48);
    GBytes *setup = g_resources_lookup_data("/network/supers/charter/setup-downloads.sh",
                                           G_RESOURCE_LOOKUP_FLAGS_NONE, NULL);
    g_assert_nonnull(setup);
    gsize length;
    const char *script = g_bytes_get_data(setup, &length);
    g_assert_cmpuint(length, >, 1000);
    g_assert_true(g_utf8_validate(script, length, NULL));
    g_bytes_unref(setup);
    g_print("Passed: all 19 embedded icons decode, are distinct and visible, and need no asset folder; source icons are not enlarged.\n");
    return 0;
}
