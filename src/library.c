#include "charter.h"
#include <string.h>

Track *track_ref(Track *track) {
    if (track) g_atomic_int_inc(&track->refs);
    return track;
}

void track_unref(gpointer pointer) {
    Track *track = pointer;
    if (!track || !g_atomic_int_dec_and_test(&track->refs)) return;
    g_clear_object(&track->file);
    g_clear_object(&track->cover);
    g_free(track->uri);
    g_free(track->title);
    g_free(track->artist);
    g_free(track);
}

static gboolean supported_media(const char *name) {
    static const char *extensions[] = {
        ".mp3", ".m4a", ".aac", ".wav", ".flac", ".ogg", ".opus",
        ".wma", ".mp4", ".m4v", ".mov", ".mkv", ".webm", ".avi"
    };
    char *lower = g_ascii_strdown(name, -1);
    gboolean supported = FALSE;
    for (guint i = 0; i < G_N_ELEMENTS(extensions); i++) {
        if (g_str_has_suffix(lower, extensions[i])) { supported = TRUE; break; }
    }
    g_free(lower);
    return supported;
}

static gboolean video_name(const char *name) {
    char *lower = g_ascii_strdown(name, -1);
    gboolean video = g_str_has_suffix(lower, ".mp4") ||
        g_str_has_suffix(lower, ".m4v") || g_str_has_suffix(lower, ".mov") ||
        g_str_has_suffix(lower, ".mkv") || g_str_has_suffix(lower, ".webm") ||
        g_str_has_suffix(lower, ".avi");
    g_free(lower);
    return video;
}

static char *display_title(const char *basename) {
    char *title = g_strdup(basename);
    char *dot = strrchr(title, '.');
    if (dot) *dot = 0;
    return title;
}

Track *app_find_track(CharterApp *app, const char *uri) {
    for (guint i = 0; i < app->tracks->len; i++) {
        Track *track = g_ptr_array_index(app->tracks, i);
        if (g_strcmp0(track->uri, uri) == 0) return track;
    }
    return NULL;
}

typedef struct {
    CharterApp *app;
    Track *track;
    char *title;
    char *artist;
    GdkPixbuf *cover;
} MetadataJob;

static char *cover_cache_path(CharterApp *app, const char *uri) {
    char *hash = g_compute_checksum_for_string(G_CHECKSUM_SHA256, uri, -1);
    char *filename = g_strconcat(hash, ".png", NULL);
    char *path = g_build_filename(app->data_dir, "cache", "covers", filename, NULL);
    g_free(hash); g_free(filename);
    return path;
}

static void metadata_job_free(gpointer pointer) {
    MetadataJob *job = pointer;
    if (!job) return;
    track_unref(job->track);
    g_free(job->title);
    g_free(job->artist);
    g_clear_object(&job->cover);
    g_free(job);
}

static GdkPixbuf *sample_image(GstSample *sample) {
    if (!sample) return NULL;
    GstBuffer *buffer = gst_sample_get_buffer(sample);
    GstMapInfo map;
    if (!buffer || !gst_buffer_map(buffer, &map, GST_MAP_READ)) return NULL;
    GdkPixbufLoader *loader = gdk_pixbuf_loader_new();
    GdkPixbuf *pixbuf = NULL;
    if (gdk_pixbuf_loader_write(loader, map.data, map.size, NULL) &&
        gdk_pixbuf_loader_close(loader, NULL)) {
        GdkPixbuf *decoded = gdk_pixbuf_loader_get_pixbuf(loader);
        if (decoded) {
            int width = gdk_pixbuf_get_width(decoded);
            int height = gdk_pixbuf_get_height(decoded);
            double ratio = MIN(1.0, 96.0 / MAX(width, height));
            pixbuf = gdk_pixbuf_scale_simple(decoded, MAX(1, (int)(width * ratio)),
                                              MAX(1, (int)(height * ratio)),
                                              GDK_INTERP_BILINEAR);
        }
    }
    g_object_unref(loader);
    gst_buffer_unmap(buffer, &map);
    return pixbuf;
}

