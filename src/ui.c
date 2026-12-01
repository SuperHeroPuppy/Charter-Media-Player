#include "charter.h"
#include "layout.h"
#include <string.h>

typedef struct {
    CharterApp *app;
    Track *track;
    GtkWidget *box, *cover, *title, *detail, *artist;
    GtkWidget *star, *heart, *blacklist, *queue, *folder, *trash;
} MediaRow;

static GHashTable *visible_rows;
static void media_render(MediaRow *row);

static GtkWidget *icon_image(CharterApp *app, const char *name, int size) {
    return app_icon_widget(app, name, size);
}

static GtkWidget *icon_button(CharterApp *app, const char *icon, const char *tip) {
    GtkWidget *button = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(button), icon_image(app, icon, 20));
    gtk_widget_set_tooltip_text(button, tip);
    gtk_widget_add_css_class(button, "icon-button");
    gtk_widget_set_valign(button, GTK_ALIGN_CENTER);
    return button;
}

static GtkWidget *text_icon_button(CharterApp *app, const char *icon,
                                    const char *text) {
    GtkWidget *button = gtk_button_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(box), icon_image(app, icon, 17));
    GtkWidget *label = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    gtk_box_append(GTK_BOX(box), label);
    gtk_button_set_child(GTK_BUTTON(button), box);
    gtk_widget_add_css_class(button, "charter-button");
    return button;
}

static GtkWidget *label(const char *text, const char *css_class) {
    GtkWidget *widget = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(widget), 0);
    gtk_label_set_ellipsize(GTK_LABEL(widget), PANGO_ELLIPSIZE_END);
    if (css_class) gtk_widget_add_css_class(widget, css_class);
    return widget;
}

static void clear_box(GtkWidget *box) {
    GtkWidget *child = gtk_widget_get_first_child(box);
    while (child) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_box_remove(GTK_BOX(box), child);
        child = next;
    }
}

static gboolean filtered_item(gpointer item, gpointer data) {
    CharterApp *app = data;
    Track *track = g_object_get_data(G_OBJECT(item), "charter-track");
    if (!track) return FALSE;
    if (app->queue_view && app->page == PAGE_LIBRARY) {
        gboolean queued = FALSE;
        for (guint i = 0; i < app->manual_queue->len; i++)
            queued |= g_ptr_array_index(app->manual_queue, i) == track;
        for (guint i = 0; i < app->automatic_queue->len; i++)
            queued |= g_ptr_array_index(app->automatic_queue, i) == track;
        if (!queued) return FALSE;
    } else if (app->page == PAGE_PLAYLIST && app->active_playlist &&
               !playlist_contains(app->active_playlist, track->uri)) return FALSE;
    const char *query = app->search ? gtk_editable_get_text(GTK_EDITABLE(app->search)) : "";
    if (!query || !*query) return TRUE;
    char *folded_query = g_utf8_casefold(query, -1);
    char *folded_title = g_utf8_casefold(track->title, -1);
    char *folded_artist = g_utf8_casefold(track->artist, -1);
    gboolean match = strstr(folded_title, folded_query) != NULL ||
                     strstr(folded_artist, folded_query) != NULL;
    g_free(folded_query); g_free(folded_title); g_free(folded_artist);
    return match;
}

static int track_position(GPtrArray *items, Track *track) {
    for (guint i = 0; i < items->len; i++)
        if (g_ptr_array_index(items, i) == track) return (int)i;
    return G_MAXINT;
}

static int playlist_position(Playlist *playlist, const char *uri) {
    if (!playlist) return G_MAXINT;
    for (guint i = 0; i < playlist->uris->len; i++)
        if (g_strcmp0(g_ptr_array_index(playlist->uris, i), uri) == 0)
            return (int)i;
    return G_MAXINT;
}

static int queue_position(CharterApp *app, Track *track) {
    int manual = track_position(app->manual_queue, track);
    if (manual != G_MAXINT) return manual;
    int automatic = track_position(app->automatic_queue, track);
    return automatic == G_MAXINT ? G_MAXINT : (int)app->manual_queue->len + automatic;
}

static GtkOrdering compare_items(gconstpointer left, gconstpointer right,
                                 gpointer data) {
    CharterApp *app = data;
    Track *a = g_object_get_data(G_OBJECT(left), "charter-track");
    Track *b = g_object_get_data(G_OBJECT(right), "charter-track");
    int a_pos = app->queue_view ? queue_position(app, a) :
        app->page == PAGE_PLAYLIST ? playlist_position(app->active_playlist, a->uri) :
        track_position(app->tracks, a);
    int b_pos = app->queue_view ? queue_position(app, b) :
        app->page == PAGE_PLAYLIST ? playlist_position(app->active_playlist, b->uri) :
        track_position(app->tracks, b);
    return a_pos < b_pos ? GTK_ORDERING_SMALLER :
           a_pos > b_pos ? GTK_ORDERING_LARGER : GTK_ORDERING_EQUAL;
}

void app_refilter(CharterApp *app) {
    if (app->filter) gtk_filter_changed(GTK_FILTER(app->filter),
                                       GTK_FILTER_CHANGE_DIFFERENT);
    if (app->sorter) gtk_sorter_changed(GTK_SORTER(app->sorter),
                                       GTK_SORTER_CHANGE_DIFFERENT);
    app_update_count(app);
}

void app_update_count(CharterApp *app) {
    if (!app->count_label || !app->filter_model) return;
    guint count = g_list_model_get_n_items(G_LIST_MODEL(app->filter_model));
    gboolean queue = app->queue_view && app->page == PAGE_LIBRARY;
    char *text = g_strdup_printf("%u %s%s", count,
        queue ? "queued item" : "media item", count == 1 ? "" : "s");
    gtk_label_set_text(GTK_LABEL(app->count_label), text);
    g_free(text);
    if (app->play_button && !app->stream) gtk_widget_set_sensitive(app->play_button, count > 0);
    if (app->empty_state) {
        const char *query = gtk_editable_get_text(GTK_EDITABLE(app->search));
        gboolean liked = app->page == PAGE_PLAYLIST && app->active_playlist == app->liked_playlist;
        gtk_label_set_text(GTK_LABEL(app->empty_title), query && *query ? "No matching media" :
            queue ? "Your queue is empty" : liked ? "No liked songs yet" :
            app->page == PAGE_PLAYLIST ? "This playlist is empty" : "Your library is empty");
        gtk_label_set_text(GTK_LABEL(app->empty_hint), query && *query ? "Try a different title or artist." :
            queue ? "Play a song, or right-click media to add it to the queue." :
            liked ? "Use the heart beside a song to find it here." :
            app->page == PAGE_PLAYLIST ? "Right-click a song in your library to add it here." :
            "Import audio or video to get started.");
        gtk_widget_set_visible(app->empty_state, count == 0);
    }
}

