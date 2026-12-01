#include "charter.h"
#include <string.h>

#define PLAYER "org.mpris.MediaPlayer2.Player"
#define ROOT "org.mpris.MediaPlayer2"
#define OBJECT_PATH "/org/mpris/MediaPlayer2"

static const char xml[] =
    "<node><interface name='org.mpris.MediaPlayer2'>"
    "<method name='Raise'/><method name='Quit'/>"
    "<property name='CanQuit' type='b' access='read'/>"
    "<property name='CanRaise' type='b' access='read'/>"
    "<property name='HasTrackList' type='b' access='read'/>"
    "<property name='Identity' type='s' access='read'/>"
    "<property name='DesktopEntry' type='s' access='read'/>"
    "<property name='SupportedUriSchemes' type='as' access='read'/>"
    "<property name='SupportedMimeTypes' type='as' access='read'/>"
    "</interface><interface name='org.mpris.MediaPlayer2.Player'>"
    "<method name='Next'/><method name='Previous'/><method name='Pause'/>"
    "<method name='PlayPause'/><method name='Stop'/><method name='Play'/>"
    "<method name='Seek'><arg type='x' direction='in'/></method>"
    "<method name='SetPosition'><arg type='o' direction='in'/><arg type='x' direction='in'/></method>"
    "<method name='OpenUri'><arg type='s' direction='in'/></method>"
    "<signal name='Seeked'><arg type='x'/></signal>"
    "<property name='PlaybackStatus' type='s' access='read'/>"
    "<property name='LoopStatus' type='s' access='readwrite'/>"
    "<property name='Rate' type='d' access='readwrite'/>"
    "<property name='Shuffle' type='b' access='readwrite'/>"
    "<property name='Metadata' type='a{sv}' access='read'/>"
    "<property name='Volume' type='d' access='readwrite'/>"
    "<property name='Position' type='x' access='read'/>"
    "<property name='MinimumRate' type='d' access='read'/>"
    "<property name='MaximumRate' type='d' access='read'/>"
    "<property name='CanGoNext' type='b' access='read'/>"
    "<property name='CanGoPrevious' type='b' access='read'/>"
    "<property name='CanPlay' type='b' access='read'/>"
    "<property name='CanPause' type='b' access='read'/>"
    "<property name='CanSeek' type='b' access='read'/>"
    "<property name='CanControl' type='b' access='read'/></interface></node>";

static char *track_id(CharterApp *app) {
    if (!app->current) return g_strdup("/org/mpris/MediaPlayer2/TrackList/NoTrack");
    char *hash = g_compute_checksum_for_string(G_CHECKSUM_SHA256, app->current->uri, -1);
    char *id = g_strconcat("/org/mpris/MediaPlayer2/track/t", hash, NULL);
    g_free(hash);
    return id;
}

static GVariant *metadata(CharterApp *app) {
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE_VARDICT);
    if (app->current) {
        char *id = track_id(app);
        g_variant_builder_add(&builder, "{sv}", "mpris:trackid", g_variant_new_object_path(id));
        g_variant_builder_add(&builder, "{sv}", "xesam:title", g_variant_new_string(app->current->title));
        const char *artists[] = {app->current->artist, NULL};
        g_variant_builder_add(&builder, "{sv}", "xesam:artist", g_variant_new_strv(artists, -1));
        g_variant_builder_add(&builder, "{sv}", "xesam:url", g_variant_new_string(app->current->uri));
        if (app->stream) g_variant_builder_add(&builder, "{sv}", "mpris:length",
            g_variant_new_int64(gtk_media_stream_get_duration(app->stream)));
        char *hash = g_compute_checksum_for_string(G_CHECKSUM_SHA256, app->current->uri, -1);
        char *name = g_strconcat(hash, ".png", NULL);
        char *path = g_build_filename(app->data_dir, "cache", "covers", name, NULL);
        if (g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
            char *uri = g_filename_to_uri(path, NULL, NULL);
            if (uri) g_variant_builder_add(&builder, "{sv}", "mpris:artUrl", g_variant_new_string(uri));
            g_free(uri);
        }
        g_free(id); g_free(hash); g_free(name); g_free(path);
    }
    return g_variant_builder_end(&builder);
}

