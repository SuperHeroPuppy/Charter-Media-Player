#pragma once

#include <gtk/gtk.h>
#include <gst/gst.h>
#include <gst/pbutils/pbutils.h>
#include "charter_gapi_core.h"

#define CHARTER_LINUX_VERSION "1.1.0"
#define CHARTER_LINUX_BUILD "Linux preview 3"

typedef struct Track Track;
typedef struct Playlist Playlist;
typedef struct CharterApp CharterApp;

typedef enum {
    PAGE_LIBRARY,
    PAGE_DOWNLOADS,
    PAGE_SETTINGS,
    PAGE_PLAYLIST
} CharterPage;

typedef enum {
    SHUFFLE_OFF,
    SHUFFLE_STANDARD,
    SHUFFLE_SMART
} ShuffleMode;

struct Track {
    gint refs;
    GFile *file;
    char *uri;
    char *title;
    char *artist;
    guint64 size;
    gboolean video;
    gboolean starred;
    gboolean liked;
    gboolean blacklisted;
    gboolean cover_checked;
    GdkTexture *cover;
    GObject *item;
    guint order;
};

struct Playlist {
    char *name;
    GPtrArray *uris;
    GHashTable *blacklist;
};

struct CharterApp {
    GtkApplication *application;
    GtkWidget *window;
    GtkWidget *root;
    GtkWidget *sidebar;
    GtkWidget *sidebar_playlists;
    GtkWidget *nav_library;
    GtkWidget *nav_downloads;
    GtkWidget *nav_settings;
    GtkWidget *new_playlist;
    GtkWidget *page_stack;
    GtkWidget *library_page;
    GtkWidget *downloads_page;
    GtkWidget *settings_page;
    GtkWidget *page_title;
    GtkWidget *page_subtitle;
    GtkWidget *search;
    GtkWidget *count_label;
    GtkWidget *empty_state;
    GtkWidget *empty_title;
    GtkWidget *empty_hint;
    GtkWidget *queue_toggle;
    GtkWidget *library_actions;
    GtkWidget *list_view;
    GtkWidget *table_header;
    GtkWidget *library_scroll;
    GtkWidget *player_cover;
    GtkWidget *player_title;
    GtkWidget *player_artist;
    GtkWidget *play_button;
    GtkWidget *play_image;
    GtkWidget *loop_button;
    GtkWidget *shuffle_button;
    GtkWidget *shuffle_image;
    GtkWidget *seek;
    GtkWidget *volume;
    GtkWidget *volume_text;
    GtkWidget *time_elapsed;
    GtkWidget *time_duration;
    GtkWidget *download_input;
    GtkWidget *download_source;
    GtkWidget *download_format;
    GtkWidget *download_button;
    GtkWidget *download_status;
    GtkWidget *download_tools_row;
    GtkWidget *download_setup_button;
    GtkWidget *settings_download_status;
    GtkWidget *settings_download_setup;
    GtkWidget *download_jobs;
    GtkWidget *download_matches;
    GtkWidget *theme_list;
    GtkWidget *theme_editor;
    GtkWidget *theme_delete;
    GtkWidget *theme_export;
    GtkWidget *playlist_delete;
    GtkWidget *playlist_rename;
    GtkWidget *video_window;
    GtkWidget *video_widget;
    GListStore *store;
    GtkFilterListModel *filter_model;
    GtkCustomFilter *filter;
    GtkSortListModel *sorted_model;
    GtkCustomSorter *sorter;
    GtkMultiSelection *selection;
    GPtrArray *tracks;
    GPtrArray *external_tracks;
    GPtrArray *drag_tracks;
    GPtrArray *playlists;
    Playlist *liked_playlist;
    GPtrArray *manual_queue;
    GPtrArray *automatic_queue;
    GPtrArray *history;
    GPtrArray *recent_artists;
    Playlist *active_playlist;
    Playlist *playback_playlist;
    Track *current;
    GtkMediaStream *stream;
    CharterPage page;
    ShuffleMode shuffle;
    guint history_cursor;
    guint tick_id;
    guint save_timer;
    gboolean repeat;
    gboolean queue_view;
    gboolean dragging_seek;
    gboolean updating_seek;
    gboolean closing;
    double volume_value;
    char *data_dir;
    char *music_dir;
    char *state_path;
    char *download_query;
    GQueue *download_pending;
    GSubprocess *search_process;
    GSubprocess *download_process;
    GSubprocess *setup_process;
    guint search_generation;
    gboolean download_busy;
    GtkCssProvider *css_provider;
    char *theme_name;
    char *theme_colors[23];
    char *theme_font;
    GDBusConnection *media_bus;
};

Track *track_ref(Track *track);
void track_unref(gpointer track);
Track *app_find_track(CharterApp *app, const char *uri);
Track *app_add_file(CharterApp *app, GFile *file, gboolean save);
void app_save(CharterApp *app);
void app_save_later(CharterApp *app);
void app_library_init(CharterApp *app);
void app_load(CharterApp *app);
void app_refresh_library(CharterApp *app);
void app_import_dialog(CharterApp *app);
void app_remove_tracks(CharterApp *app, GPtrArray *selected);
Playlist *app_find_playlist(CharterApp *app, const char *name);
Playlist *app_create_playlist(CharterApp *app, const char *name);
void app_delete_playlist(CharterApp *app, Playlist *playlist);
gboolean playlist_contains(Playlist *playlist, const char *uri);
void playlist_add(Playlist *playlist, const char *uri);
void playlist_remove(Playlist *playlist, const char *uri);

void app_play_track(CharterApp *app, Track *track, gboolean from_history);
void app_play_next(CharterApp *app);
void app_play_previous(CharterApp *app);
void app_toggle_play(CharterApp *app);
void app_queue_track(CharterApp *app, Track *track, gboolean next);
void app_rebuild_queue(CharterApp *app);
void app_update_player(CharterApp *app);
void app_show_video(CharterApp *app, gboolean show);

void app_build_ui(CharterApp *app);
GdkTexture *app_load_icon(CharterApp *app, const char *name, int size);
GtkWidget *app_icon_widget(CharterApp *app, const char *name, int size);
void app_icon_set(CharterApp *app, GtkWidget *widget, const char *name);
GtkWidget *app_artwork_widget(CharterApp *app, int width, int height, int placeholder_size);
void app_artwork_set(GtkWidget *widget, GdkTexture *texture);
void app_artwork_placeholder(CharterApp *app, GtkWidget *widget, gboolean video);
void app_button_text(CharterApp *app, GtkWidget *button, const char *icon, const char *text);
GtkWidget *app_player_bar_widget(GtkWidget **parts);
GtkWidget *app_table_row_widget(CharterApp *app, GtkWidget **parts, gboolean header);
const char *app_icon_fallback(const char *name);
void app_show_page(CharterApp *app, CharterPage page, Playlist *playlist);
void app_refilter(CharterApp *app);
void app_refresh_sidebar(CharterApp *app);
void app_update_count(CharterApp *app);
void app_update_track_row(CharterApp *app, Track *track);
void app_set_download_status(CharterApp *app, const char *text);
void app_apply_theme(CharterApp *app);
char *app_theme_stylesheet(CharterApp *app);
void app_theme_init(CharterApp *app);
void app_build_settings(CharterApp *app);
void app_media_keys_init(CharterApp *app);
void app_media_keys_update(CharterApp *app);

void app_download_start(CharterApp *app);
void app_download_search(CharterApp *app, const char *query);
void app_download_tools_refresh(CharterApp *app);
void app_download_setup(CharterApp *app);