static void inspect_media_thread(GTask *task, gpointer source, gpointer data,
                                 GCancellable *cancel) {
    (void)source; (void)cancel;
    MetadataJob *job = data;
    GError *error = NULL;
    GstDiscoverer *discoverer = gst_discoverer_new(8 * GST_SECOND, &error);
    if (discoverer) {
        GstDiscovererInfo *info = gst_discoverer_discover_uri(discoverer,
                                                              job->track->uri, &error);
        if (info) {
            const GstTagList *tags = gst_discoverer_info_get_tags(info);
            if (tags) {
                gst_tag_list_get_string(tags, GST_TAG_TITLE, &job->title);
                gst_tag_list_get_string(tags, GST_TAG_ARTIST, &job->artist);
                GstSample *sample = NULL;
                if (!gst_tag_list_get_sample(tags, GST_TAG_IMAGE, &sample))
                    gst_tag_list_get_sample(tags, GST_TAG_PREVIEW_IMAGE, &sample);
                job->cover = sample_image(sample);
                if (sample) gst_sample_unref(sample);
            }
            gst_discoverer_info_unref(info);
        }
        g_object_unref(discoverer);
    }
    g_clear_error(&error);
    if (!job->cover) {
        char *path = g_file_get_path(job->track->file);
        if (path) {
            char *base = g_strdup(path);
            char *dot = strrchr(base, '.');
            if (dot) *dot = 0;
            const char *extensions[] = { ".jpg", ".png", ".webp" };
            for (guint i = 0; i < G_N_ELEMENTS(extensions) && !job->cover; i++) {
                char *sidecar = g_strconcat(base, extensions[i], NULL);
                if (g_file_test(sidecar, G_FILE_TEST_IS_REGULAR))
                    job->cover = gdk_pixbuf_new_from_file_at_scale(sidecar, 96, 96,
                                                                     TRUE, NULL);
                g_free(sidecar);
            }
            g_free(base);
            g_free(path);
        }
    }
    if (job->cover) {
        char *cache = cover_cache_path(job->app, job->track->uri);
        char *folder = g_path_get_dirname(cache);
        g_mkdir_with_parents(folder, 0700);
        gdk_pixbuf_save(job->cover, cache, "png", NULL, NULL);
        g_free(folder); g_free(cache);
    }
    g_task_return_boolean(task, TRUE);
}

static void inspect_media_done(GObject *source, GAsyncResult *result, gpointer data) {
    (void)source; (void)data;
    GTask *task = G_TASK(result);
    MetadataJob *job = g_task_get_task_data(task);
    CharterApp *app = job->app;
    if (!app->closing && app_find_track(app, job->track->uri) == job->track) {
        job->track->cover_checked = TRUE;
        if (job->title && *job->title) {
            g_free(job->track->title);
            job->track->title = g_strdup(job->title);
        }
        if (job->artist && *job->artist) {
            g_free(job->track->artist);
            job->track->artist = g_strdup(job->artist);
        }
        if (job->cover) {
            g_clear_object(&job->track->cover);
            job->track->cover = gdk_texture_new_for_pixbuf(job->cover);
        }
        app_update_track_row(app, job->track);
        if (app->current == job->track) app_update_player(app);
        app_save_later(app);
    }
}

static void inspect_media_async(CharterApp *app, Track *track) {
    MetadataJob *job = g_new0(MetadataJob, 1);
    job->app = app;
    job->track = track_ref(track);
    GTask *task = g_task_new(NULL, NULL, inspect_media_done, NULL);
    g_task_set_task_data(task, job, metadata_job_free);
    g_task_run_in_thread(task, inspect_media_thread);
    g_object_unref(task);
}

