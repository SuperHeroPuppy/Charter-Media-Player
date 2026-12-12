#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define _WIN32_WINNT 0x0A00

#include <winsock2.h>
#include <ws2tcpip.h>
#include <bcrypt.h>
#include <windows.h>
#include "charter_gapi.h"
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <mmsystem.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mfplay.h>
#include <propsys.h>
#include <propkey.h>
#include <propvarutil.h>
#include <oleauto.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <commdlg.h>
#include <urlmon.h>
#include <wchar.h>
#include <wctype.h>
#include <ctype.h>
#include <limits.h>
#include <stdint.h>
#include <time.h>
#include "../resources/resource.h"
#include <stdlib.h>
#include <stdio.h>
#include "camera_frames.h"

#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "urlmon.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfplay.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "propsys.lib")
#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "bcrypt.lib")
#endif

#define APP_CLASS        L"CharterMediaPlayerWindow"
#define STANDALONE_CLASS L"CharterStandalonePlayerWindow"
#define BUTTON_CLASS     L"CharterMediaPlayerButton"
#define SEARCH_CLASS     L"CharterMediaPlayerSearch"
#define INPUT_CLASS      L"CharterMediaPlayerInput"
#define SLIDER_CLASS     L"CharterMediaPlayerSlider"
#define PLAYLIST_DIALOG_CLASS L"CharterMediaPlayerPlaylistDialog"
#define VIDEO_CLASS      L"CharterMediaPlayerVideoWindow"
#define STREAMER_CLASS   L"CharterStreamerSourceWindow"
#define STREAMER_TITLE   L"Charter - Streamer Source"
#define APP_TITLE        L"Charter Media Player"
#define APP_RELEASE_VERSION L"R 1.1.0"
#define APP_RELEASE_NAME L"Call To ORDER"
#define APP_BUILD_NUMBER L"1036-CAM"
#define APP_REGISTERED_NAME L"Charter Media Player"
#define APP_COPYDATA_OPEN_MEDIA 0x434D504DUL

#define ID_OPEN_LIBRARY   1001
#define ID_SEARCH         1002
#define ID_LIST           1003
#define ID_PLAY           1004
#define ID_PAUSE          1005
#define ID_STOP           1006
#define ID_OPEN_FOLDER    1007
#define ID_REFRESH        1008
#define ID_URL            1009
#define ID_DOWNLOAD       1010
#define ID_FORMAT         1011
#define ID_INSTALL_TOOLS  1012
#define ID_NAV_LIBRARY    1013
#define ID_NAV_DOWNLOADS  1014
#define ID_NEW_PLAYLIST   1015
#define ID_PLAYLIST_LIST  1016
#define ID_ADD_PLAYLIST   1017
#define ID_REMOVE_PLAYLIST 1018
#define ID_PREVIOUS       1019
#define ID_NEXT           1020
#define ID_SEEK           1021
#define ID_VOLUME         1022
#define ID_OUTPUT         1023
#define ID_NAV_SETTINGS   1024
#define ID_EDIT_PLAYLIST  1025
#define ID_REFRESH_OUTPUTS 1026
#define ID_IMPORT_MEDIA   1027
#define ID_VIDEO_PLAY     1028
#define ID_VIDEO_SEEK     1029
#define ID_DELETE_MEDIA   1030
#define ID_LOOP           1031
#define ID_SHUFFLE        1032
#define ID_STAR_MEDIA     1033
#define ID_HEART_MEDIA    1034
#define ID_RESOLUTION     1035
#define ID_DISCORD_TOGGLE 1036
#define ID_DISCORD_APP_ID 1037
#define ID_DISCORD_SAVE   1038
#define ID_DISCORD_MODE   1039
#define ID_MIGRATE_STORAGE 1040
#define ID_VIDEO_FULLSCREEN 1041
#define ID_DEFAULT_APPS    1042
#define ID_BACKGROUND_LISTENING 1043
#define ID_PINNED_BACKGROUND 1044
#define ID_COMPACT_MINIMIZE 1068
#define ID_TRAY_RESTORE     1045
#define ID_TRAY_EXIT        1046
#define ID_TRAY_PREVIOUS    1047
#define ID_TRAY_PLAY_PAUSE  1048
#define ID_TRAY_NEXT        1049
#define ID_TRAY_SETTINGS    1050
#define ID_SOURCE           1051
#define ID_THEME_SELECT     1052
#define ID_THEME_NEW        1053
#define ID_THEME_EDIT       1054
#define ID_THEME_BACK       1055
#define ID_THEME_SAVE       1056
#define ID_THEME_NAME       1057
#define ID_THEME_BODY_FONT  1058
#define ID_THEME_DISPLAY_FONT 1059
#define ID_THEME_DELETE     1060
#define ID_THEME_IMPORT     1061
#define ID_THEME_EXPORT     1062
#define ID_THEME_REFRESH    1063
#define ID_PRIORITY_MEDIA_KEYS 1064
#define ID_CLEAR_MATCHES    1065
#define ID_QUEUE_TOGGLE     1066
#define ID_QUEUE_LIST       1067
#define ID_LIBRARY_SYNC     1069
#define ID_DISCORD_HIDE_BLACKLIST 1071
#define ID_STREAMER_SOURCE 1072
#define ID_STREAMER_PREVIEW 1073
#define ID_STREAMER_COPY_PATH 1074
#define ID_STREAMER_STOP 1075
#define ID_STREAMER_CAMERA 1076
#define ID_THEME_MEDIA_TYPE_BADGES 1077