void app_update_track_row(CharterApp *app, Track *track) {
    MediaRow *row = visible_rows ? g_hash_table_lookup(visible_rows, track) : NULL;
    if (row) media_render(row);
    const char *query = app->search ? gtk_editable_get_text(GTK_EDITABLE(app->search)) : "";
    if ((query && *query) ||
        (app->page == PAGE_PLAYLIST && app->active_playlist == app->liked_playlist))
        app_refilter(app);
}

static GPtrArray *selected_tracks(CharterApp *app) {
    GPtrArray *selected = g_ptr_array_new();
    GtkSelectionModel *model = GTK_SELECTION_MODEL(app->selection);
    guint n = g_list_model_get_n_items(G_LIST_MODEL(model));
    for (guint i = 0; i < n; i++) {
        if (!gtk_selection_model_is_selected(model, i)) continue;
        GObject *item = g_list_model_get_item(G_LIST_MODEL(model), i);
        Track *track = g_object_get_data(item, "charter-track");
        if (track) g_ptr_array_add(selected, track);
        g_object_unref(item);
    }
    return selected;
}

static void delete_response(GtkDialog *dialog, int response, gpointer data) {
    CharterApp *app = data;
    if (response == GTK_RESPONSE_ACCEPT) {
        GPtrArray *selected = g_object_get_data(G_OBJECT(dialog), "selected");
        app_remove_tracks(app, selected);
    }
    gtk_window_destroy(GTK_WINDOW(dialog));
}

static void confirm_delete(CharterApp *app, Track *single) {
    GPtrArray *selected = single ? g_ptr_array_new() : selected_tracks(app);
    if (single) g_ptr_array_add(selected, single);
    if (!selected->len) { g_ptr_array_unref(selected); return; }
    char *message = g_strdup_printf("Delete %u selected media item%s from Charter?\n"
        "Files imported into Charter's Music folder will also be deleted.",
        selected->len, selected->len == 1 ? "" : "s");
    GtkWidget *dialog = gtk_message_dialog_new(GTK_WINDOW(app->window), GTK_DIALOG_MODAL,
        GTK_MESSAGE_WARNING, GTK_BUTTONS_NONE, "%s", message);
    g_free(message);
    gtk_dialog_add_buttons(GTK_DIALOG(dialog), "Cancel", GTK_RESPONSE_CANCEL,
                           "Delete", GTK_RESPONSE_ACCEPT, NULL);
    g_object_set_data_full(G_OBJECT(dialog), "selected", selected,
                           (GDestroyNotify)g_ptr_array_unref);
    g_signal_connect(dialog, "response", G_CALLBACK(delete_response), app);
    gtk_window_present(GTK_WINDOW(dialog));
}

static void action_star(GtkButton *button, gpointer data) {
    MediaRow *row = data;
    (void)button;
    if (!row->track) return;
    row->track->starred = !row->track->starred;
    app_save(row->app);
    app_update_track_row(row->app, row->track);
}

static void action_heart(GtkButton *button, gpointer data) {
    MediaRow *row = data;
    (void)button;
    if (!row->track) return;
    CharterApp *app = row->app;
    Track *track = track_ref(row->track);
    track->liked = !track->liked;
    if (track->liked) playlist_add(app->liked_playlist, track->uri);
    else playlist_remove(app->liked_playlist, track->uri);
    app_save(app);
    app_update_track_row(app, track);
    if (app->playback_playlist == app->liked_playlist) app_rebuild_queue(app);
    track_unref(track);
}

static void action_blacklist(GtkButton *button, gpointer data) {
    MediaRow *row = data;
    (void)button;
    if (!row->track) return;
    CharterApp *app = row->app;
    Track *track = track_ref(row->track);
    if (app->page == PAGE_PLAYLIST && app->active_playlist) {
        GHashTable *blocked = app->active_playlist->blacklist;
        if (!g_hash_table_remove(blocked, track->uri))
            g_hash_table_add(blocked, g_strdup(track->uri));
    } else track->blacklisted = !track->blacklisted;
    app_save(app);
    app_update_track_row(app, track);
    app_rebuild_queue(app);
    track_unref(track);
}

static void action_queue(GtkButton *button, gpointer data) {
    MediaRow *row = data;
    (void)button;
    if (row->track) app_queue_track(row->app, row->track, FALSE);
}

static void action_folder(GtkButton *button, gpointer data) {
    MediaRow *row = data;
    (void)button;
    if (!row->track) return;
    GFile *folder = g_file_get_parent(row->track->file);
    if (folder) {
        char *uri = g_file_get_uri(folder);
        g_app_info_launch_default_for_uri(uri, NULL, NULL);
        g_free(uri); g_object_unref(folder);
    }
}

static void action_delete(GtkButton *button, gpointer data) {
    MediaRow *row = data;
    (void)button;
    if (!row->track) return;
    CharterApp *app = row->app;
    if (app->page == PAGE_PLAYLIST && app->active_playlist) {
        if (app->active_playlist == app->liked_playlist) {
            action_heart(NULL, row);
            return;
        }
        playlist_remove(app->active_playlist, row->track->uri);
        app_save(app); app_rebuild_queue(app); app_refilter(app);
    } else confirm_delete(app, row->track);
}

static void popover_closed(GtkPopover *popover, gpointer data) {
    (void)data;
    gtk_widget_unparent(GTK_WIDGET(popover));
}

typedef struct { CharterApp *app; Track *track; GtkWidget *popover; char *action; } MenuAction;

static void menu_action_free(gpointer pointer, GClosure *closure) {
    (void)closure;
    MenuAction *action = pointer;
    track_unref(action->track);
    g_free(action->action);
    g_free(action);
}

static void menu_action_clicked(GtkButton *button, gpointer data) {
    (void)button;
    MenuAction *action = data;
    GtkWidget *popover = g_object_ref(action->popover);
    CharterApp *app = action->app;
    Track *track = action->track;
    if (g_strcmp0(action->action, "next") == 0) app_queue_track(app, track, TRUE);
    else if (g_strcmp0(action->action, "queue") == 0) app_queue_track(app, track, FALSE);
    else if (g_strcmp0(action->action, "unqueue") == 0) {
        g_ptr_array_remove(app->manual_queue, track);
        g_ptr_array_remove(app->automatic_queue, track);
        app_refilter(app);
    } else if (g_strcmp0(action->action, "blacklist") == 0) {
        if (app->page == PAGE_PLAYLIST && app->active_playlist) {
            GHashTable *blocked = app->active_playlist->blacklist;
            if (!g_hash_table_remove(blocked, track->uri))
                g_hash_table_add(blocked, g_strdup(track->uri));
        } else track->blacklisted = !track->blacklisted;
        app_save(app); app_rebuild_queue(app); app_update_track_row(app, track);
    } else if (g_strcmp0(action->action, "delete") == 0) confirm_delete(app, track);
    else if (g_strcmp0(action->action, "remove_playlist") == 0 && app->active_playlist) {
        playlist_remove(app->active_playlist, track->uri);
        app_save(app); app_rebuild_queue(app); app_refilter(app);
    } else if (g_str_has_prefix(action->action, "playlist:")) {
        Playlist *playlist = app_find_playlist(app, action->action + 9);
        if (playlist) { playlist_add(playlist, track->uri); app_save(app); app_rebuild_queue(app); }
    }
    gtk_popover_popdown(GTK_POPOVER(popover));
    g_object_unref(popover);
}