Track *app_add_file(CharterApp *app, GFile *file, gboolean save) {
    char *uri = g_file_get_uri(file);
    Track *existing = app_find_track(app, uri);
    if (existing) { g_free(uri); return existing; }
    char *basename = g_file_get_basename(file);
    if (!basename || !supported_media(basename) ||
        !g_file_query_exists(file, NULL)) {
        g_free(uri); g_free(basename); return NULL;
    }
    Track *track = g_new0(Track, 1);
    track->refs = 1;
    track->file = g_object_ref(file);
    track->uri = uri;
    track->title = display_title(basename);
    track->artist = g_strdup("Unknown artist");
    track->video = video_name(basename);
    track->order = app->tracks->len;
    GFileInfo *info = g_file_query_info(file, G_FILE_ATTRIBUTE_STANDARD_SIZE,
                                        G_FILE_QUERY_INFO_NONE, NULL, NULL);
    if (info) { track->size = g_file_info_get_size(info); g_object_unref(info); }
    track->item = g_object_new(G_TYPE_OBJECT, NULL);
    g_object_set_data_full(track->item, "charter-track", track_ref(track), track_unref);
    g_ptr_array_add(app->tracks, track);
    g_list_store_append(app->store, track->item);
    g_object_unref(track->item);
    g_free(basename);
    if (save) {
        inspect_media_async(app, track);
        app_save(app);
        app_refilter(app);
        app_update_count(app);
    }
    return track;
}

gboolean playlist_contains(Playlist *playlist, const char *uri) {
    if (!playlist) return FALSE;
    for (guint i = 0; i < playlist->uris->len; i++)
        if (g_strcmp0(g_ptr_array_index(playlist->uris, i), uri) == 0) return TRUE;
    return FALSE;
}

void playlist_add(Playlist *playlist, const char *uri) {
    if (playlist && !playlist_contains(playlist, uri))
        g_ptr_array_add(playlist->uris, g_strdup(uri));
}

void playlist_remove(Playlist *playlist, const char *uri) {
    if (!playlist) return;
    for (guint i = 0; i < playlist->uris->len; i++) {
        if (g_strcmp0(g_ptr_array_index(playlist->uris, i), uri) == 0) {
            g_ptr_array_remove_index(playlist->uris, i);
            break;
        }
    }
    g_hash_table_remove(playlist->blacklist, uri);
}

static void playlist_free(gpointer pointer) {
    Playlist *playlist = pointer;
    g_free(playlist->name);
    g_ptr_array_unref(playlist->uris);
    g_hash_table_unref(playlist->blacklist);
    g_free(playlist);
}

Playlist *app_find_playlist(CharterApp *app, const char *name) {
    for (guint i = 0; i < app->playlists->len; i++) {
        Playlist *playlist = g_ptr_array_index(app->playlists, i);
        if (g_ascii_strcasecmp(playlist->name, name) == 0) return playlist;
    }
    return NULL;
}

Playlist *app_create_playlist(CharterApp *app, const char *name) {
    if (!name || !*name || g_ascii_strcasecmp(name, "Liked") == 0 ||
        app_find_playlist(app, name)) return NULL;
    Playlist *playlist = g_new0(Playlist, 1);
    playlist->name = g_strdup(name);
    playlist->uris = g_ptr_array_new_with_free_func(g_free);
    playlist->blacklist = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    g_ptr_array_add(app->playlists, playlist);
    app_refresh_sidebar(app);
    app_save(app);
    return playlist;
}

void app_delete_playlist(CharterApp *app, Playlist *playlist) {
    if (!playlist) return;
    if (app->playback_playlist == playlist) app->playback_playlist = NULL;
    if (app->active_playlist == playlist) app_show_page(app, PAGE_LIBRARY, NULL);
    g_ptr_array_remove(app->playlists, playlist);
    app_refresh_sidebar(app);
    app_rebuild_queue(app);
    app_save(app);
}