static GVariant *get_property(GDBusConnection *connection, const char *sender,
    const char *path, const char *interface, const char *name, GError **error,
    gpointer data) {
    (void)connection; (void)sender; (void)path; (void)error;
    CharterApp *app = data;
    if (g_strcmp0(interface, ROOT) == 0) {
        if (!strcmp(name, "Identity")) return g_variant_new_string("Charter Media Player");
        if (!strcmp(name, "DesktopEntry")) return g_variant_new_string("charter-media-player");
        if (!strcmp(name, "SupportedUriSchemes")) {
            const char *schemes[] = {"file", NULL};
            return g_variant_new_strv(schemes, -1);
        }
        if (!strcmp(name, "SupportedMimeTypes")) {
            const char *types[] = {"audio/mpeg", "audio/mp4", "audio/flac", "audio/ogg", "audio/x-wav", "video/mp4", "video/webm", NULL};
            return g_variant_new_strv(types, -1);
        }
        return g_variant_new_boolean(strcmp(name, "HasTrackList") != 0);
    }
    if (!strcmp(name, "Metadata")) return metadata(app);
    if (!strcmp(name, "PlaybackStatus")) return g_variant_new_string(!app->stream ? "Stopped" :
        gtk_media_stream_get_playing(app->stream) ? "Playing" : "Paused");
    if (!strcmp(name, "LoopStatus")) return g_variant_new_string(app->repeat ? "Track" : "None");
    if (!strcmp(name, "Volume")) return g_variant_new_double(app->volume_value);
    if (!strcmp(name, "Position")) return g_variant_new_int64(app->stream ? gtk_media_stream_get_timestamp(app->stream) : 0);
    if (!strcmp(name, "Rate") || !strcmp(name, "MinimumRate") || !strcmp(name, "MaximumRate")) return g_variant_new_double(1);
    if (!strcmp(name, "Shuffle")) return g_variant_new_boolean(app->shuffle != SHUFFLE_OFF);
    if (!strcmp(name, "CanControl")) return g_variant_new_boolean(TRUE);
    if (!strcmp(name, "CanGoNext")) return g_variant_new_boolean(app->tracks->len || app->manual_queue->len);
    if (!strcmp(name, "CanGoPrevious")) return g_variant_new_boolean(app->history->len > 0);
    if (!strcmp(name, "CanSeek")) return g_variant_new_boolean(app->stream && gtk_media_stream_is_seekable(app->stream));
    return g_variant_new_boolean(app->stream != NULL);
}

static gboolean set_property(GDBusConnection *connection, const char *sender,
    const char *path, const char *interface, const char *name, GVariant *value,
    GError **error, gpointer data) {
    (void)connection; (void)sender; (void)path; (void)interface; (void)error;
    CharterApp *app = data;
    if (!strcmp(name, "Volume")) gtk_range_set_value(GTK_RANGE(app->volume), CLAMP(g_variant_get_double(value), 0, 1));
    else if (!strcmp(name, "LoopStatus")) {
        app->repeat = !strcmp(g_variant_get_string(value, NULL), "Track");
        if (app->stream) gtk_media_stream_set_loop(app->stream, app->repeat);
    } else if (!strcmp(name, "Shuffle")) {
        app->shuffle = g_variant_get_boolean(value) ? SHUFFLE_STANDARD : SHUFFLE_OFF;
        g_ptr_array_set_size(app->history, 0);
        if (app->current) g_ptr_array_add(app->history, app->current);
        app->history_cursor = 0;
        g_ptr_array_set_size(app->recent_artists, 0);
        app_rebuild_queue(app);
    } else if (strcmp(name, "Rate")) return FALSE;
    app_save_later(app);
    app_update_player(app);
    return TRUE;
}