static void popover_item(GtkWidget *box, GtkWidget *popover, CharterApp *app,
                         Track *track, const char *text, const char *action_name) {
    GtkWidget *button = gtk_button_new();
    GtkWidget *caption = label(text, NULL);
    gtk_button_set_child(GTK_BUTTON(button), caption);
    gtk_widget_add_css_class(button, "menu-item");
    gtk_box_append(GTK_BOX(box), button);
    MenuAction *action = g_new0(MenuAction, 1);
    action->app = app; action->track = track_ref(track);
    action->popover = popover; action->action = g_strdup(action_name);
    g_signal_connect_data(button, "clicked", G_CALLBACK(menu_action_clicked), action,
                          menu_action_free, 0);
}

static void row_context_pressed(GtkGestureClick *gesture, int presses,
                                double x, double y, gpointer data) {
    (void)gesture; (void)presses;
    MediaRow *row = data;
    if (!row->track) return;
    GtkWidget *popover = gtk_popover_new();
    GtkWidget *items = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_size_request(items, 220, -1);
    gtk_widget_add_css_class(popover, "charter-menu");
    gtk_popover_set_child(GTK_POPOVER(popover), items);
    gtk_widget_set_parent(popover, row->box);
    GdkRectangle rect = { (int)x, (int)y, 1, 1 };
    gtk_popover_set_pointing_to(GTK_POPOVER(popover), &rect);
    popover_item(items, popover, row->app, row->track, "Queue next", "next");
    popover_item(items, popover, row->app, row->track, "Add to queue", "queue");
    popover_item(items, popover, row->app, row->track, "Remove from queue", "unqueue");
    gboolean blocked = row->app->page == PAGE_PLAYLIST && row->app->active_playlist
        ? g_hash_table_contains(row->app->active_playlist->blacklist, row->track->uri)
        : row->track->blacklisted;
    gtk_box_append(GTK_BOX(items), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    popover_item(items, popover, row->app, row->track,
        blocked ? "Allow automatic playback" : "Blacklist automatic playback",
        "blacklist");
    for (guint i = 0; i < row->app->playlists->len; i++) {
        Playlist *playlist = g_ptr_array_index(row->app->playlists, i);
        char *text = g_strdup_printf("Add to %s", playlist->name);
        char *action = g_strdup_printf("playlist:%s", playlist->name);
        popover_item(items, popover, row->app, row->track, text, action);
        g_free(text); g_free(action);
    }
    if (row->app->page == PAGE_PLAYLIST && row->app->active_playlist &&
        row->app->active_playlist != row->app->liked_playlist)
        popover_item(items, popover, row->app, row->track,
                     "Remove from this playlist", "remove_playlist");
    popover_item(items, popover, row->app, row->track, "Delete from library", "delete");
    g_signal_connect(popover, "closed", G_CALLBACK(popover_closed), NULL);
    gtk_popover_popup(GTK_POPOVER(popover));
}

static GtkWidget *row_button(CharterApp *app, GtkWidget *actions,
                             const char *icon, const char *tip,
                             GCallback callback, MediaRow *row) {
    GtkWidget *button = icon_button(app, icon, tip);
    gtk_box_append(GTK_BOX(actions), button);
    g_signal_connect(button, "clicked", callback, row);
    return button;
}

static GdkContentProvider *row_drag_prepare(GtkDragSource *source,
                                           double x, double y, gpointer data) {
    (void)source; (void)y;
    MediaRow *row = data;
    if (!row->track || x > gtk_widget_get_width(row->box) - 248) return NULL;
    CharterApp *app = row->app;
    GPtrArray *selected = selected_tracks(app);
    if (!g_ptr_array_find(selected, row->track, NULL)) {
        g_ptr_array_set_size(selected, 0);
        g_ptr_array_add(selected, row->track);
    }
    g_ptr_array_set_size(app->drag_tracks, 0);
    for (guint i = 0; i < selected->len; i++)
        g_ptr_array_add(app->drag_tracks, track_ref(g_ptr_array_index(selected, i)));
    g_ptr_array_unref(selected);
    return gdk_content_provider_new_typed(G_TYPE_STRING, "charter-media-selection");
}

static void row_drag_end(GtkDragSource *source, GdkDrag *drag,
                         gboolean delete_data, gpointer data) {
    (void)source; (void)drag; (void)delete_data;
    MediaRow *row = data;
    g_ptr_array_set_size(row->app->drag_tracks, 0);
}

static void move_tracks_before(GPtrArray *order, GPtrArray *moving, Track *target) {
    GPtrArray *removed = g_ptr_array_new();
    for (guint i = 0; i < order->len;) {
        Track *track = g_ptr_array_index(order, i);
        if (g_ptr_array_find(moving, track, NULL))
            g_ptr_array_add(removed, g_ptr_array_steal_index(order, i));
        else i++;
    }
    guint index = order->len;
    g_ptr_array_find(order, target, &index);
    for (guint i = 0; i < removed->len; i++)
        g_ptr_array_insert(order, index + i, g_ptr_array_index(removed, i));
    g_ptr_array_unref(removed);
}

typedef struct { GtkAdjustment *adjustment; double value; } ScrollRestore;
static gboolean restore_scroll(gpointer data) {
    ScrollRestore *restore = data;
    gtk_adjustment_set_value(restore->adjustment, restore->value);
    g_object_unref(restore->adjustment);
    g_free(restore);
    return G_SOURCE_REMOVE;
}

static gboolean row_drop(GtkDropTarget *drop, const GValue *value,
                          double x, double y, gpointer data) {
    (void)drop; (void)x; (void)y;
    MediaRow *row = data;
    CharterApp *app = row->app;
    if (!row->track || !G_VALUE_HOLDS_STRING(value) ||
        g_strcmp0(g_value_get_string(value), "charter-media-selection") ||
        !app->drag_tracks->len || g_ptr_array_find(app->drag_tracks, row->track, NULL))
        return FALSE;
    GtkAdjustment *adjustment = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(app->library_scroll));
    ScrollRestore *restore = g_new(ScrollRestore, 1);
    restore->adjustment = g_object_ref(adjustment);
    restore->value = gtk_adjustment_get_value(adjustment);
    if (app->queue_view) {
        for (guint i = 0; i < app->automatic_queue->len; i++)
            g_ptr_array_add(app->manual_queue, g_ptr_array_index(app->automatic_queue, i));
        g_ptr_array_set_size(app->automatic_queue, 0);
        move_tracks_before(app->manual_queue, app->drag_tracks, row->track);
    }
    else if (app->page == PAGE_PLAYLIST && app->active_playlist) {
        GPtrArray *order = g_ptr_array_new();
        for (guint i = 0; i < app->active_playlist->uris->len; i++) {
            Track *track = app_find_track(app, g_ptr_array_index(app->active_playlist->uris, i));
            if (track) g_ptr_array_add(order, track);
        }
        move_tracks_before(order, app->drag_tracks, row->track);
        g_ptr_array_set_size(app->active_playlist->uris, 0);
        for (guint i = 0; i < order->len; i++)
            g_ptr_array_add(app->active_playlist->uris,
                g_strdup(((Track *)g_ptr_array_index(order, i))->uri));
        g_ptr_array_unref(order);
    } else {
        move_tracks_before(app->tracks, app->drag_tracks, row->track);
        for (guint i = 0; i < app->tracks->len; i++)
            ((Track *)g_ptr_array_index(app->tracks, i))->order = i;
    }
    app_refilter(app);
    app_save_later(app);
    g_idle_add(restore_scroll, restore);
    return TRUE;
}