void app_save(CharterApp *app) {
    if (app->save_timer) { g_source_remove(app->save_timer); app->save_timer = 0; }
    GKeyFile *key = g_key_file_new();
    g_autoptr(GPtrArray) uris = g_ptr_array_new();
    for (guint i = 0; i < app->tracks->len; i++) {
        Track *track = g_ptr_array_index(app->tracks, i);
        g_ptr_array_add(uris, track->uri);
        char *hash = g_compute_checksum_for_string(G_CHECKSUM_SHA256, track->uri, -1);
        char *group = g_strconcat("media-", hash, NULL);
        g_key_file_set_string(key, group, "title", track->title);
        g_key_file_set_string(key, group, "artist", track->artist);
        g_key_file_set_boolean(key, group, "starred", track->starred);
        g_key_file_set_boolean(key, group, "liked", track->liked);
        g_key_file_set_boolean(key, group, "blacklisted", track->blacklisted);
        g_key_file_set_boolean(key, group, "cover_checked", track->cover_checked);
        g_key_file_set_integer(key, group, "order", track->order);
        g_free(group); g_free(hash);
    }
    g_key_file_set_string_list(key, "library", "uris",
                               (const char *const *)uris->pdata, uris->len);
    g_key_file_set_double(key, "player", "volume", app->volume_value);
    g_key_file_set_boolean(key, "player", "repeat", app->repeat);
    g_key_file_set_integer(key, "player", "shuffle", app->shuffle);
    guint liked_blocked_count = 0;
    gpointer *liked_blocked = g_hash_table_get_keys_as_array(app->liked_playlist->blacklist,
                                                            &liked_blocked_count);
    g_key_file_set_string_list(key, "liked", "blacklist",
        (const char *const *)liked_blocked, liked_blocked_count);
    g_free(liked_blocked);
    g_key_file_set_integer(key, "playlists", "count", app->playlists->len);
    for (guint i = 0; i < app->playlists->len; i++) {
        Playlist *playlist = g_ptr_array_index(app->playlists, i);
        char *group = g_strdup_printf("playlist-%u", i);
        g_key_file_set_string(key, group, "name", playlist->name);
        g_key_file_set_string_list(key, group, "uris",
            (const char *const *)playlist->uris->pdata, playlist->uris->len);
        GList *blocked = g_hash_table_get_keys(playlist->blacklist);
        g_autoptr(GPtrArray) blocked_array = g_ptr_array_new();
        for (GList *entry = blocked; entry; entry = entry->next)
            g_ptr_array_add(blocked_array, entry->data);
        g_key_file_set_string_list(key, group, "blacklist",
            (const char *const *)blocked_array->pdata, blocked_array->len);
        g_list_free(blocked);
        g_free(group);
    }
    gsize length = 0;
    char *contents = g_key_file_to_data(key, &length, NULL);
    char *directory = g_path_get_dirname(app->state_path);
    g_mkdir_with_parents(directory, 0700);
    g_file_set_contents(app->state_path, contents, length, NULL);
    g_free(directory); g_free(contents); g_key_file_unref(key);
}

static gboolean save_later_cb(gpointer data) {
    CharterApp *app = data;
    app->save_timer = 0;
    app_save(app);
    return G_SOURCE_REMOVE;
}

void app_save_later(CharterApp *app) {
    if (!app->save_timer) app->save_timer = g_timeout_add(400, save_later_cb, app);
}