static void method_call(GDBusConnection *connection, const char *sender,
    const char *path, const char *interface, const char *method,
    GVariant *parameters, GDBusMethodInvocation *invocation, gpointer data) {
    (void)connection; (void)sender; (void)path; (void)interface;
    CharterApp *app = data;
    if (!strcmp(method, "Raise")) gtk_window_present(GTK_WINDOW(app->window));
    else if (!strcmp(method, "Quit")) g_application_quit(G_APPLICATION(app->application));
    else if (!strcmp(method, "Next")) app_play_next(app);
    else if (!strcmp(method, "Previous")) app_play_previous(app);
    else if (!strcmp(method, "PlayPause")) app_toggle_play(app);
    else if (!strcmp(method, "Pause") && app->stream) gtk_media_stream_pause(app->stream);
    else if (!strcmp(method, "Play") && app->stream && !gtk_media_stream_get_playing(app->stream)) app_toggle_play(app);
    else if (!strcmp(method, "Stop") && app->stream) {
        gtk_media_stream_pause(app->stream);
        gtk_media_stream_seek(app->stream, 0);
    } else if ((!strcmp(method, "Seek") || !strcmp(method, "SetPosition")) && app->stream) {
        gint64 position = 0;
        gboolean valid = TRUE;
        if (!strcmp(method, "Seek")) {
            g_variant_get(parameters, "(x)", &position);
            position += gtk_media_stream_get_timestamp(app->stream);
        } else {
            const char *requested;
            g_variant_get(parameters, "(&ox)", &requested, &position);
            char *current = track_id(app);
            valid = !strcmp(requested, current);
            g_free(current);
        }
        gint64 duration = gtk_media_stream_get_duration(app->stream);
        if (valid && gtk_media_stream_is_seekable(app->stream)) {
            position = MAX((gint64)0, position);
            if (duration > 0) position = MIN(position, duration);
            gtk_media_stream_seek(app->stream, position);
            g_dbus_connection_emit_signal(app->media_bus, NULL, OBJECT_PATH, PLAYER,
                "Seeked", g_variant_new("(x)", position), NULL);
        }
    } else if (!strcmp(method, "OpenUri")) {
        const char *uri;
        g_variant_get(parameters, "(&s)", &uri);
        if (g_str_has_prefix(uri, "file://")) {
            GFile *file = g_file_new_for_uri(uri);
            g_application_open(G_APPLICATION(app->application), &file, 1, "");
            g_object_unref(file);
        }
    }
    app_update_player(app);
    g_dbus_method_invocation_return_value(invocation, NULL);
}

void app_media_keys_update(CharterApp *app) {
    if (!app->media_bus) return;
    GVariantBuilder changed, invalid;
    g_variant_builder_init(&changed, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_init(&invalid, G_VARIANT_TYPE_STRING_ARRAY);
    const char *properties[] = {"PlaybackStatus", "LoopStatus", "Shuffle", "Metadata", "Volume", "CanPlay", "CanPause", "CanSeek", "CanGoNext", "CanGoPrevious"};
    for (guint i = 0; i < G_N_ELEMENTS(properties); i++)
        g_variant_builder_add(&changed, "{sv}", properties[i],
            get_property(NULL, NULL, NULL, PLAYER, properties[i], NULL, app));
    g_dbus_connection_emit_signal(app->media_bus, NULL, OBJECT_PATH,
        "org.freedesktop.DBus.Properties", "PropertiesChanged",
        g_variant_new("(sa{sv}as)", PLAYER, &changed, &invalid), NULL);
}

void app_media_keys_init(CharterApp *app) {
    GDBusConnection *bus = g_application_get_dbus_connection(G_APPLICATION(app->application));
    if (!bus) return;
    GDBusNodeInfo *info = g_dbus_node_info_new_for_xml(xml, NULL);
    if (!info) return;
    static const GDBusInterfaceVTable table = {method_call, get_property, set_property, {0}};
    gboolean registered = TRUE;
    for (guint i = 0; info->interfaces[i]; i++)
        registered &= g_dbus_connection_register_object(bus, OBJECT_PATH,
            info->interfaces[i], &table, app, NULL, NULL) != 0;
    if (registered) {
        app->media_bus = bus;
        g_bus_own_name_on_connection(bus, "org.mpris.MediaPlayer2.Charter",
            G_BUS_NAME_OWNER_FLAGS_NONE, NULL, NULL, NULL, NULL);
        app_media_keys_update(app);
    }
    g_dbus_node_info_unref(info);
}