static void media_setup(GtkSignalListItemFactory *factory, GtkListItem *item,
                        gpointer data) {
    (void)factory;
    CharterApp *app = data;
    MediaRow *row = g_new0(MediaRow, 1);
    row->app = app;
    row->cover = app_artwork_widget(app, 88, 52, 34);
    GtkWidget *name = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_hexpand(name, TRUE);
    gtk_widget_set_valign(name, GTK_ALIGN_CENTER);
    row->title = label("", "media-title");
    row->detail = label("", "media-detail");
    gtk_box_append(GTK_BOX(name), row->title);
    gtk_box_append(GTK_BOX(name), row->detail);
    row->artist = label("", "media-artist");
    gtk_label_set_width_chars(GTK_LABEL(row->artist), 1);
    GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_valign(actions, GTK_ALIGN_CENTER);
    row->star = row_button(app, actions, "star.png", "Star",
                           G_CALLBACK(action_star), row);
    row->heart = row_button(app, actions, "heart.png", "Like",
                            G_CALLBACK(action_heart), row);
    row->blacklist = row_button(app, actions, "blacklist.png", "Exclude from automatic playback",
                                G_CALLBACK(action_blacklist), row);
    row->queue = row_button(app, actions, "add.png", "Add to queue",
                            G_CALLBACK(action_queue), row);
    row->folder = row_button(app, actions, "folder.png", "Open containing folder",
                             G_CALLBACK(action_folder), row);
    row->trash = row_button(app, actions, "trash.png", "Delete",
                            G_CALLBACK(action_delete), row);
    GtkWidget *parts[] = {row->cover, name, row->artist, actions};
    row->box = app_table_row_widget(app, parts, FALSE);
    GtkGesture *context = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(context), GDK_BUTTON_SECONDARY);
    g_signal_connect(context, "pressed", G_CALLBACK(row_context_pressed), row);
    gtk_widget_add_controller(row->box, GTK_EVENT_CONTROLLER(context));
    GtkDragSource *drag = gtk_drag_source_new();
    gtk_drag_source_set_actions(drag, GDK_ACTION_MOVE);
    g_signal_connect(drag, "prepare", G_CALLBACK(row_drag_prepare), row);
    g_signal_connect(drag, "drag-end", G_CALLBACK(row_drag_end), row);
    gtk_widget_add_controller(row->box, GTK_EVENT_CONTROLLER(drag));
    GtkDropTarget *drop = gtk_drop_target_new(G_TYPE_STRING, GDK_ACTION_MOVE);
    g_signal_connect(drop, "drop", G_CALLBACK(row_drop), row);
    gtk_widget_add_controller(row->box, GTK_EVENT_CONTROLLER(drop));
    gtk_list_item_set_child(item, row->box);
    g_object_set_data_full(G_OBJECT(item), "media-row", row, g_free);
}

static void media_bind(GtkSignalListItemFactory *factory, GtkListItem *item,
                       gpointer data) {
    (void)factory; (void)data;
    MediaRow *row = g_object_get_data(G_OBJECT(item), "media-row");
    GObject *object = gtk_list_item_get_item(item);
    row->track = object ? g_object_get_data(object, "charter-track") : NULL;
    if (!row->track) return;
    if (!visible_rows) visible_rows = g_hash_table_new(g_direct_hash, g_direct_equal);
    g_hash_table_insert(visible_rows, row->track, row);
    media_render(row);
}

static void media_render(MediaRow *row) {
    if (!row->track) return;
    Track *track = row->track;
    gtk_label_set_text(GTK_LABEL(row->title), track->title);
    gtk_widget_set_tooltip_text(row->title, track->title);
    char *detail = g_format_size(track->size);
    gtk_label_set_text(GTK_LABEL(row->detail), detail);
    g_free(detail);
    gtk_label_set_text(GTK_LABEL(row->artist), track->artist);
    gtk_widget_set_tooltip_text(row->artist, track->artist);
    app_artwork_set(row->cover, track->cover);
    app_artwork_placeholder(row->app, row->cover, track->video);
    if (track->starred) gtk_widget_add_css_class(row->star, "active-action");
    else gtk_widget_remove_css_class(row->star, "active-action");
    if (track->starred) gtk_widget_add_css_class(row->box, "starred-row");
    else gtk_widget_remove_css_class(row->box, "starred-row");
    if (track->liked) gtk_widget_add_css_class(row->heart, "active-action");
    else gtk_widget_remove_css_class(row->heart, "active-action");
    gboolean in_playlist = row->app->page == PAGE_PLAYLIST;
    gtk_widget_set_visible(row->queue, !in_playlist);
    app_icon_set(row->app, gtk_button_get_child(GTK_BUTTON(row->trash)),
        in_playlist ? "close.png" : "trash.png");
    gtk_widget_set_tooltip_text(row->trash,
        in_playlist ? "Remove from playlist" : "Delete from library");
    gboolean blacklisted = row->app->page == PAGE_PLAYLIST && row->app->active_playlist
        ? g_hash_table_contains(row->app->active_playlist->blacklist, track->uri)
        : track->blacklisted;
    if (blacklisted) {
        gtk_widget_add_css_class(row->blacklist, "blacklisted-action");
        gtk_widget_add_css_class(row->box, "blacklisted-row");
    } else {
        gtk_widget_remove_css_class(row->blacklist, "blacklisted-action");
        gtk_widget_remove_css_class(row->box, "blacklisted-row");
    }
}

static void media_unbind(GtkSignalListItemFactory *factory, GtkListItem *item,
                         gpointer data) {
    (void)factory; (void)data;
    MediaRow *row = g_object_get_data(G_OBJECT(item), "media-row");
    if (visible_rows && row->track && g_hash_table_lookup(visible_rows, row->track) == row)
        g_hash_table_remove(visible_rows, row->track);
    row->track = NULL;
}

static void media_activated(GtkListView *list, guint position, gpointer data) {
    (void)list;
    CharterApp *app = data;
    GObject *item = g_list_model_get_item(G_LIST_MODEL(app->selection), position);
    if (!item) return;
    Track *track = g_object_get_data(item, "charter-track");
    if (track) app_play_track(app, track, FALSE);
    g_object_unref(item);
}