#define DISCORD_PROVIDED_APP_ID L"1552645707192733697"

#define ID_FMT_MP3       2001
#define ID_FMT_M4A       2002
#define ID_FMT_OPUS      2003
#define ID_FMT_FLAC      2004
#define ID_FMT_WAV       2005
#define ID_FMT_ORIGINAL  2006
#define ID_FMT_MP4       2007
#define ID_FMT_OGG       2008
#define ID_RES_BEST      2010
#define ID_RES_2160      2011
#define ID_RES_1440      2012
#define ID_RES_1080      2013
#define ID_RES_720       2014
#define ID_RES_480       2015
#define ID_RES_360       2016
#define ID_SOURCE_YOUTUBE    2020
#define ID_SOURCE_SOUNDCLOUD 2021
#define ID_SOURCE_BANDCAMP   2022
#define ID_SOURCE_VIMEO      2023
#define ID_SOURCE_OTHER      2024
#define ID_SOURCE_SPOTIFY    2025
#define ID_SOURCE_AMAZON     2026
#define ID_SOURCE_SEARCH     2027

#define WM_APP_DOWNLOAD_UPDATE (WM_APP + 20)
#define WM_APP_DOWNLOAD_DONE   (WM_APP + 21)
#define WM_APP_PLAYLIST_ENTRY  (WM_APP + 73)
#define DOWNLOAD_REFRESH_TIMER 6
#define WM_APP_MATCH_READY     (WM_APP + 23)
#define WM_APP_TOOLS_DONE      (WM_APP + 22)
#define WM_APP_AUDIO_COMPLETE  (WM_APP + 40)
#define WM_APP_SLIDER_CHANGED  (WM_APP + 41)
#define WM_APP_VIDEO_COMPLETE  (WM_APP + 42)
#define WM_APP_LIBRARY_BATCH   (WM_APP + 43)
#define WM_APP_LIBRARY_DONE    (WM_APP + 44)
#define WM_APP_VIDEO_AUDIO_READY (WM_APP + 45)
#define WM_APP_VIDEO_ACTIVITY    (WM_APP + 46)
#define WM_APP_VIDEO_MEDIA_READY (WM_APP + 47)
#define WM_APP_CHILD_READY (WM_APP + 60)
#define WM_APP_CHILD_TOGGLE (WM_APP + 61)
#define WM_APP_CHILD_SEEK (WM_APP + 62)
#define WM_APP_CHILD_VOLUME (WM_APP + 63)
#define WM_APP_CHILD_POSITION (WM_APP + 64)
#define WM_APP_CHILD_ENDED (WM_APP + 65)
#define WM_APP_CHILD_DURATION (WM_APP + 66)
#define WM_APP_CHILD_OUTPUT (WM_APP + 67)
#define WM_APP_BACKGROUND_TRAY   (WM_APP + 48)
#define WM_APP_PRIORITY_MEDIA_KEY (WM_APP + 49)
#define WM_APP_MATCH_THUMBNAIL (WM_APP + 50)