void app_load(CharterApp *app) {
    GKeyFile *key = g_key_file_new();
    if (g_key_file_load_from_file(key, app->state_path, G_KEY_FILE_NONE, NULL)) {
        gsize count = 0;
        char **uris = g_key_file_get_string_list(key, "library", "uris", &count, NULL);
        for (gsize i = 0; i < count; i++) {
            GFile *file = g_file_new_for_uri(uris[i]);
            Track *track = app_add_file(app, file, FALSE);
            g_object_unref(file);
            if (!track) continue;
            char *hash = g_compute_checksum_for_string(G_CHECKSUM_SHA256, track->uri, -1);
            char *group = g_strconcat("media-", hash, NULL);
            if (g_key_file_has_group(key, group)) {
                char *title = g_key_file_get_string(key, group, "title", NULL);
                char *artist = g_key_file_get_string(key, group, "artist", NULL);
                if (title && *title) { g_free(track->title); track->title = title; }
                else g_free(title);
                if (artist && *artist) { g_free(track->artist); track->artist = artist; }
                else g_free(artist);
                track->starred = g_key_file_get_boolean(key, group, "starred", NULL);
                track->liked = g_key_file_get_boolean(key, group, "liked", NULL);
                if (track->liked) playlist_add(app->liked_playlist, track->uri);
                track->blacklisted = g_key_file_get_boolean(key, group, "blacklisted", NULL);
                track->cover_checked = g_key_file_get_boolean(key, group, "cover_checked", NULL);
                track->order = g_key_file_get_integer(key, group, "order", NULL);
            }
            char *cache = cover_cache_path(app, track->uri);
            if (g_file_test(cache, G_FILE_TEST_IS_REGULAR)) {
                GdkPixbuf *cover = gdk_pixbuf_new_from_file_at_scale(cache,
                    96, 96, TRUE, NULL);
                if (cover) {
                    track->cover = gdk_texture_new_for_pixbuf(cover);
                    g_object_unref(cover);
                }
            }
            if (!g_key_file_has_group(key, group) ||
                (!track->cover && !track->cover_checked))
                inspect_media_async(app, track);
            g_free(cache);
            g_free(group); g_free(hash);
        }
        g_strfreev(uris);
        if (g_key_file_has_key(key, "player", "volume", NULL)) {
            app->volume_value = g_key_file_get_double(key, "player", "volume", NULL);
            if (app->volume_value < 0 || app->volume_value > 1)
                app->volume_value = 0.8;
        }
        app->repeat = g_key_file_get_boolean(key, "player", "repeat", NULL);
        app->shuffle = CLAMP(g_key_file_get_integer(key, "player", "shuffle", NULL), 0, 2);
        gsize liked_blocked_count = 0;
        char **liked_blocked = g_key_file_get_string_list(key, "liked", "blacklist",
                                                          &liked_blocked_count, NULL);
        for (gsize i = 0; i < liked_blocked_count; i++)
            g_hash_table_add(app->liked_playlist->blacklist, g_strdup(liked_blocked[i]));
        g_strfreev(liked_blocked);
        int playlist_count = CLAMP(g_key_file_get_integer(key, "playlists", "count", NULL), 0, 500);
        for (int i = 0; i < playlist_count; i++) {
            char *group = g_strdup_printf("playlist-%d", i);
            char *name = g_key_file_get_string(key, group, "name", NULL);
            if (name && *name && !app_find_playlist(app, name)) {
                Playlist *playlist = g_new0(Playlist, 1);
                playlist->name = g_strdup(name);
                playlist->uris = g_ptr_array_new_with_free_func(g_free);
                playlist->blacklist = g_hash_table_new_full(g_str_hash, g_str_equal,
                                                            g_free, NULL);
                gsize n = 0;
                char **items = g_key_file_get_string_list(key, group, "uris", &n, NULL);
                for (gsize j = 0; j < n; j++)
                    if (app_find_track(app, items[j])) playlist_add(playlist, items[j]);
                g_strfreev(items);
                char **blocked = g_key_file_get_string_list(key, group, "blacklist", &n, NULL);
                for (gsize j = 0; j < n; j++)
                    g_hash_table_add(playlist->blacklist, g_strdup(blocked[j]));
                g_strfreev(blocked);
                g_ptr_array_add(app->playlists, playlist);
            }
            g_free(name); g_free(group);
        }
    }
    g_key_file_unref(key);
    app_refresh_library(app);
}

