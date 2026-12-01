#include "charter.h"
#include <string.h>

void app_playback_init(CharterApp *app);
void app_build_downloads(CharterApp *app);
void app_build_settings(CharterApp *app);

static CharterApp *current_app;

static void app_activate(GtkApplication *application, gpointer data) {
    (void)data;
    if (current_app) {
        gtk_window_present(GTK_WINDOW(current_app->window));
        return;
    }
    CharterApp *app = g_new0(CharterApp, 1);
    current_app = app;
    app->application = application;
    app_library_init(app);
    app_theme_init(app);
    app_build_ui(app);
    app_build_downloads(app);
    app_build_settings(app);
    app_load(app);
    gtk_range_set_value(GTK_RANGE(app->volume), app->volume_value);
    app_refresh_sidebar(app);
    app_update_player(app);
    app_playback_init(app);
    app_media_keys_init(app);
    gtk_window_present(GTK_WINDOW(app->window));
}

static void app_open(GApplication *application, GFile **files, gint count,
                     const char *hint, gpointer data) {
    (void)hint; (void)data;
    app_activate(GTK_APPLICATION(application), NULL);
    if (!count || !current_app) return;
    GFile *file = files[0];
    char *path = g_file_get_path(file);
    if (path && g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
        Track *track = g_new0(Track, 1);
        track->refs = 1;
        track->file = g_object_ref(file);
        track->uri = g_file_get_uri(file);
        char *base = g_file_get_basename(file);
        track->title = g_strdup(base ? base : "External media");
        char *dot = strrchr(track->title, '.');
        if (dot) *dot = 0;
        track->artist = g_strdup("External media");
        char *lower = g_ascii_strdown(base ? base : "", -1);
        track->video = g_str_has_suffix(lower, ".mp4") ||
            g_str_has_suffix(lower, ".mkv") || g_str_has_suffix(lower, ".webm") ||
            g_str_has_suffix(lower, ".mov") || g_str_has_suffix(lower, ".avi");
        g_ptr_array_add(current_app->external_tracks, track);
        app_play_track(current_app, track, FALSE);
        g_free(lower); g_free(base);
    }
    g_free(path);
}

int main(int argc, char **argv) {
    gst_init(&argc, &argv);
    GtkApplication *application = gtk_application_new("network.supers.charter",
                                                       G_APPLICATION_HANDLES_OPEN);
    g_signal_connect(application, "activate", G_CALLBACK(app_activate), NULL);
    g_signal_connect(application, "open", G_CALLBACK(app_open), NULL);
    int result = g_application_run(G_APPLICATION(application), argc, argv);
    if (current_app) {
        current_app->closing = TRUE;
        if (current_app->save_timer) {
            g_source_remove(current_app->save_timer);
            current_app->save_timer = 0;
        }
        if (current_app->tick_id) g_source_remove(current_app->tick_id);
        if (current_app->search_process) g_subprocess_force_exit(current_app->search_process);
        if (current_app->download_process) g_subprocess_force_exit(current_app->download_process);
        app_save(current_app);
    }
    g_object_unref(application);
    return result;
}