#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

typedef enum ThemeColor {
    TC_BG, TC_CARD, TC_CARD_ALT, TC_SURFACE, TC_SURFACE_HOVER,
    TC_SURFACE_PRESS, TC_BORDER, TC_BORDER_SOFT, TC_TEXT, TC_TEXT_DIM,
    TC_TEXT_FAINT, TC_ACCENT, TC_ACCENT_HOVER, TC_ACCENT_PRESS,
    TC_ACCENT_TEXT, TC_SELECTED, TC_HEADER, TC_SIDEBAR, TC_PLAYER,
    TC_PLAYER_TOP, TC_BLACKLIST, TC_BLACKLIST_DARK, TC_SLIDER_TRACK, TC_COUNT
} ThemeColor;

static COLORREF g_theme_colors[TC_COUNT];
static wchar_t g_theme_body_font[LF_FACESIZE] = L"Segoe UI Variable Text";
static wchar_t g_theme_display_font[LF_FACESIZE] = L"Segoe UI Variable Display";
static BOOL g_theme_is_light;

#define C_BG             g_theme_colors[TC_BG]
#define C_CARD           g_theme_colors[TC_CARD]
#define C_CARD_ALT       g_theme_colors[TC_CARD_ALT]
#define C_SURFACE        g_theme_colors[TC_SURFACE]
#define C_SURFACE_HOVER  g_theme_colors[TC_SURFACE_HOVER]
#define C_SURFACE_PRESS  g_theme_colors[TC_SURFACE_PRESS]
#define C_BORDER         g_theme_colors[TC_BORDER]
#define C_BORDER_SOFT    g_theme_colors[TC_BORDER_SOFT]
#define C_TEXT           g_theme_colors[TC_TEXT]
#define C_TEXT_DIM       g_theme_colors[TC_TEXT_DIM]
#define C_TEXT_FAINT     g_theme_colors[TC_TEXT_FAINT]
#define C_ACCENT         g_theme_colors[TC_ACCENT]
#define C_ACCENT_HOVER   g_theme_colors[TC_ACCENT_HOVER]
#define C_ACCENT_PRESS   g_theme_colors[TC_ACCENT_PRESS]
#define C_ACCENT_TEXT    g_theme_colors[TC_ACCENT_TEXT]
#define C_SELECTED       g_theme_colors[TC_SELECTED]
#define C_HEADER         g_theme_colors[TC_HEADER]
#define C_SIDEBAR        g_theme_colors[TC_SIDEBAR]
#define C_PLAYER         g_theme_colors[TC_PLAYER]
#define C_PLAYER_TOP     g_theme_colors[TC_PLAYER_TOP]
#define C_BLACKLIST      g_theme_colors[TC_BLACKLIST]
#define C_BLACKLIST_DARK g_theme_colors[TC_BLACKLIST_DARK]
#define C_SLIDER_TRACK   g_theme_colors[TC_SLIDER_TRACK]

#define BTN_HOVER        0x01
#define BTN_PRESSED      0x02

typedef struct Track {
    wchar_t *path;
    wchar_t *title;
    wchar_t *artist;
    wchar_t *folder;
    wchar_t extension[16];
    ULONGLONG size_bytes;
    ULONGLONG last_write_time;
    LONGLONG duration_100ns;
    int image_index;
    BOOL is_video;
    BOOL starred;
    BOOL liked;
    BOOL blacklisted;
} Track;

