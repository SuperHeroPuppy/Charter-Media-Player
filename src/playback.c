#include "charter.h"

static gboolean track_allowed(CharterApp *app, Track *track) {
    if (!track || !g_file_query_exists(track->file, NULL)) return FALSE;
    if (app->playback_playlist) {
        return playlist_contains(app->playback_playlist, track->uri) &&
            !g_hash_table_contains(app->playback_playlist->blacklist, track->uri);
    }
    return !track->blacklisted;
}

static gboolean video_close_request(GtkWindow *window, gpointer data) {
    CharterApp *app = data;
    if (app->stream && app->current && app->current->video)
        gtk_media_stream_pause(app->stream);
    gtk_widget_set_visible(GTK_WIDGET(window), FALSE);
    app_update_player(app);
    return TRUE;
}

static void video_fullscreen(GtkButton *button, gpointer data) {
    (void)button;
    CharterApp *app = data;
    if (gtk_window_is_fullscreen(GTK_WINDOW(app->video_window))) {
        gtk_window_unfullscreen(GTK_WINDOW(app->video_window));
        gtk_widget_set_visible(gtk_window_get_titlebar(GTK_WINDOW(app->video_window)), TRUE);
    } else {
        gtk_window_fullscreen(GTK_WINDOW(app->video_window));
        gtk_widget_set_visible(gtk_window_get_titlebar(GTK_WINDOW(app->video_window)), FALSE);
    }
}

static void video_pressed(GtkGestureClick *gesture, int presses,
                           double x, double y, gpointer data) {
    (void)gesture; (void)x; (void)y;
    if (presses == 2) video_fullscreen(NULL, data);
}

static gboolean video_key(GtkEventControllerKey *keys, guint key,
                           guint code, GdkModifierType state, gpointer data) {
    (void)keys; (void)code; (void)state;
    CharterApp *app = data;
    if (key == GDK_KEY_F11 || key == GDK_KEY_f) {
        video_fullscreen(NULL, app); return TRUE;
    }
    if (key == GDK_KEY_Escape) {
        gtk_window_unfullscreen(GTK_WINDOW(app->video_window));
        gtk_widget_set_visible(gtk_window_get_titlebar(GTK_WINDOW(app->video_window)), TRUE);
        return TRUE;
    }
    if (key == GDK_KEY_space) { app_toggle_play(app); return TRUE; }
    return FALSE;
}

void app_show_video(CharterApp *app, gboolean show) {
    if (!show) {
        if (app->video_window) gtk_widget_set_visible(app->video_window, FALSE);
        if (app->video_widget) gtk_video_set_media_stream(GTK_VIDEO(app->video_widget), NULL);
        return;
    }
    if (!app->video_window) {
        app->video_window = gtk_window_new();
        gtk_window_set_title(GTK_WINDOW(app->video_window), "Charter Media Player - Video");
        gtk_window_set_default_size(GTK_WINDOW(app->video_window), 960, 540);
        gtk_window_set_transient_for(GTK_WINDOW(app->video_window), GTK_WINDOW(app->window));
        GtkWidget *header = gtk_header_bar_new();
        GtkWidget *fullscreen = gtk_button_new_from_icon_name("view-fullscreen-symbolic");
        gtk_widget_set_tooltip_text(fullscreen, "Fullscreen (F11)");
        g_signal_connect(fullscreen, "clicked", G_CALLBACK(video_fullscreen), app);
        gtk_header_bar_pack_end(GTK_HEADER_BAR(header), fullscreen);
        gtk_window_set_titlebar(GTK_WINDOW(app->video_window), header);
        app->video_widget = gtk_video_new();
        gtk_widget_add_css_class(app->video_widget, "charter-video");
        gtk_window_set_child(GTK_WINDOW(app->video_window), app->video_widget);
        g_signal_connect(app->video_window, "close-request",
                         G_CALLBACK(video_close_request), app);
        GtkGesture *click = gtk_gesture_click_new();
        gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_PRIMARY);
        g_signal_connect(click, "pressed", G_CALLBACK(video_pressed), app);
        gtk_widget_add_controller(app->video_widget, GTK_EVENT_CONTROLLER(click));
        GtkEventController *keys = gtk_event_controller_key_new();
        g_signal_connect(keys, "key-pressed", G_CALLBACK(video_key), app);
        gtk_widget_add_controller(app->video_window, keys);
    }
    gtk_video_set_media_stream(GTK_VIDEO(app->video_widget), app->stream);
    gtk_window_present(GTK_WINDOW(app->video_window));
}