void app_refresh_library(CharterApp *app) {
    GFile *directory = g_file_new_for_path(app->music_dir);
    GFileEnumerator *entries = g_file_enumerate_children(directory,
        G_FILE_ATTRIBUTE_STANDARD_NAME "," G_FILE_ATTRIBUTE_STANDARD_TYPE,
        G_FILE_QUERY_INFO_NONE, NULL, NULL);
    if (entries) {
        GFileInfo *info;
        while ((info = g_file_enumerator_next_file(entries, NULL, NULL))) {
            if (g_file_info_get_file_type(info) == G_FILE_TYPE_REGULAR &&
                supported_media(g_file_info_get_name(info))) {
                GFile *file = g_file_get_child(directory, g_file_info_get_name(info));
                char *uri = g_file_get_uri(file);
                if (!app_find_track(app, uri)) {
                    Track *track = app_add_file(app, file, FALSE);
                    if (track) inspect_media_async(app, track);
                }
                g_free(uri);
                g_object_unref(file);
            }
            g_object_unref(info);
        }
        g_object_unref(entries);
    }
    g_object_unref(directory);
    for (gint i = (gint)app->tracks->len - 1; i >= 0; i--) {
        Track *track = g_ptr_array_index(app->tracks, i);
        if (g_file_query_exists(track->file, NULL)) continue;
        if (app->current == track) {
            GtkMediaStream *old = g_steal_pointer(&app->stream);
            if (old) { gtk_media_stream_pause(old); g_object_unref(old); }
            app->current = NULL;
            app_show_video(app, FALSE);
        }
        g_ptr_array_remove(app->manual_queue, track);
        g_ptr_array_remove(app->automatic_queue, track);
        for (gint j = (gint)app->history->len - 1; j >= 0; j--)
            if (g_ptr_array_index(app->history, j) == track)
                g_ptr_array_remove_index(app->history, j);
        if (app->history_cursor >= app->history->len)
            app->history_cursor = app->history->len ? app->history->len - 1 : 0;
        for (guint j = 0; j < app->playlists->len; j++)
            playlist_remove(g_ptr_array_index(app->playlists, j), track->uri);
        playlist_remove(app->liked_playlist, track->uri);
        for (guint j = 0; j < g_list_model_get_n_items(G_LIST_MODEL(app->store)); j++) {
            GObject *item = g_list_model_get_item(G_LIST_MODEL(app->store), j);
            gboolean match = g_object_get_data(item, "charter-track") == track;
            g_object_unref(item);
            if (match) { g_list_store_remove(app->store, j); break; }
        }
        g_ptr_array_remove_index(app->tracks, i);
    }
    app_refilter(app);
    app_update_count(app);
    app_update_player(app);
    app_rebuild_queue(app);
    app_save(app);
}

typedef struct {
    CharterApp *app;
    GPtrArray *sources;
} ImportJob;

static void import_job_free(gpointer data) {
    ImportJob *job = data;
    g_ptr_array_unref(job->sources);
    g_free(job);
}

static void import_thread(GTask *task, gpointer source, gpointer data,
                          GCancellable *cancel) {
    (void)source; (void)cancel;
    ImportJob *job = data;
    GPtrArray *imported = g_ptr_array_new_with_free_func(g_object_unref);
    GFile *directory = g_file_new_for_path(job->app->music_dir);
    for (guint i = 0; i < job->sources->len; i++) {
        GFile *source_file = g_ptr_array_index(job->sources, i);
        char *basename = g_file_get_basename(source_file);
        if (!basename || !supported_media(basename)) { g_free(basename); continue; }
        char *stem = display_title(basename);
        const char *extension = strrchr(basename, '.');
        GFile *target = NULL;
        for (int suffix = 0; suffix < 10000; suffix++) {
            char *name = suffix ? g_strdup_printf("%s (%d)%s", stem, suffix,
                                                  extension ? extension : "")
                                : g_strdup(basename);
            target = g_file_get_child(directory, name);
            g_free(name);
            if (!g_file_query_exists(target, NULL)) break;
            g_clear_object(&target);
        }
        if (target && g_file_copy(source_file, target, G_FILE_COPY_NONE,
                                  NULL, NULL, NULL, NULL))
            g_ptr_array_add(imported, target);
        else g_clear_object(&target);
        g_free(stem); g_free(basename);
    }
    g_object_unref(directory);
    g_task_return_pointer(task, imported, (GDestroyNotify)g_ptr_array_unref);
}

static void import_done(GObject *source, GAsyncResult *result, gpointer data) {
    (void)source; (void)data;
    GTask *task = G_TASK(result);
    ImportJob *job = g_task_get_task_data(task);
    GPtrArray *imported = g_task_propagate_pointer(task, NULL);
    if (!imported) return;
    for (guint i = 0; i < imported->len; i++) {
        Track *track = app_add_file(job->app, g_ptr_array_index(imported, i), FALSE);
        if (track) inspect_media_async(job->app, track);
    }
    app_refilter(job->app);
    app_update_count(job->app);
    app_rebuild_queue(job->app);
    app_save(job->app);
    g_ptr_array_unref(imported);
}

