/* Exercise real presence/config code without opening the UI or connecting to Discord. */
#define wWinMain charter_unused_app_entry
#include "../src/main.c"
#include <assert.h>

static void check_private_presence(void) {
    char payload[6144];
    assert(discord_build_presence(payload, sizeof(payload)) > 0);
    assert(strstr(payload, "Listening to blacklisted song") && !strstr(payload, "Private"));
    puts(payload);
}

int wmain(int argc, wchar_t **argv) {
    assert(argc == 2);
    wcscpy(g_playing_path, L"C:\\Privacy fixture.wav");
    wcscpy(g_playing_title, L"Private song title");
    wcscpy(g_playing_artist, L"Private artist");
    g_is_playing = TRUE;
    char payload[6144];
    MediaFlagEntry *flag = ensure_media_flag(g_playing_path);
    assert(flag);
    flag->blacklisted = TRUE;

    /* The default exposes normal playback; privacy keeps a generic activity. */
    assert(!g_discord_hide_blacklisted);
    assert(discord_build_presence(payload, sizeof(payload)) > 0);
    assert(strstr(payload, "Private song title") && !strstr(payload, "buttons"));
    g_discord_hide_blacklisted = TRUE;
    check_private_presence();
    g_playing_is_video = TRUE;
    check_private_presence();
    g_playing_is_video = FALSE;

    /* A stopped blacklisted track must return to the normal idle activity. */
    g_is_playing = FALSE;
    assert(discord_build_presence(payload, sizeof(payload)) > 0);
    assert(strstr(payload, "Browsing the library") && !strstr(payload, "blacklisted song"));
    g_is_playing = TRUE;

    /* A playlist blacklist still hides paused media after navigating to Settings. */
    flag->blacklisted = FALSE;
    g_playlist_count = 1;
    g_playlists[0].blacklisted_paths = calloc(1, sizeof(wchar_t *));
    assert(g_playlists[0].blacklisted_paths);
    g_playlists[0].blacklisted_paths[0] = dup_wstr(g_playing_path);
    g_playlists[0].blacklist_count = 1;
    g_page = PAGE_SETTINGS;
    g_is_playing = FALSE;
    g_is_paused = TRUE;
    check_private_presence();
    g_discord_hide_blacklisted = FALSE;
    assert(discord_build_presence(payload, sizeof(payload)) > 0);
    assert(strstr(payload, "Private song title") && !strstr(payload, "buttons"));
    g_discord_hide_blacklisted = TRUE;
    free(g_playlists[0].blacklisted_paths[0]);
    free(g_playlists[0].blacklisted_paths);
    g_playlists[0].blacklisted_paths = NULL;
    g_playlists[0].blacklist_count = 0;
    g_playlist_count = 0;
    assert(discord_build_presence(payload, sizeof(payload)) > 0);
    assert(strstr(payload, "Private song title") && !strstr(payload, "buttons"));

    /* Persist both states and keep the other Discord preferences intact. */
    wcsncpy(g_discord_config_path, argv[1], ARRAY_LEN(g_discord_config_path) - 1);
    g_discord_enabled = TRUE;
    assert(save_discord_config());
    g_discord_hide_blacklisted = FALSE;
    load_discord_config();
    assert(g_discord_hide_blacklisted && g_discord_enabled);
    g_discord_hide_blacklisted = FALSE;
    assert(save_discord_config());
    g_discord_hide_blacklisted = TRUE;
    load_discord_config();
    assert(!g_discord_hide_blacklisted && g_discord_enabled);
    assert(g_discord_use_provided && !wcscmp(g_discord_app_id, DISCORD_PROVIDED_APP_ID));

    /* The inline settings command toggles and saves without opening a dialog. */
    g_discord_enabled = FALSE;
    wnd_proc(NULL, WM_COMMAND, MAKEWPARAM(ID_DISCORD_HIDE_BLACKLIST, BN_CLICKED), 0);
    assert(g_discord_hide_blacklisted);
    g_discord_hide_blacklisted = FALSE;
    load_discord_config();
    assert(g_discord_hide_blacklisted && !g_discord_enabled);
    wnd_proc(NULL, WM_COMMAND, MAKEWPARAM(ID_DISCORD_HIDE_BLACKLIST, BN_CLICKED), 0);
    assert(!g_discord_hide_blacklisted);
    puts("Passed: generic private activity, library/playlist blacklist, video, pause/idle, inline toggle, and saved preferences.");
    return 0;
}