typedef struct PlaylistInfo {
    wchar_t name[128];
    wchar_t path[MAX_PATH * 4];
    wchar_t icon_path[MAX_PATH * 4];
    HBITMAP artwork;
    wchar_t **blacklisted_paths;
    size_t blacklist_count;
    BOOL is_builtin;
} PlaylistInfo;

typedef struct MediaFlagEntry {
    wchar_t *path;
    BOOL starred;
    BOOL liked;
    BOOL blacklisted;
} MediaFlagEntry;

enum ShuffleMode {
    SHUFFLE_OFF = 0,
    SHUFFLE_STANDARD = 1,
    SHUFFLE_SMART = 2
};

typedef struct AudioOutput {
    wchar_t name[256];
    UINT device_id;
} AudioOutput;

enum AppPage {
    PAGE_LIBRARY = 0,
    PAGE_DOWNLOADS = 1,
    PAGE_PLAYLIST = 2,
    PAGE_SETTINGS = 3
};

static HINSTANCE g_instance;
static HICON g_app_icon;
static HICON g_app_icon_small;
static HICON g_icon_home;
static HICON g_icon_downloads;
static HICON g_icon_settings;
static HICON g_icon_folder;
static HICON g_icon_add;
static HICON g_icon_trash;
static HICON g_icon_pencil;
static HICON g_icon_search;
static HICON g_icon_close;
static HICON g_icon_refresh;
static HICON g_icon_loop;
static HICON g_icon_shuffle;
static HICON g_icon_smart;
static HICON g_icon_blacklist;
static HICON g_icon_star;
static HICON g_icon_heart;
static HICON g_icon_musical;
static HICON g_icon_youtube;
static HWND g_main;
static HWND g_open_library;
static HWND g_refresh;
static HWND g_search_box;
static HWND g_search;
static HWND g_list;
static HWND g_queue_list;
static HWND g_queue_toggle;
static HWND g_play;
static HWND g_open_folder;
static HWND g_list_header;
static HWND g_url_box;
static HWND g_url_edit;
static HWND g_download;
static HWND g_clear_matches;
static HWND g_format;
static HWND g_source;
static HWND g_install_tools;
static HWND g_nav_library;
static HWND g_nav_downloads;
static HWND g_nav_settings;
static HWND g_new_playlist;
static HWND g_playlist_list;
static HWND g_add_playlist;
static HWND g_remove_playlist;
static HWND g_edit_playlist;
static HWND g_refresh_outputs;
static HWND g_import_media;
static HWND g_previous;
static HWND g_next;
static HWND g_seek;
static HWND g_volume;
static HWND g_output;
static HWND g_video_window;
static HWND g_video_surface;
static HWND g_video_play;
static HWND g_video_seek;
static HWND g_video_fullscreen_button;
static HWND g_delete_media;
static HWND g_loop;
static HWND g_shuffle;
static HWND g_star_media;
static HWND g_heart_media;
static HWND g_resolution;
static HWND g_discord_toggle;
static HWND g_discord_app_id_edit;
static HWND g_discord_save;
static HWND g_discord_mode;
static HWND g_discord_privacy;
static HWND g_migrate_storage;
static HWND g_library_sync_button;
static HWND g_streamer_source_button;
static HWND g_streamer_source;
static BOOL g_streamer_enabled;
static HWND g_default_apps;
static HWND g_background_listening;
static HWND g_compact_minimize;
static HWND g_pinned_background;
static HWND g_priority_media_keys;
static HWND g_theme_select;
static HWND g_theme_new;
static HWND g_theme_edit;
static HWND g_theme_delete;
static HWND g_theme_import;
static HWND g_theme_export;
static HWND g_theme_refresh;
static HWND g_theme_back;
static HWND g_theme_save;
static HWND g_theme_name_edit;
static HWND g_theme_body_font_button;
static HWND g_theme_display_font_button;
static HWND g_theme_media_type_badges_button;

static HFONT g_font_body;
static HFONT g_font_body_semibold;
static HFONT g_font_small;
static HFONT g_font_small_semibold;
static HFONT g_font_title;
static HFONT g_font_section;
static HBRUSH g_search_brush;
static HBRUSH g_sidebar_brush;