static void format_time(gint64 microseconds, char *buffer, gsize length) {
    if (microseconds < 0) microseconds = 0;
    gint64 seconds = microseconds / G_USEC_PER_SEC;
    g_snprintf(buffer, length, "%" G_GINT64_FORMAT ":%02" G_GINT64_FORMAT,
               seconds / 60, seconds % 60);
}

static gboolean playback_tick(gpointer data) {
    CharterApp *app = data;
    if (app->closing) return G_SOURCE_REMOVE;
    if (!app->stream) return G_SOURCE_CONTINUE;
    gint64 elapsed = gtk_media_stream_get_timestamp(app->stream);
    gint64 duration = gtk_media_stream_get_duration(app->stream);
    char value[40];
    format_time(elapsed, value, sizeof(value));
    gtk_label_set_text(GTK_LABEL(app->time_elapsed), value);
    format_time(duration, value, sizeof(value));
    gtk_label_set_text(GTK_LABEL(app->time_duration), value);
    if (!app->dragging_seek && duration > 0) {
        app->updating_seek = TRUE;
        gtk_range_set_range(GTK_RANGE(app->seek), 0, duration / (double)G_USEC_PER_SEC);
        gtk_range_set_value(GTK_RANGE(app->seek), elapsed / (double)G_USEC_PER_SEC);
        app->updating_seek = FALSE;
    }
    if (gtk_media_stream_get_error(app->stream))
        gtk_label_set_text(GTK_LABEL(app->player_artist),
                           "Could not decode this media. Install the needed GStreamer codec.");
    return G_SOURCE_CONTINUE;
}

void app_update_player(CharterApp *app) {
    if (!app->player_title) return;
    if (app->current) {
        gtk_label_set_text(GTK_LABEL(app->player_title), app->current->title);
        gtk_label_set_text(GTK_LABEL(app->player_artist), app->current->artist);
        app_artwork_set(app->player_cover, app->current->cover);
        app_artwork_placeholder(app, app->player_cover, app->current->video);
        gtk_widget_set_tooltip_text(app->player_title, app->current->title);
        gtk_widget_set_tooltip_text(app->player_artist, app->current->artist);
    } else {
        gtk_label_set_text(GTK_LABEL(app->player_title), "Nothing playing");
        gtk_label_set_text(GTK_LABEL(app->player_artist), "Your library is ready.");
        app_artwork_set(app->player_cover, NULL);
        app_artwork_placeholder(app, app->player_cover, FALSE);
        gtk_widget_set_tooltip_text(app->player_title, NULL);
        gtk_widget_set_tooltip_text(app->player_artist, NULL);
        gtk_label_set_text(GTK_LABEL(app->time_elapsed), "0:00");
        gtk_label_set_text(GTK_LABEL(app->time_duration), "0:00");
        app->updating_seek = TRUE;
        gtk_range_set_value(GTK_RANGE(app->seek), 0);
        app->updating_seek = FALSE;
    }
    gboolean playing = app->stream && gtk_media_stream_get_playing(app->stream);
    app_icon_set(app, app->play_image, playing ? "pause" : "play");
    gtk_widget_set_sensitive(app->play_button, app->stream != NULL ||
        (app->selection && g_list_model_get_n_items(G_LIST_MODEL(app->selection)) > 0));
    if (app->repeat) gtk_widget_add_css_class(app->loop_button, "active-control");
    else gtk_widget_remove_css_class(app->loop_button, "active-control");
    if (app->shuffle != SHUFFLE_OFF)
        gtk_widget_add_css_class(app->shuffle_button, "active-control");
    else gtk_widget_remove_css_class(app->shuffle_button, "active-control");
    gtk_widget_set_tooltip_text(app->shuffle_button,
        app->shuffle == SHUFFLE_SMART ? "Smart Shuffle" :
        app->shuffle == SHUFFLE_STANDARD ? "Shuffle" : "Shuffle off");
    app_icon_set(app, app->shuffle_image,
        app->shuffle == SHUFFLE_SMART ? "smart.png" : "shuffle.png");
    if (app->shuffle == SHUFFLE_SMART)
        gtk_widget_add_css_class(app->shuffle_image, "smart-shuffle");
    else gtk_widget_remove_css_class(app->shuffle_image, "smart-shuffle");
    char *volume = g_strdup_printf("%.0f%%", app->volume_value * 100);
    gtk_label_set_text(GTK_LABEL(app->volume_text), volume);
    g_free(volume);
    app_media_keys_update(app);
}