static void nav_clicked(GtkButton *button, gpointer data) {
    CharterApp *app = data;
    if (GTK_WIDGET(button) == app->nav_library) app_show_page(app, PAGE_LIBRARY, NULL);
    else if (GTK_WIDGET(button) == app->nav_downloads) app_show_page(app, PAGE_DOWNLOADS, NULL);
    else if (GTK_WIDGET(button) == app->nav_settings) app_show_page(app, PAGE_SETTINGS, NULL);
}

static void playlist_nav(GtkButton *button, gpointer data) {
    CharterApp *app = data;
    Playlist *playlist = g_object_get_data(G_OBJECT(button), "charter-playlist");
    app_show_page(app, PAGE_PLAYLIST, playlist);
}

void app_refresh_sidebar(CharterApp *app) {
    if (!app->sidebar_playlists) return;
    clear_box(app->sidebar_playlists);
    GtkWidget *liked = text_icon_button(app, "heart.png", "Liked");
    gtk_widget_add_css_class(liked, "playlist-nav");
    gtk_widget_set_margin_start(liked, 14);
    gtk_widget_set_margin_end(liked, 14);
    g_object_set_data(G_OBJECT(liked), "charter-playlist", app->liked_playlist);
    if (app->page == PAGE_PLAYLIST && app->active_playlist == app->liked_playlist)
        gtk_widget_add_css_class(liked, "active-nav");
    g_signal_connect(liked, "clicked", G_CALLBACK(playlist_nav), app);
    gtk_box_append(GTK_BOX(app->sidebar_playlists), liked);
    for (guint i = 0; i < app->playlists->len; i++) {
        Playlist *playlist = g_ptr_array_index(app->playlists, i);
        GtkWidget *button = text_icon_button(app, "folder.png", playlist->name);
        gtk_widget_add_css_class(button, "playlist-nav");
        gtk_widget_set_margin_start(button, 14);
        gtk_widget_set_margin_end(button, 14);
        g_object_set_data(G_OBJECT(button), "charter-playlist", playlist);
        if (app->page == PAGE_PLAYLIST && app->active_playlist == playlist)
            gtk_widget_add_css_class(button, "active-nav");
        g_signal_connect(button, "clicked", G_CALLBACK(playlist_nav), app);
        gtk_box_append(GTK_BOX(app->sidebar_playlists), button);
    }
}

void app_show_page(CharterApp *app, CharterPage page, Playlist *playlist) {
    app->page = page;
    app->active_playlist = page == PAGE_PLAYLIST ? playlist : NULL;
    if (page != PAGE_LIBRARY) app->queue_view = FALSE;
    gtk_stack_set_visible_child(GTK_STACK(app->page_stack),
        page == PAGE_DOWNLOADS ? app->downloads_page :
        page == PAGE_SETTINGS ? app->settings_page : app->library_page);
    gtk_label_set_text(GTK_LABEL(app->page_title),
        page == PAGE_PLAYLIST && playlist ? playlist->name : "Library");
    gtk_label_set_text(GTK_LABEL(app->page_subtitle),
        page == PAGE_PLAYLIST ? "Your saved playlist" :
        "Everything saved in Charter Media Player");
    gtk_button_set_label(GTK_BUTTON(app->queue_toggle),
                         app->queue_view ? "Back to library" : "View queue");
    gtk_widget_set_visible(app->queue_toggle, page == PAGE_LIBRARY);
    gtk_widget_set_visible(app->library_actions, page == PAGE_LIBRARY);
    gtk_widget_set_visible(app->playlist_delete,
        page == PAGE_PLAYLIST && playlist && playlist != app->liked_playlist);
    gtk_widget_set_visible(app->playlist_rename,
        page == PAGE_PLAYLIST && playlist && playlist != app->liked_playlist);
    for (GtkWidget *button = app->nav_library; button; button =
         button == app->nav_library ? app->nav_downloads :
         button == app->nav_downloads ? app->nav_settings : NULL) {
        if ((button == app->nav_library && page == PAGE_LIBRARY) ||
            (button == app->nav_downloads && page == PAGE_DOWNLOADS) ||
            (button == app->nav_settings && page == PAGE_SETTINGS))
            gtk_widget_add_css_class(button, "active-nav");
        else gtk_widget_remove_css_class(button, "active-nav");
    }
    for (GtkWidget *button = gtk_widget_get_first_child(app->sidebar_playlists); button;
         button = gtk_widget_get_next_sibling(button)) {
        if (page == PAGE_PLAYLIST && g_object_get_data(G_OBJECT(button), "charter-playlist") == playlist)
            gtk_widget_add_css_class(button, "active-nav");
        else gtk_widget_remove_css_class(button, "active-nav");
    }
    app_refilter(app);
    gtk_widget_queue_resize(app->table_header);
    if (visible_rows) {
        GHashTableIter iterator;
        gpointer row;
        g_hash_table_iter_init(&iterator, visible_rows);
        while (g_hash_table_iter_next(&iterator, NULL, &row)) {
            media_render(row);
            gtk_widget_queue_resize(((MediaRow *)row)->box);
        }
    }
}

static void new_playlist_response(GtkDialog *dialog, int response, gpointer data) {
    CharterApp *app = data;
    if (response == GTK_RESPONSE_ACCEPT) {
        GtkWidget *entry = g_object_get_data(G_OBJECT(dialog), "name-entry");
        char *name = g_strdup(gtk_editable_get_text(GTK_EDITABLE(entry)));
        g_strstrip(name);
        Playlist *playlist = app_create_playlist(app, name);
        if (playlist) app_show_page(app, PAGE_PLAYLIST, playlist);
        g_free(name);
    }
    gtk_window_destroy(GTK_WINDOW(dialog));
}

static void create_playlist_clicked(GtkButton *button, gpointer data) {
    (void)button;
    CharterApp *app = data;
    GtkWidget *dialog = gtk_dialog_new_with_buttons("New playlist",
        GTK_WINDOW(app->window), GTK_DIALOG_MODAL,
        "Cancel", GTK_RESPONSE_CANCEL, "Create", GTK_RESPONSE_ACCEPT, NULL);
    GtkWidget *entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(entry), "Playlist name");
    gtk_widget_set_margin_start(entry, 18);
    gtk_widget_set_margin_end(entry, 18);
    gtk_widget_set_margin_top(entry, 18);
    gtk_widget_set_margin_bottom(entry, 18);
    gtk_box_append(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), entry);
    g_object_set_data(G_OBJECT(dialog), "name-entry", entry);
    g_signal_connect(dialog, "response", G_CALLBACK(new_playlist_response), app);
    gtk_window_present(GTK_WINDOW(dialog));
}

static void search_changed(GtkEditable *editable, gpointer data) {
    (void)editable;
    app_refilter(data);
}

static void queue_toggle_clicked(GtkButton *button, gpointer data) {
    CharterApp *app = data;
    app->queue_view = !app->queue_view;
    gtk_button_set_label(button, app->queue_view ? "Back to library" : "View queue");
    app_refilter(app);
}