static void import_selected(GObject *dialog, GAsyncResult *result, gpointer data) {
    CharterApp *app = data;
    GListModel *files = gtk_file_dialog_open_multiple_finish(GTK_FILE_DIALOG(dialog),
                                                              result, NULL);
    if (!files) return;
    ImportJob *job = g_new0(ImportJob, 1);
    job->app = app;
    job->sources = g_ptr_array_new_with_free_func(g_object_unref);
    for (guint i = 0; i < g_list_model_get_n_items(files); i++)
        g_ptr_array_add(job->sources, g_list_model_get_item(files, i));
    g_object_unref(files);
    GTask *task = g_task_new(NULL, NULL, import_done, NULL);
    g_task_set_task_data(task, job, import_job_free);
    g_task_run_in_thread(task, import_thread);
    g_object_unref(task);
}

void app_import_dialog(CharterApp *app) {
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Import media into Charter");
    gtk_file_dialog_open_multiple(dialog, GTK_WINDOW(app->window), NULL,
                                  import_selected, app);
    g_object_unref(dialog);
}

void app_remove_tracks(CharterApp *app, GPtrArray *selected) {
    for (guint i = 0; i < selected->len; i++) {
        Track *track = g_ptr_array_index(selected, i);
        if (app->current == track) {
            GtkMediaStream *old = g_steal_pointer(&app->stream);
            if (old) { gtk_media_stream_pause(old); g_object_unref(old); }
            app->current = NULL;
            app_show_video(app, FALSE);
        }
        for (guint j = 0; j < app->playlists->len; j++)
            playlist_remove(g_ptr_array_index(app->playlists, j), track->uri);
        playlist_remove(app->liked_playlist, track->uri);
        g_ptr_array_remove(app->manual_queue, track);
        g_ptr_array_remove(app->automatic_queue, track);
        for (gint j = (gint)app->history->len - 1; j >= 0; j--)
            if (g_ptr_array_index(app->history, j) == track)
                g_ptr_array_remove_index(app->history, j);
        if (app->history_cursor >= app->history->len)
            app->history_cursor = app->history->len ? app->history->len - 1 : 0;
        for (guint j = 0; j < g_list_model_get_n_items(G_LIST_MODEL(app->store)); j++) {
            GObject *item = g_list_model_get_item(G_LIST_MODEL(app->store), j);
            gboolean match = g_object_get_data(item, "charter-track") == track;
            g_object_unref(item);
            if (match) { g_list_store_remove(app->store, j); break; }
        }
        char *path = g_file_get_path(track->file);
        char *prefix = g_strconcat(app->music_dir, G_DIR_SEPARATOR_S, NULL);
        if (path && g_str_has_prefix(path, prefix)) g_file_delete(track->file, NULL, NULL);
        g_free(prefix); g_free(path);
        g_ptr_array_remove(app->tracks, track);
    }
    app_save(app);
    app_refilter(app);
    app_update_count(app);
    app_update_player(app);
    app_rebuild_queue(app);
}

void app_library_init(CharterApp *app) {
    app->tracks = g_ptr_array_new_with_free_func(track_unref);
    app->external_tracks = g_ptr_array_new_with_free_func(track_unref);
    app->drag_tracks = g_ptr_array_new_with_free_func(track_unref);
    app->playlists = g_ptr_array_new_with_free_func(playlist_free);
    app->liked_playlist = g_new0(Playlist, 1);
    app->liked_playlist->name = g_strdup("Liked");
    app->liked_playlist->uris = g_ptr_array_new_with_free_func(g_free);
    app->liked_playlist->blacklist = g_hash_table_new_full(g_str_hash, g_str_equal,
                                                           g_free, NULL);
    app->manual_queue = g_ptr_array_new();
    app->automatic_queue = g_ptr_array_new();
    app->history = g_ptr_array_new();
    app->recent_artists = g_ptr_array_new_with_free_func(g_free);
    app->download_pending = g_queue_new();
    app->store = g_list_store_new(G_TYPE_OBJECT);
    app->data_dir = g_build_filename(g_get_user_data_dir(), "charter-media-player", NULL);
    app->music_dir = g_build_filename(app->data_dir, "Music", NULL);
    app->state_path = g_build_filename(app->data_dir, "library.ini", NULL);
    g_mkdir_with_parents(app->music_dir, 0700);
    app->volume_value = 0.8;
}