static Track *g_tracks;
static size_t g_track_count;
static size_t g_track_capacity;
static size_t g_visible_count;
static wchar_t g_library_root[MAX_PATH * 4] = L"Preparing library...";
static wchar_t g_app_data_root[MAX_PATH * 4] = L"";
static wchar_t g_tools_root[MAX_PATH * 4] = L"";
static wchar_t g_playlists_root[MAX_PATH * 4] = L"";
static wchar_t g_playlist_icons_root[MAX_PATH * 4] = L"";
static wchar_t g_media_flags_path[MAX_PATH * 4] = L"";
static wchar_t g_library_order_path[MAX_PATH * 4] = L"";
static wchar_t g_discord_config_path[MAX_PATH * 4] = L"";
static wchar_t g_player_config_path[MAX_PATH * 4] = L"";
static wchar_t g_themes_root[MAX_PATH * 4] = L"";
static wchar_t g_legacy_app_data_root[MAX_PATH * 4] = L"";
static wchar_t g_new_app_data_root[MAX_PATH * 4] = L"";
static BOOL g_using_legacy_storage;
static BOOL g_legacy_storage_available;
static BOOL g_storage_migration_requested;
static wchar_t g_migration_status[512] = L"Checking for legacy Charter Music Browser storage...";
static wchar_t g_ytdlp_path[MAX_PATH * 4] = L"";
static wchar_t g_ffmpeg_path[MAX_PATH * 4] = L"";
static wchar_t g_qjs_path[MAX_PATH * 4] = L"";
static wchar_t g_download_format[24] = L"MP3";
static int g_download_source = ID_SOURCE_YOUTUBE;
static wchar_t g_video_resolution[24] = L"BEST";
static wchar_t g_download_status[1024] = L"Ready. Paste a link to add audio or video to the Charter library.";
static wchar_t g_status_text[1024] = L"Preparing the Charter music library...";
static BOOL g_library_ready;
static volatile LONG g_library_load_generation;
static volatile LONG g_library_worker_count;
static size_t g_library_details_loaded;
static size_t g_library_details_total;
static BOOL g_is_playing;
static BOOL g_is_paused;
static enum AppPage g_page = PAGE_LIBRARY;
static size_t g_current_track_index = (size_t)-1;
static int g_volume_percent = 78;
static wchar_t g_audio_output_preference[256] = L"System default";
static BOOL g_player_preferences_dirty;
static ULONGLONG g_player_preferences_changed_at;
static BOOL g_seek_dragging;
static BOOL g_loop_enabled;
static enum ShuffleMode g_shuffle_mode;
static wchar_t **g_playback_history;
static size_t g_playback_history_count;
static size_t g_playback_history_capacity;
static size_t g_playback_history_cursor = (size_t)-1;
static wchar_t **g_playback_queue;
static size_t g_playback_queue_count;
static size_t g_playback_queue_position;
static wchar_t **g_manual_queue;
static size_t g_manual_queue_count;
static wchar_t **g_queue_excluded;
static size_t g_queue_excluded_count;
static BOOL g_queue_view;
typedef struct QueueViewEntry {
    size_t track_index;
    BOOL manual;
} QueueViewEntry;
static QueueViewEntry *g_queue_view_entries;
static size_t g_queue_view_entry_count;
static BOOL g_discord_enabled;
static BOOL g_discord_hide_blacklisted;
static BOOL g_discord_use_provided = TRUE;
static wchar_t g_discord_app_id[32] = DISCORD_PROVIDED_APP_ID;
static wchar_t g_discord_custom_app_id[32] = L"";
static wchar_t g_discord_status[256] = L"Disabled";
static HANDLE g_discord_pipe = INVALID_HANDLE_VALUE;
static ULONGLONG g_discord_last_attempt;
static ULONGLONG g_discord_last_update;
static volatile LONG g_discord_dirty = 1;
static ULONGLONG g_discord_revision;
static ULONGLONG g_discord_changed_at;
static ULONGLONG g_discord_nonce;
static wchar_t g_playing_path[MAX_PATH * 4] = L"";
static wchar_t g_playing_title[768] = L"";
static wchar_t g_playing_artist[512] = L"";
static BOOL g_playing_is_video;
static BOOL g_external_playback;
static BOOL g_external_launch;
static BOOL g_micro_mode;
enum StandaloneRole { STANDALONE_NONE, STANDALONE_VIDEO, STANDALONE_AUDIO };
static enum StandaloneRole g_standalone_role;
static HWND g_standalone_parent;
static HANDLE g_child_process;
static HWND g_child_window;
static BOOL g_pending_child_toggle;
static BOOL g_pending_child_output;
static LONGLONG g_standalone_start_position;
static BOOL g_standalone_start_paused;
static wchar_t g_micro_media_path[MAX_PATH * 4] = L"";
static int g_volume_before_mute = 78;
/* The compact capture frame remains available for ordinary Windows minimize. */
static BOOL g_compact_background_enabled;
static BOOL g_compact_mode;
static BOOL g_compact_resize_in_progress;
static BOOL g_compact_pinned_active;
static WINDOWPLACEMENT g_restore_window_placement;
static BOOL g_background_listening_enabled;
static BOOL g_pinned_background_enabled;
static BOOL g_priority_media_keys_enabled;
static HHOOK g_priority_media_keys_hook;
static unsigned int g_priority_media_keys_pressed;
static BOOL g_force_exit_requested;
static BOOL g_background_hidden;
static BOOL g_background_tray_visible;
static UINT g_taskbar_created_message;
static BOOL g_list_dragging;
static BOOL g_list_populating;
static BOOL g_list_columns_adjusting;
static BOOL g_list_columns_user_resized;
static int g_list_last_resized_column = -1;
static int g_list_drag_start = -1;
static int g_list_drag_target = -1;
static int g_list_hover_row = -1;
static PlaylistInfo g_playlists[128];
static int g_playlist_count;
static int g_active_playlist = -1;
static wchar_t **g_playlist_tracks;
static size_t g_playlist_track_count;
static AudioOutput g_audio_outputs[64];
static int g_audio_output_count;
static int g_audio_output_index;
static MediaFlagEntry *g_media_flags;
static size_t g_media_flag_count;
static HWAVEOUT g_waveout;
static HANDLE g_playback_thread;
static HANDLE g_playback_stop_event;
static CRITICAL_SECTION g_audio_lock;
static volatile LONG64 g_player_position;
static volatile LONG64 g_player_duration;
static volatile LONG g_playback_failed;
static volatile LONG g_playback_generation;
static IMFPMediaPlayer *g_video_player;
static HANDLE g_video_audio_start_event;
static BOOL g_video_uses_custom_audio;
static BOOL g_video_media_ready;
static BOOL g_video_audio_ready;
static BOOL g_video_audio_failed;
static BOOL g_video_start_dispatched;
static BOOL g_video_reached_end;
static volatile LONG g_video_audio_generation;
static BOOL g_video_fullscreen;
static BOOL g_video_controls_visible = TRUE;
static ULONGLONG g_video_last_activity;
static WINDOWPLACEMENT g_video_windowed_placement;
static LONG_PTR g_video_windowed_style;
static LONG_PTR g_video_windowed_ex_style;
static HIMAGELIST g_track_images;
static UINT g_dpi = 96;
static WNDPROC g_old_search_edit_proc;
static WNDPROC g_old_url_edit_proc;
static HANDLE g_tools_thread;
static volatile LONG g_downloading;
static volatile LONG g_installing_tools;
static volatile LONG g_pending_download;
static volatile LONG g_pending_need_ffmpeg;
static volatile LONG g_pending_playback;
static size_t g_pending_playback_index = (size_t)-1;
static LONGLONG g_pending_playback_position;
static BOOL g_pending_playback_paused;
static BOOL g_pending_playback_external;
static wchar_t g_pending_external_path[MAX_PATH * 4] = L"";
static int g_download_percent = -1;