static void playlist_delete_response(GtkDialog *dialog, int response, gpointer data) {
    CharterApp *app = data;
    Playlist *playlist = g_object_get_data(G_OBJECT(dialog), "charter-playlist");
    if (response == GTK_RESPONSE_ACCEPT && playlist)
        app_delete_playlist(app, playlist);
    gtk_window_destroy(GTK_WINDOW(dialog));
}

static void playlist_delete_clicked(GtkButton *button, gpointer data) {
    (void)button;
    CharterApp *app = data;
    if (!app->active_playlist || app->active_playlist == app->liked_playlist) return;
    GtkWidget *dialog = gtk_message_dialog_new(GTK_WINDOW(app->window),
        GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE,
        "Delete playlist '%s'? The media files will stay in your library.",
        app->active_playlist->name);
    gtk_dialog_add_buttons(GTK_DIALOG(dialog), "Cancel", GTK_RESPONSE_CANCEL,
                           "Delete playlist", GTK_RESPONSE_ACCEPT, NULL);
    g_object_set_data(G_OBJECT(dialog), "charter-playlist", app->active_playlist);
    g_signal_connect(dialog, "response", G_CALLBACK(playlist_delete_response), app);
    gtk_window_present(GTK_WINDOW(dialog));
}

static void playlist_rename_response(GtkDialog *dialog, int response, gpointer data) {
    CharterApp *app = data;
    Playlist *playlist = g_object_get_data(G_OBJECT(dialog), "charter-playlist");
    if (response == GTK_RESPONSE_ACCEPT && playlist) {
        GtkWidget *entry = g_object_get_data(G_OBJECT(dialog), "name-entry");
        char *name = g_strdup(gtk_editable_get_text(GTK_EDITABLE(entry)));
        g_strstrip(name);
        Playlist *existing = app_find_playlist(app, name);
        if (*name && (!existing || existing == playlist) &&
            g_ascii_strcasecmp(name, "Liked") != 0) {
            g_free(playlist->name);
            playlist->name = g_strdup(name);
            app_refresh_sidebar(app);
            gtk_label_set_text(GTK_LABEL(app->page_title), name);
            app_save(app);
        }
        g_free(name);
    }
    gtk_window_destroy(GTK_WINDOW(dialog));
}

static void playlist_rename_clicked(GtkButton *button, gpointer data) {
    (void)button;
    CharterApp *app = data;
    if (!app->active_playlist || app->active_playlist == app->liked_playlist) return;
    GtkWidget *dialog = gtk_dialog_new_with_buttons("Rename playlist",
        GTK_WINDOW(app->window), GTK_DIALOG_MODAL,
        "Cancel", GTK_RESPONSE_CANCEL, "Rename", GTK_RESPONSE_ACCEPT, NULL);
    GtkWidget *entry = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(entry), app->active_playlist->name);
    gtk_widget_set_margin_start(entry, 16);
    gtk_widget_set_margin_end(entry, 16);
    gtk_widget_set_margin_top(entry, 16);
    gtk_widget_set_margin_bottom(entry, 16);
    gtk_box_append(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), entry);
    g_object_set_data(G_OBJECT(dialog), "name-entry", entry);
    g_object_set_data(G_OBJECT(dialog), "charter-playlist", app->active_playlist);
    g_signal_connect(dialog, "response", G_CALLBACK(playlist_rename_response), app);
    gtk_window_present(GTK_WINDOW(dialog));
}

static void import_clicked(GtkButton *button, gpointer data) {
    (void)button; app_import_dialog(data);
}

static void refresh_clicked(GtkButton *button, gpointer data) {
    (void)button; app_refresh_library(data);
}

static void folder_clicked(GtkButton *button, gpointer data) {
    (void)button;
    CharterApp *app = data;
    GFile *folder = g_file_new_for_path(app->music_dir);
    char *uri = g_file_get_uri(folder);
    g_app_info_launch_default_for_uri(uri, NULL, NULL);
    g_free(uri); g_object_unref(folder);
}

static gboolean list_key_pressed(GtkEventControllerKey *controller, guint keyval,
                             guint keycode, GdkModifierType state, gpointer data) {
    (void)controller; (void)keycode; (void)state;
    if (keyval == GDK_KEY_Delete) {
        CharterApp *app = data;
        if (app->page == PAGE_PLAYLIST && app->active_playlist) {
            GPtrArray *tracks = selected_tracks(app);
            for (guint i = 0; i < tracks->len; i++) {
                Track *track = g_ptr_array_index(tracks, i);
                if (app->active_playlist == app->liked_playlist) track->liked = FALSE;
                playlist_remove(app->active_playlist, track->uri);
            }
            g_ptr_array_unref(tracks);
            app_save(app); app_rebuild_queue(app); app_refilter(app);
        } else confirm_delete(app, NULL);
        return TRUE;
    }
    return FALSE;
}

static GtkWidget *build_sidebar(CharterApp *app) {
    GtkWidget *sidebar = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(sidebar, "sidebar");
    gtk_widget_set_size_request(sidebar, 220, -1);
    GtkWidget *brand = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_set_margin_top(brand, 18);
    gtk_widget_set_margin_bottom(brand, 28);
    gtk_widget_set_margin_start(brand, 16);
    gtk_box_append(GTK_BOX(brand), icon_image(app, "charter.png", 36));
    GtkWidget *brand_text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(brand_text), label("Charter", "brand-title"));
    gtk_box_append(GTK_BOX(brand_text), label("Media Player", "brand-subtitle"));
    gtk_box_append(GTK_BOX(brand), brand_text);
    gtk_box_append(GTK_BOX(sidebar), brand);
    app->nav_library = text_icon_button(app, "home.png", "Library");
    app->nav_downloads = text_icon_button(app, "downloads.png", "Downloads");
    app->nav_settings = text_icon_button(app, "settings.png", "Settings");
    GtkWidget *nav[] = {app->nav_library, app->nav_downloads, app->nav_settings};
    for (guint i = 0; i < G_N_ELEMENTS(nav); i++) {
        gtk_widget_add_css_class(nav[i], "nav-button");
        gtk_widget_set_margin_start(nav[i], 14);
        gtk_widget_set_margin_end(nav[i], 14);
        gtk_widget_set_margin_bottom(nav[i], 6);
        g_signal_connect(nav[i], "clicked", G_CALLBACK(nav_clicked), app);
        gtk_box_append(GTK_BOX(sidebar), nav[i]);
    }
    GtkWidget *heading = label("PLAYLISTS", "sidebar-heading");
    gtk_widget_set_margin_start(heading, 18);
    gtk_widget_set_margin_top(heading, 28);
    gtk_widget_set_margin_bottom(heading, 16);
    gtk_box_append(GTK_BOX(sidebar), heading);
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
    app->sidebar_playlists = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), app->sidebar_playlists);
    gtk_box_append(GTK_BOX(sidebar), scroll);
    app->new_playlist = text_icon_button(app, "add.png", "New playlist");
    gtk_widget_set_margin_start(app->new_playlist, 14);
    gtk_widget_set_margin_end(app->new_playlist, 14);
    gtk_widget_set_margin_bottom(app->new_playlist, 14);
    g_signal_connect(app->new_playlist, "clicked",
                     G_CALLBACK(create_playlist_clicked), app);
    gtk_box_append(GTK_BOX(sidebar), app->new_playlist);
    app_refresh_sidebar(app);
    return sidebar;
}