static void stream_state_changed(GObject *object, GParamSpec *parameter, gpointer data) {
    (void)parameter;
    CharterApp *app = data;
    if (GTK_MEDIA_STREAM(object) != app->stream) return;
    if (app->stream && gtk_media_stream_get_ended(app->stream) && !app->repeat)
        app_play_next(app);
    else app_update_player(app);
}

void app_play_track(CharterApp *app, Track *track, gboolean preserve_context) {
    if (!track) return;
    if (!preserve_context)
        app->playback_playlist = app->page == PAGE_PLAYLIST ? app->active_playlist : NULL;
    if (!preserve_context) g_ptr_array_remove(app->manual_queue, track);
    if (app->stream) {
        GtkMediaStream *old = g_steal_pointer(&app->stream);
        gtk_media_stream_pause(old);
        if (app->video_widget) gtk_video_set_media_stream(GTK_VIDEO(app->video_widget), NULL);
        g_object_unref(old);
    }
    app->current = track;
    app->stream = GTK_MEDIA_STREAM(gtk_media_file_new_for_file(track->file));
    gtk_media_stream_set_volume(app->stream, app->volume_value);
    gtk_media_stream_set_loop(app->stream, app->repeat);
    g_signal_connect(app->stream, "notify::playing", G_CALLBACK(stream_state_changed), app);
    g_signal_connect(app->stream, "notify::ended", G_CALLBACK(stream_state_changed), app);
    g_signal_connect(app->stream, "notify::duration", G_CALLBACK(stream_state_changed), app);
    g_signal_connect(app->stream, "notify::seekable", G_CALLBACK(stream_state_changed), app);
    if (track->video) app_show_video(app, TRUE);
    else app_show_video(app, FALSE);
    gtk_media_stream_play(app->stream);
    if (!preserve_context) {
        if (app->history_cursor + 1 < app->history->len)
            g_ptr_array_set_size(app->history, app->history_cursor + 1);
        g_ptr_array_add(app->history, track);
        app->history_cursor = app->history->len - 1;
    }
    if (track->artist && *track->artist) {
        g_ptr_array_add(app->recent_artists, g_strdup(track->artist));
        if (app->recent_artists->len > 5)
            g_ptr_array_remove_index(app->recent_artists, 0);
    }
    if (!preserve_context) app_rebuild_queue(app);
    app_update_player(app);
}

void app_toggle_play(CharterApp *app) {
    if (!app->stream) {
        if (!app->selection) return;
        GtkBitset *selected = gtk_selection_model_get_selection(GTK_SELECTION_MODEL(app->selection));
        guint position = gtk_bitset_is_empty(selected) ? 0 : gtk_bitset_get_minimum(selected);
        gtk_bitset_unref(selected);
        GObject *item = g_list_model_get_item(G_LIST_MODEL(app->selection), position);
        if (item) {
            Track *track = g_object_get_data(item, "charter-track");
            if (track) app_play_track(app, track, FALSE);
            g_object_unref(item);
        }
        return;
    }
    if (gtk_media_stream_get_playing(app->stream)) gtk_media_stream_pause(app->stream);
    else {
        if (gtk_media_stream_get_ended(app->stream)) gtk_media_stream_seek(app->stream, 0);
        gtk_media_stream_play(app->stream);
    }
    app_update_player(app);
}

void app_queue_track(CharterApp *app, Track *track, gboolean next) {
    if (!track) return;
    g_ptr_array_remove(app->manual_queue, track);
    g_ptr_array_remove(app->automatic_queue, track);
    if (next) g_ptr_array_insert(app->manual_queue, 0, track);
    else g_ptr_array_add(app->manual_queue, track);
    app_refilter(app);
    app_update_count(app);
}