enum DownloadProgressKind {
    DOWNLOAD_LOG = 0, DOWNLOAD_ITEM, DOWNLOAD_TRANSFER, DOWNLOAD_PROCESSING, DOWNLOAD_SAVED,
    DOWNLOAD_WAITING
};

typedef struct DownloadUpdate {
    void *job;
    int percent;
    wchar_t text[768];
    enum DownloadProgressKind kind;
    wchar_t title[512];
    ULONGLONG downloaded_bytes;
    ULONGLONG total_bytes;
    double bytes_per_second;
    int eta_seconds;
    int playlist_index;
    int playlist_total;
} DownloadUpdate;

typedef struct LibraryItemResult {
    wchar_t *path;
    wchar_t *title;
    wchar_t *artist;
    HBITMAP thumbnail;
    ULONGLONG size_bytes;
    ULONGLONG last_write_time;
    LONGLONG duration_100ns;
} LibraryItemResult;

typedef struct LibraryBatchResult {
    LONG generation;
    size_t count;
    LibraryItemResult items[];
} LibraryBatchResult;

static BOOL create_directory_if_needed(const wchar_t *path);
static BOOL file_exists(const wchar_t *path);
static BOOL valid_youtube_id(const wchar_t *id);
static void start_install_tools(void);
static Track *selected_track(void);
static void populate_list(void);
static void refresh_library(void);
static void update_button_enabled_state(void);
static void layout_ui(HWND hwnd);
static void update_page_visibility(void);
static void streamer_source_changed(void);
static void slider_set_value(HWND hwnd, int value);
static BOOL show_playlist_editor(int playlist_index);
static void stop_playback(void);
static void pause_resume(void);
static void player_seek_to(LONGLONG position);
static LONGLONG player_position_100ns(void);
static BOOL play_external_media_at(const wchar_t *path, LONGLONG start_position,
                                   BOOL start_paused);