static GtkWidget *build_library_page(CharterApp *app) {
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_add_css_class(page, "main-page");
    gtk_widget_set_margin_start(page, 28);
    gtk_widget_set_margin_end(page, 28);
    gtk_widget_set_margin_top(page, 22);
    gtk_widget_set_margin_bottom(page, 14);
    app->page_title = label("Library", "page-title");
    app->page_subtitle = label("Everything saved in Charter Media Player", "page-subtitle");
    gtk_box_append(GTK_BOX(page), app->page_title);
    gtk_box_append(GTK_BOX(page), app->page_subtitle);
    GtkWidget *tools = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_top(tools, 16);
    app->search = gtk_search_entry_new();
    gtk_widget_set_size_request(app->search, 300, 40);
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(app->search),
                                          "Search audio and video");
    g_signal_connect(app->search, "search-changed", G_CALLBACK(search_changed), app);
    gtk_box_append(GTK_BOX(tools), app->search);
    GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(spacer, TRUE);
    gtk_box_append(GTK_BOX(tools), spacer);
    app->queue_toggle = gtk_button_new_with_label("View queue");
    g_signal_connect(app->queue_toggle, "clicked", G_CALLBACK(queue_toggle_clicked), app);
    gtk_box_append(GTK_BOX(tools), app->queue_toggle);
    app->playlist_rename = text_icon_button(app, "pencil.png", "Rename playlist");
    g_signal_connect(app->playlist_rename, "clicked",
                     G_CALLBACK(playlist_rename_clicked), app);
    gtk_box_append(GTK_BOX(tools), app->playlist_rename);
    app->playlist_delete = text_icon_button(app, "trash.png", "Delete playlist");
    g_signal_connect(app->playlist_delete, "clicked",
                     G_CALLBACK(playlist_delete_clicked), app);
    gtk_box_append(GTK_BOX(tools), app->playlist_delete);
    GtkWidget *import = text_icon_button(app, "add.png", "Import media");
    app->library_actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    g_signal_connect(import, "clicked", G_CALLBACK(import_clicked), app);
    gtk_box_append(GTK_BOX(app->library_actions), import);
    GtkWidget *refresh = text_icon_button(app, "refresh.png", "Refresh");
    g_signal_connect(refresh, "clicked", G_CALLBACK(refresh_clicked), app);
    gtk_box_append(GTK_BOX(app->library_actions), refresh);
    GtkWidget *folder = text_icon_button(app, "folder.png", "Open folder");
    g_signal_connect(folder, "clicked", G_CALLBACK(folder_clicked), app);
    gtk_box_append(GTK_BOX(app->library_actions), folder);
    gtk_box_append(GTK_BOX(tools), app->library_actions);
    gtk_widget_add_css_class(tools, "library-toolbar");
    gtk_box_append(GTK_BOX(page), tools);
    app->count_label = label("0 media items", "media-count");
    gtk_box_append(GTK_BOX(page), app->count_label);
    GtkWidget *headings[] = {label("Icon", NULL), label("Name", NULL),
        label("Artist", NULL), label("Actions", NULL)};
    app->table_header = app_table_row_widget(app, headings, TRUE);
    gtk_widget_set_margin_start(app->table_header, 3);
    gtk_box_append(GTK_BOX(page), app->table_header);
    app->filter = GTK_CUSTOM_FILTER(gtk_custom_filter_new(filtered_item, app, NULL));
    app->filter_model = gtk_filter_list_model_new(G_LIST_MODEL(g_object_ref(app->store)),
                                                  GTK_FILTER(g_object_ref(app->filter)));
    app->sorter = GTK_CUSTOM_SORTER(gtk_custom_sorter_new(compare_items, app, NULL));
    app->sorted_model = gtk_sort_list_model_new(G_LIST_MODEL(g_object_ref(app->filter_model)),
                                               GTK_SORTER(g_object_ref(app->sorter)));
    app->selection = gtk_multi_selection_new(G_LIST_MODEL(g_object_ref(app->sorted_model)));
    GtkListItemFactory *factory = gtk_signal_list_item_factory_new();
    g_signal_connect(factory, "setup", G_CALLBACK(media_setup), app);
    g_signal_connect(factory, "bind", G_CALLBACK(media_bind), app);
    g_signal_connect(factory, "unbind", G_CALLBACK(media_unbind), app);
    app->list_view = gtk_list_view_new(GTK_SELECTION_MODEL(g_object_ref(app->selection)), factory);
    gtk_list_view_set_single_click_activate(GTK_LIST_VIEW(app->list_view), FALSE);
    gtk_list_view_set_show_separators(GTK_LIST_VIEW(app->list_view), TRUE);
    gtk_widget_add_css_class(app->list_view, "charter-list");
    g_signal_connect(app->list_view, "activate", G_CALLBACK(media_activated), app);
    GtkEventController *keys = gtk_event_controller_key_new();
    g_signal_connect(keys, "key-pressed", G_CALLBACK(list_key_pressed), app);
    gtk_widget_add_controller(app->list_view, keys);
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), app->list_view);
    app->library_scroll = scroll;
    GtkWidget *overlay = gtk_overlay_new();
    gtk_widget_set_vexpand(overlay, TRUE);
    gtk_overlay_set_child(GTK_OVERLAY(overlay), scroll);
    app->empty_state = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_halign(app->empty_state, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(app->empty_state, GTK_ALIGN_CENTER);
    gtk_widget_set_can_target(app->empty_state, FALSE);
    app->empty_title = gtk_label_new("");
    gtk_widget_add_css_class(app->empty_title, "card-title");
    app->empty_hint = gtk_label_new("");
    gtk_widget_add_css_class(app->empty_hint, "card-note");
    gtk_box_append(GTK_BOX(app->empty_state), app->empty_title);
    gtk_box_append(GTK_BOX(app->empty_state), app->empty_hint);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), app->empty_state);
    gtk_box_append(GTK_BOX(page), overlay);
    return page;
}