static gboolean recent_artist(GPtrArray *recent, const char *artist) {
    for (guint i = 0; i < recent->len; i++)
        if (g_ascii_strcasecmp(g_ptr_array_index(recent, i), artist) == 0)
            return TRUE;
    return FALSE;
}

void app_rebuild_queue(CharterApp *app) {
    g_ptr_array_set_size(app->automatic_queue, 0);
    GPtrArray *source = g_ptr_array_new();
    if (app->playback_playlist) {
        for (guint i = 0; i < app->playback_playlist->uris->len; i++) {
            Track *track = app_find_track(app, g_ptr_array_index(app->playback_playlist->uris, i));
            if (track) g_ptr_array_add(source, track);
        }
    } else for (guint i = 0; i < app->tracks->len; i++)
        g_ptr_array_add(source, g_ptr_array_index(app->tracks, i));
    guint start = 0;
    for (guint i = 0; i < source->len; i++)
        if (g_ptr_array_index(source, i) == app->current) { start = i + 1; break; }
    GPtrArray *candidates = g_ptr_array_new();
    for (guint offset = 0; offset < source->len; offset++) {
        Track *track = g_ptr_array_index(source, (start + offset) % source->len);
        if (track != app->current && track_allowed(app, track) &&
            !g_ptr_array_find(app->manual_queue, track, NULL))
            g_ptr_array_add(candidates, track);
    }
    GPtrArray *recent = g_ptr_array_new_with_free_func(g_free);
    for (guint i = 0; i < app->recent_artists->len; i++)
        g_ptr_array_add(recent, g_strdup(g_ptr_array_index(app->recent_artists, i)));
    while (candidates->len) {
        guint index = 0;
        if (app->shuffle != SHUFFLE_OFF) {
            GArray *preferred = g_array_new(FALSE, FALSE, sizeof(guint));
            if (app->shuffle == SHUFFLE_SMART) {
                for (guint i = 0; i < candidates->len; i++) {
                    Track *track = g_ptr_array_index(candidates, i);
                    if (!recent_artist(recent, track->artist)) g_array_append_val(preferred, i);
                }
            }
            index = preferred->len ? g_array_index(preferred, guint,
                g_random_int_range(0, preferred->len)) :
                (guint)g_random_int_range(0, candidates->len);
            g_array_unref(preferred);
        }
        Track *track = g_ptr_array_index(candidates, index);
        g_ptr_array_add(app->automatic_queue, track);
        g_ptr_array_add(recent, g_strdup(track->artist));
        if (recent->len > 5) g_ptr_array_remove_index(recent, 0);
        g_ptr_array_remove_index(candidates, index);
    }
    g_ptr_array_unref(recent); g_ptr_array_unref(candidates); g_ptr_array_unref(source);
    app_refilter(app);
}

void app_play_next(CharterApp *app) {
    if (app->history_cursor + 1 < app->history->len) {
        app->history_cursor++;
        app_play_track(app, g_ptr_array_index(app->history, app->history_cursor), TRUE);
        return;
    }
    Track *track = NULL;
    if (app->manual_queue->len) {
        track = g_ptr_array_index(app->manual_queue, 0);
        g_ptr_array_remove_index(app->manual_queue, 0);
    } else {
        if (!app->automatic_queue->len) app_rebuild_queue(app);
        if (app->automatic_queue->len) {
            track = g_ptr_array_index(app->automatic_queue, 0);
            g_ptr_array_remove_index(app->automatic_queue, 0);
        }
    }
    if (!track) { if (app->stream) gtk_media_stream_pause(app->stream); return; }
    app_play_track(app, track, TRUE);
    g_ptr_array_add(app->history, track);
    app->history_cursor = app->history->len - 1;
    app_refilter(app);
    app_update_count(app);
}

void app_play_previous(CharterApp *app) {
    if (app->history_cursor > 0 && app->history->len) {
        app->history_cursor--;
        app_play_track(app, g_ptr_array_index(app->history, app->history_cursor), TRUE);
    } else if (app->stream) gtk_media_stream_seek(app->stream, 0);
}

void app_playback_init(CharterApp *app) {
    app->tick_id = g_timeout_add(250, playback_tick, app);
}