static BOOL handle_media_app_command(LPARAM lParam);
static BOOL handle_media_command(int command);
static BOOL apply_priority_media_keys(void);
static void stop_priority_media_keys(void);
static BOOL set_playlist_path_blacklisted(PlaylistInfo *playlist,
                                          const wchar_t *path, BOOL value);
static void reset_playback_queue(BOOL clear_history);
static void populate_queue_view(void);
static int selected_row(void);
static size_t track_index_for_row(int row);
static size_t track_index_for_path(const wchar_t *path);
static BOOL path_in_array(wchar_t **paths, size_t count, const wchar_t *path,
                          size_t start);
static void clear_path_array(wchar_t ***paths, size_t *count);
static BOOL set_track_liked(size_t index, BOOL value);
static void populate_list_preserving_position(void);
static BOOL auto_queue_path_excluded(const wchar_t *path);
static BOOL build_shuffle_queue(void);
static BOOL append_playback_history(const wchar_t *path);
static void update_background_tray_icon(void);
static void enter_micro_player_mode(void);
static void layout_micro_player(HWND hwnd);
static BOOL register_media_file_handlers(void);
static void open_default_apps_settings(void);
static void load_discord_config(void);
static BOOL save_discord_config(void);
static void load_player_preferences(void);
static BOOL save_player_preferences(void);
static void mark_player_preferences_dirty(void);
static void discord_tick(void);
static void discord_disconnect(BOOL clear_presence);
static void discord_mark_dirty(void);
static void start_library_details_loading(void);
static BOOL perform_requested_storage_migration(void);
static void wait_for_library_workers(void);
static BOOL launch_standalone_player(const wchar_t *path, BOOL video,
                                     HWND parent, LONGLONG position, BOOL paused);
static void stop_standalone_child(void);
static void initialize_standalone_preferences(void);
static void create_standalone_ui(HWND hwnd);
static void create_fonts(void);
static void apply_active_theme(void);
static void initialize_theme_palette(void);
static void load_themes(void);
static void enable_dark_app_mode(void);