static void play_clicked(GtkButton *button, gpointer data) {
    (void)button; app_toggle_play(data);
}
static void previous_clicked(GtkButton *button, gpointer data) {
    (void)button; app_play_previous(data);
}
static void next_clicked(GtkButton *button, gpointer data) {
    (void)button; app_play_next(data);
}
static void repeat_clicked(GtkButton *button, gpointer data) {
    (void)button;
    CharterApp *app = data;
    app->repeat = !app->repeat;
    if (app->stream) gtk_media_stream_set_loop(app->stream, app->repeat);
    app_save(app); app_update_player(app);
}
static void shuffle_clicked(GtkButton *button, gpointer data) {
    (void)button;
    CharterApp *app = data;
    app->shuffle = (app->shuffle + 1) % 3;
    g_ptr_array_set_size(app->recent_artists, 0);
    g_ptr_array_set_size(app->history, 0);
    if (app->current) g_ptr_array_add(app->history, app->current);
    app->history_cursor = 0;
    app_rebuild_queue(app);
    app_save(app); app_update_player(app);
}
static void seek_changed(GtkRange *range, gpointer data) {
    CharterApp *app = data;
    if (!app->updating_seek && app->stream && gtk_media_stream_is_seekable(app->stream))
        gtk_media_stream_seek(app->stream,
            (gint64)(gtk_range_get_value(range) * G_USEC_PER_SEC));
}
static void volume_changed(GtkRange *range, gpointer data) {
    CharterApp *app = data;
    app->volume_value = gtk_range_get_value(range);
    char *text = g_strdup_printf("%.0f%%", app->volume_value * 100);
    gtk_label_set_text(GTK_LABEL(app->volume_text), text);
    g_free(text);
    if (app->stream) gtk_media_stream_set_volume(app->stream, app->volume_value);
    app_save_later(app);
    app_media_keys_update(app);
}

static void seek_pressed(GtkGestureClick *gesture, int presses,
                          double x, double y, gpointer data) {
    (void)gesture; (void)presses; (void)x; (void)y;
    ((CharterApp *)data)->dragging_seek = TRUE;
}

static void seek_released(GtkGestureClick *gesture, int presses,
                           double x, double y, gpointer data) {
    (void)gesture; (void)presses; (void)x; (void)y;
    ((CharterApp *)data)->dragging_seek = FALSE;
}

static GtkWidget *build_player(CharterApp *app) {
    GtkWidget *parts[PLAYER_PARTS];
    app->player_cover = app_artwork_widget(app, 68, 68, 42);
    parts[PLAYER_COVER] = app->player_cover;
    GtkWidget *info = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
    gtk_widget_set_valign(info, GTK_ALIGN_CENTER);
    app->player_title = label("Nothing playing", "player-title");
    app->player_artist = label("Your library is ready.", "player-artist");
    gtk_box_append(GTK_BOX(info), app->player_title);
    gtk_box_append(GTK_BOX(info), app->player_artist);
    parts[PLAYER_INFO] = info;
    app->loop_button = icon_button(app, "loop.png", "Repeat current track");
    GtkWidget *previous = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(previous), icon_image(app, "previous", 20));
    app->play_button = gtk_button_new();
    app->play_image = icon_image(app, "play", 20);
    gtk_button_set_child(GTK_BUTTON(app->play_button), app->play_image);
    GtkWidget *next = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(next), icon_image(app, "next", 20));
    app->shuffle_button = gtk_button_new();
    app->shuffle_image = icon_image(app, "shuffle.png", 20);
    gtk_button_set_child(GTK_BUTTON(app->shuffle_button), app->shuffle_image);
    gtk_widget_set_tooltip_text(previous, "Previous track");
    gtk_widget_set_tooltip_text(next, "Next track");
    gtk_widget_set_tooltip_text(app->play_button, "Play or pause");
    GtkWidget *buttons[] = {app->loop_button, previous, app->play_button, next, app->shuffle_button};
    for (guint i = 0; i < G_N_ELEMENTS(buttons); i++) {
        gtk_widget_remove_css_class(buttons[i], "icon-button");
        gtk_widget_add_css_class(buttons[i], "transport-button");
        parts[PLAYER_REPEAT + i] = buttons[i];
    }
    gtk_widget_add_css_class(app->play_button, "play-control");
    g_signal_connect(app->loop_button, "clicked", G_CALLBACK(repeat_clicked), app);
    g_signal_connect(previous, "clicked", G_CALLBACK(previous_clicked), app);
    g_signal_connect(app->play_button, "clicked", G_CALLBACK(play_clicked), app);
    g_signal_connect(next, "clicked", G_CALLBACK(next_clicked), app);
    g_signal_connect(app->shuffle_button, "clicked", G_CALLBACK(shuffle_clicked), app);
    app->time_elapsed = label("0:00", "player-time");
    gtk_label_set_xalign(GTK_LABEL(app->time_elapsed), 1);
    app->time_duration = label("0:00", "player-time");
    app->seek = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 100, 1);
    gtk_scale_set_draw_value(GTK_SCALE(app->seek), FALSE);
    gtk_widget_set_tooltip_text(app->seek, "Playback position");
    parts[PLAYER_ELAPSED] = app->time_elapsed;
    parts[PLAYER_SEEK] = app->seek;
    parts[PLAYER_DURATION] = app->time_duration;
    g_signal_connect(app->seek, "value-changed", G_CALLBACK(seek_changed), app);
    GtkGesture *seek_drag = gtk_gesture_click_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(seek_drag), GTK_PHASE_CAPTURE);
    g_signal_connect(seek_drag, "pressed", G_CALLBACK(seek_pressed), app);
    g_signal_connect(seek_drag, "released", G_CALLBACK(seek_released), app);
    gtk_widget_add_controller(app->seek, GTK_EVENT_CONTROLLER(seek_drag));
    app->volume = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 1, 0.01);
    gtk_scale_set_draw_value(GTK_SCALE(app->volume), FALSE);
    gtk_widget_set_tooltip_text(app->volume, "Volume");
    app->volume_text = label("100%", "player-time");
    gtk_range_set_value(GTK_RANGE(app->volume), app->volume_value);
    g_signal_connect(app->volume, "value-changed", G_CALLBACK(volume_changed), app);
    parts[PLAYER_VOLUME] = app->volume;
    parts[PLAYER_PERCENT] = app->volume_text;
    return app_player_bar_widget(parts);
}

void app_build_ui(CharterApp *app) {
    app->window = gtk_application_window_new(app->application);
    gtk_window_set_title(GTK_WINDOW(app->window), "Charter Media Player");
    gtk_window_set_default_size(GTK_WINDOW(app->window), 1380, 820);
    app_apply_theme(app);
    app->root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget *content = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_vexpand(content, TRUE);
    app->sidebar = build_sidebar(app);
    gtk_box_append(GTK_BOX(content), app->sidebar);
    app->page_stack = gtk_stack_new();
    gtk_widget_set_hexpand(app->page_stack, TRUE);
    app->library_page = build_library_page(app);
    app->downloads_page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    app->settings_page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_stack_add_named(GTK_STACK(app->page_stack), app->library_page, "library");
    gtk_stack_add_named(GTK_STACK(app->page_stack), app->downloads_page, "downloads");
    gtk_stack_add_named(GTK_STACK(app->page_stack), app->settings_page, "settings");
    gtk_box_append(GTK_BOX(content), app->page_stack);
    gtk_box_append(GTK_BOX(app->root), content);
    gtk_box_append(GTK_BOX(app->root), build_player(app));
    gtk_window_set_child(GTK_WINDOW(app->window), app->root);
    app_show_page(app, PAGE_LIBRARY, NULL);
    app_update_player(app);
}
