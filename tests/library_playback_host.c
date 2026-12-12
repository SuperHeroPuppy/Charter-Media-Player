/* Real Win32 list controls and memory rendering, with no visible windows/audio. */
#define wWinMain charter_unused_app_entry
#include "../src/main.c"
#include <assert.h>

static void check_theme_media_type_badges(const wchar_t *directory) {
    ThemeEntry custom = { L"Badge fixture", L"badges.json", 3 };
    assert(wcslen(directory) < ARRAY_LEN(g_themes_root));
    wcscpy(g_themes_root, directory);
    wchar_t path[MAX_PATH * 4];
    theme_file_path(custom.file_name, path, ARRAY_LEN(path));

    g_active_theme_index = 1;
    g_theme_builder_open = TRUE;
    theme_toggle_media_type_badges();
    assert(theme_save_entry(&custom));
    initialize_theme_palette();
    assert(theme_read_entry(&custom));

    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bitmap = CreateBitmap(64, 64, 1, 32, NULL);
    assert(dc && bitmap);
    HGDIOBJ old = SelectObject(dc, bitmap);
    RECT art = {0, 0, 64, 64};
    COLORREF background = RGB(230, 12, 200);
    HBRUSH brush = CreateSolidBrush(background);
    FillRect(dc, &art, brush);
    draw_media_type_badge(dc, art, FALSE);
    draw_media_type_badge(dc, art, TRUE);
    assert(GetPixel(dc, 54, 54) == background);

    /* Older files lack the preference. Selecting one must restore the badges
       even immediately after using a theme that hides them. */
    assert(write_utf8_theme_file(path, L"{\"schema\":1,\"name\":\"Legacy\",\"colors\":{}}"));
    assert(theme_read_entry(&custom));
    draw_media_type_badge(dc, art, TRUE);
    assert(GetPixel(dc, 54, 54) != background);
    SelectObject(dc, old);
    DeleteObject(brush);
    DeleteObject(bitmap);
    DeleteDC(dc);
    g_theme_builder_open = FALSE;
    g_active_theme_index = 0;
    g_themes_root[0] = L'\0';
    initialize_theme_palette();
    puts("Passed: hidden audio and video badges are saved with the theme and legacy themes still display them.");
}

static void check_media_length(const wchar_t *directory) {
    wchar_t path[MAX_PATH * 4], label[104];
    swprintf(path, ARRAY_LEN(path), L"%ls\\duration.wav", directory);
    assert(SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED)));
    assert(SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_FULL)));
    LONGLONG duration = 0;
    read_track_metadata(path, NULL, NULL, &duration);
    assert(duration == 0 || duration == 20000000);
    assert(probe_track_duration(path) == 20000000);
    LibraryItemResult result = {
        .path = path, .size_bytes = 32044, .last_write_time = 10,
        .duration_100ns = 20000000
    };
    assert(store_media_details_cache(&result));
    assert(add_track(path, result.size_bytes, result.last_write_time));
    format_media_size_and_length(&g_tracks[0], label, ARRAY_LEN(label));
    assert(wcsstr(label, L"\x00b7  0:02"));
    assert(add_track(path, result.size_bytes, result.last_write_time + 1));
    format_media_size_and_length(&g_tracks[1], label, ARRAY_LEN(label));
    assert(!wcsstr(label, L"0:02"));
    free_tracks();
    free_media_details_cache();
    MFShutdown();
    CoUninitialize();
    puts("Passed: WAV duration probe, file-size and length label, duration cache and file-change invalidation.");
}

static uint32_t streamer_image_hash(void) {
    FILE *image = _wfopen(g_streamer_image_path, L"rb");
    assert(image);
    BITMAPFILEHEADER file;
    BITMAPINFOHEADER info;
    assert(fread(&file, sizeof(file), 1, image) == 1 && file.bfType == 0x4d42);
    assert(fread(&info, sizeof(info), 1, image) == 1 && info.biBitCount == 24);
    assert(info.biWidth == S(STREAMER_WIDTH) && info.biHeight == S(STREAMER_HEIGHT));
    assert(fseek(image, file.bfOffBits, SEEK_SET) == 0);
    uint32_t hash = 2166136261u;
    for (DWORD i = 0; i < info.biSizeImage; ++i) {
        int byte = fgetc(image);
        assert(byte != EOF);
        hash = (hash ^ (unsigned char)byte) * 16777619u;
    }
    assert(fgetc(image) == EOF);
    fclose(image);
    return hash;
}

static void check_compact_windows(const wchar_t *directory) {
    HDESK original = GetThreadDesktop(GetCurrentThreadId());
    HDESK desktop = CreateDesktopW(L"CharterRegressionDesktop", NULL, NULL, 0,
        DESKTOP_CREATEWINDOW | DESKTOP_READOBJECTS | DESKTOP_WRITEOBJECTS, NULL);
    assert(desktop && SetThreadDesktop(desktop));
    assert(register_classes());
    g_main = CreateWindowExW(0, L"STATIC", APP_TITLE, WS_OVERLAPPEDWINDOW,
        50, 50, 1020, 700, NULL, NULL, g_instance, NULL);
    assert(g_main);
    WINDOWPLACEMENT before = { .length = sizeof(before) };
    ShowWindow(g_main, SW_SHOWMAXIMIZED);
    assert(IsZoomed(g_main) && GetWindowPlacement(g_main, &before));
    g_compact_background_enabled = g_pinned_background_enabled = TRUE;
    enter_compact_mode(TRUE);
    RECT pinned;
    assert(g_compact_pinned_active && !IsZoomed(g_main) && !IsIconic(g_main));
    assert(GetWindowRect(g_main, &pinned));
    assert(pinned.right - pinned.left == S(560) && pinned.bottom - pinned.top == S(132));
    leave_compact_mode();
    WINDOWPLACEMENT after = { .length = sizeof(after) };
    assert(IsZoomed(g_main) && GetWindowPlacement(g_main, &after));
    assert(EqualRect(&after.rcNormalPosition, &before.rcNormalPosition));
    assert(!(GetWindowLongPtrW(g_main, GWL_EXSTYLE) & WS_EX_TOPMOST));

    wcscpy(g_app_data_root, directory);
    swprintf(g_player_config_path, ARRAY_LEN(g_player_config_path),
              L"%ls\\streamer-test.cfg", directory);
    show_streamer_source();
    HWND source = g_streamer_source;
    assert(source && !GetWindow(source, GW_OWNER));
    ShowWindow(g_main, SW_HIDE);
    assert(IsWindowVisible(source));
    show_streamer_source();
    assert(g_streamer_source == source);
    ValidateRect(source, NULL);
    g_is_playing = TRUE;
    set_playing_snapshot_values(L"test.wav", L"First track", L"Test artist", FALSE);
    assert(GetUpdateRect(source, NULL, FALSE));
    wchar_t title[64];
    GetWindowTextW(source, title, ARRAY_LEN(title));
    assert(wcscmp(title, STREAMER_TITLE) == 0);
    SendMessageW(source, WM_CLOSE, 0, 0);
    assert(!g_streamer_source && !IsWindowVisible(g_main) && g_streamer_enabled);
    uint32_t idle = streamer_image_hash();
    WIN32_FILE_ATTRIBUTE_DATA old, updated;
    assert(GetFileAttributesExW(g_streamer_image_path, GetFileExInfoStandard, &old));
    g_streamer_next_update = 0;
    wnd_proc(g_main, WM_TIMER, 1, 0);
    uint32_t first = streamer_image_hash();
    assert(first != idle && !g_streamer_image_dirty);
    assert(GetFileAttributesExW(g_streamer_image_path, GetFileExInfoStandard, &updated));
    assert(CompareFileTime(&updated.ftLastWriteTime, &old.ftLastWriteTime) > 0);
    set_playing_snapshot_values(L"other.wav", L"Second track", L"Second artist", FALSE);
    g_streamer_next_update = 0;
    wnd_proc(g_main, WM_TIMER, 1, 0);
    assert(streamer_image_hash() != first);
    /* The camera publisher also renders independently of either window. */
    CharterCameraFrames *camera = calloc(1, sizeof(*camera));
    assert(camera);
    g_camera_frames = camera;
    wnd_proc(g_main, WM_TIMER, 1, 0);
    assert(camera->active && !(camera->sequence & 1));
    assert(camera->pixels[0] == 16); /* Black area outside the centered card. */
    assert(camera->pixels[CAMERA_WIDTH * (CAMERA_HEIGHT / 2) + CAMERA_WIDTH - 5] > 16);
    LONG sequence = camera->sequence;
    set_playing_snapshot_values(L"third.wav", L"Third track", L"Third artist", FALSE);
    wnd_proc(g_main, WM_TIMER, 1, 0);
    assert(camera->sequence > sequence);
    g_camera_frames = NULL;
    free(camera);
    assert(save_player_preferences());
    g_streamer_enabled = FALSE;
    load_player_preferences();
    assert(g_streamer_enabled);
    stop_streamer_source();
    assert(!g_streamer_enabled && streamer_image_hash() == idle);
    set_playing_snapshot_values(L"ignored.wav", L"After stop", L"Test artist", FALSE);
    wnd_proc(g_main, WM_TIMER, 1, 0);
    assert(streamer_image_hash() == idle);
    g_streamer_image_path[0] = g_player_config_path[0] = g_app_data_root[0] = L'\0';
    g_is_playing = FALSE;
    g_playing_path[0] = g_playing_title[0] = g_playing_artist[0] = L'\0';
    g_compact_background_enabled = g_pinned_background_enabled = FALSE;
    DestroyWindow(g_main);
    g_main = NULL;
    assert(SetThreadDesktop(original));
    CloseDesktop(desktop);
    puts("Passed: pinned-frame restore, independent Streamer Source preview, live OBS image with both windows hidden, and start/stop preferences.");
}

static void rows(const size_t *indices, size_t count) {
    ListView_DeleteAllItems(g_list);
    int visible = 0;
    for (size_t i = 0; i < count; ++i) insert_track_list_row(indices[i], &visible);
}

static void check_idle_start(void) {
    size_t all[] = {0, 1, 2};
    rows(all, ARRAY_LEN(all));
    g_page = PAGE_LIBRARY;
    MediaFlagEntry *blocked = ensure_media_flag(g_tracks[0].path);
    assert(blocked);
    blocked->blacklisted = TRUE;
    for (int mode = SHUFFLE_OFF; mode <= SHUFFLE_SMART; ++mode) {
        g_shuffle_mode = (enum ShuffleMode)mode;
        unsigned seen = 0;
        for (int attempt = 0; attempt < 100; ++attempt) {
            reset_playback_queue(FALSE);
            size_t index = initial_automatic_track();
            assert(index == 1 || index == 2);
            seen |= 1u << index;
        }
        assert(seen == 6);
    }
    /* A playlist has its own blacklist and cannot choose outside its rows. */
    g_page = PAGE_PLAYLIST;
    g_active_playlist = 1;
    assert(set_playlist_path_blacklisted(&g_playlists[1], g_tracks[1].path, TRUE));
    size_t subset[] = {0, 1};
    rows(subset, ARRAY_LEN(subset));
    for (int mode = SHUFFLE_OFF; mode <= SHUFFLE_SMART; ++mode) {
        g_shuffle_mode = (enum ShuffleMode)mode;
        reset_playback_queue(FALSE);
        assert(initial_automatic_track() == 0);
    }
    assert(set_playlist_path_blacklisted(&g_playlists[1], g_tracks[0].path, TRUE));
    reset_playback_queue(FALSE);
    assert(initial_automatic_track() == (size_t)-1);
    assert(set_playlist_path_blacklisted(&g_playlists[1], g_tracks[0].path, FALSE));
    assert(set_playlist_path_blacklisted(&g_playlists[1], g_tracks[1].path, FALSE));
    blocked->blacklisted = FALSE;
    g_page = PAGE_LIBRARY;
    g_active_playlist = -1;

    /* Smart Shuffle's first choice still observes the recent-creator cooldown. */
    rows(all, ARRAY_LEN(all));
    g_shuffle_mode = SHUFFLE_SMART;
    assert(append_playback_history(g_tracks[0].path));
    for (int attempt = 0; attempt < 30; ++attempt) {
        reset_playback_queue(FALSE);
        size_t index = initial_automatic_track();
        assert(index == 1 || index == 2);
    }
    reset_playback_queue(TRUE);

    size_t single[] = {0};
    rows(single, 1);
    g_current_track_index = 0; /* A previously stopped track remains eligible. */
    for (int mode = SHUFFLE_OFF; mode <= SHUFFLE_SMART; ++mode) {
        g_shuffle_mode = (enum ShuffleMode)mode;
        reset_playback_queue(FALSE);
        assert(initial_automatic_track() == 0);
    }
    assert(enqueue_manual_track(g_tracks[2].path, TRUE));
    assert(initial_automatic_track() == 0 && g_manual_queue_count == 1);
    reset_playback_queue(TRUE);
    g_current_track_index = (size_t)-1;
    update_button_enabled_state();
    assert(IsWindowEnabled(g_play));

    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bitmap = CreateBitmap(48, 48, 1, 32, NULL);
    HGDIOBJ old = SelectObject(dc, bitmap);
    paint_button(g_play, dc);
    assert(GetPixel(dc, 8, 22) == blend_color(C_SURFACE, C_TEXT, 20));
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
    rows(NULL, 0);
    update_button_enabled_state();
    assert(!IsWindowEnabled(g_play));
    puts("Passed: idle Play enable/color, random starts in all shuffle modes, creator cooldown, playlist scope/blacklist, single-item and empty libraries.");
}

static void fixture_playing(size_t index) {
    g_current_track_index = index;
    wcscpy(g_playing_path, g_tracks[index].path);
    g_is_playing = TRUE;
    g_is_paused = FALSE;
}

static void check_previous_start(void) {
    size_t subset[] = {0, 1, 2, 3, 4, 5};
    rows(subset, ARRAY_LEN(subset));
    g_page = PAGE_PLAYLIST;
    g_active_playlist = 1;
    for (int mode = SHUFFLE_OFF; mode <= SHUFFLE_SMART; ++mode) {
        reset_playback_queue(TRUE);
        g_shuffle_mode = (enum ShuffleMode)mode;
        fixture_playing(0);
        assert(append_playback_history(g_tracks[0].path));
        assert(enqueue_manual_track(g_tracks[9].path, TRUE));
        /* Start at history position zero, with no shuffle queue built yet. */
        size_t previous = previous_automatic_track();
        assert(previous > 0 && previous < ARRAY_LEN(subset));
        if (mode == SHUFFLE_OFF) assert(previous == 5); /* Wrap before row zero. */
        fixture_playing(previous);
        assert(record_playback_history(g_tracks[previous].path, TRUE));
        assert(g_playback_history_cursor == 0 && g_playback_history_count == 2);
        assert(track_index_for_path(g_playback_history[1]) == 0);
        assert(g_manual_queue_count == 1);
        assert(track_index_for_path(g_manual_queue[0]) == 9);

        /* A second backward step preserves both forward destinations and
           removes only the tail of an already-built shuffle queue. */
        size_t pending_count = g_playback_queue_count;
        size_t tail = pending_count
            ? track_index_for_path(g_playback_queue[pending_count - 1]) : 4;
        size_t head = pending_count
            ? track_index_for_path(g_playback_queue[g_playback_queue_position]) : 0;
        size_t older = previous_automatic_track();
        assert(older == tail && older != previous && older != 0);
        fixture_playing(older);
        assert(record_playback_history(g_tracks[older].path, TRUE));
        assert(g_playback_history_cursor == 0 && g_playback_history_count == 3);
        assert(track_index_for_path(g_playback_history[1]) == previous);
        assert(track_index_for_path(g_playback_history[2]) == 0);
        if (mode != SHUFFLE_OFF) {
            assert(g_playback_queue_count == pending_count - 1);
            assert(g_playback_queue_position == 0);
            assert(track_index_for_path(g_playback_queue[0]) == head);
        }
        /* Extending past the allocation boundary must retain the start and
           every forward entry; choosing a new song still branches normally. */
        for (int i = 0; i < 40; ++i)
            assert(record_playback_history(g_tracks[older].path, TRUE));
        assert(g_playback_history_count == 43 && g_playback_history_cursor == 0);
        assert(track_index_for_path(g_playback_history[42]) == 0);
        g_playback_history_cursor = 41;
        assert(append_playback_history(g_tracks[7].path));
        assert(g_playback_history_count == 43 && g_playback_history_cursor == 42);
        assert(track_index_for_path(g_playback_history[42]) == 7);
    }

    for (int mode = SHUFFLE_STANDARD; mode <= SHUFFLE_SMART; ++mode) {
        reset_playback_queue(TRUE);
        g_shuffle_mode = (enum ShuffleMode)mode;
        fixture_playing(0);
        assert(append_playback_history(g_tracks[0].path));
        assert(build_shuffle_queue());
        size_t tail = track_index_for_path(g_playback_queue[g_playback_queue_count - 1]);
        assert(set_playlist_path_blacklisted(&g_playlists[1], g_tracks[tail].path, TRUE));
        size_t excluded = track_index_for_path(g_playback_queue[g_playback_queue_count - 2]);
        remove_from_current_queue(g_tracks[excluded].path);
        size_t previous = previous_queued_track();
        assert(previous > 0 && previous < ARRAY_LEN(subset));
        assert(previous != tail && previous != excluded);
        assert(set_playlist_path_blacklisted(&g_playlists[1], g_tracks[tail].path, FALSE));

        reset_playback_queue(TRUE);
        size_t single[] = {0};
        rows(single, 1);
        fixture_playing(0);
        assert(append_playback_history(g_tracks[0].path));
        assert(previous_queued_track() == (size_t)-1);
        play_previous_track(); /* No eligible predecessor: no audio is opened. */
        assert(g_playback_history_count == 1 && g_playback_history_cursor == 0);
        rows(NULL, 0);
        assert(previous_queued_track() == (size_t)-1);
        rows(subset, ARRAY_LEN(subset));
    }
    reset_playback_queue(TRUE);
    g_is_playing = FALSE;
    g_playing_path[0] = L'\0';
    g_current_track_index = (size_t)-1;
    g_page = PAGE_LIBRARY;
    g_active_playlist = -1;
    puts("Passed: Previous before session history, repeated backward extension, stable shuffle order/forward history, sequential wrap, playlist scope/blacklist, Queue next isolation, capacity growth and empty/single-item queues.");
}

static void check_drag_rendering(void) {
    size_t indices[] = {0, 1, 2, 3, 4, 5};
    rows(indices, ARRAY_LEN(indices));
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bitmap = CreateBitmap(1300, 1300, 1, 32, NULL);
    HGDIOBJ old = SelectObject(dc, bitmap);
    COLORREF sentinel = RGB(237, 0, 219);
    HBRUSH brush = CreateSolidBrush(sentinel);
    RECT canvas = {0, 0, 1300, 1300};
    NMLVCUSTOMDRAW draw = {0};
    draw.nmcd.hdr.hwndFrom = g_list;
    draw.nmcd.dwDrawStage = CDDS_ITEMPREPAINT;
    draw.nmcd.hdc = dc;
    for (UINT dpi = 96; dpi <= 192; dpi += 24) {
        g_dpi = dpi;
        RECT bounds;
        assert(ListView_GetItemRect(g_list, 3, &bounds, LVIR_BOUNDS));
        g_list_dragging = TRUE;
        for (int downward = 0; downward < 2; ++downward) {
            FillRect(dc, &canvas, brush);
            g_list_drag_start = downward ? 2 : 5;
            g_list_drag_target = 3;
            draw.nmcd.dwItemSpec = 3;
            assert(list_custom_draw(&draw) == CDRF_SKIPDEFAULT);
            int edge = downward ? bounds.bottom - S(2) : bounds.top;
            assert(GetPixel(dc, 2, bounds.top - 1) == sentinel);
            assert(GetPixel(dc, 2, bounds.bottom) == sentinel);
            assert(GetPixel(dc, 2, edge) == C_ACCENT);
            g_list_drag_target = 4;
            list_custom_draw(&draw);
            assert(GetPixel(dc, 2, edge) == C_BG);
        }
    }
    g_dpi = 96;
    g_list_drag_start = g_list_drag_target = 3;
    ValidateRect(g_list, NULL);
    SendMessageW(g_list, WM_LBUTTONUP, 0, 0); /* No-op drops still erase the marker. */
    assert(!g_list_dragging && g_list_drag_target == -1);
    draw.nmcd.dwItemSpec = 3;
    list_custom_draw(&draw);
    RECT cleared;
    assert(ListView_GetItemRect(g_list, 3, &cleared, LVIR_BOUNDS));
    assert(GetPixel(dc, 2, cleared.top) == C_BG);
    g_list_dragging = TRUE;
    g_list_drag_start = 2; g_list_drag_target = 4;
    ValidateRect(g_list, NULL);
    SendMessageW(g_list, WM_KEYDOWN, VK_ESCAPE, 0);
    assert(!g_list_dragging && g_list_drag_target == -1);
    g_list_dragging = TRUE;
    g_list_drag_start = 2; g_list_drag_target = 4;
    ValidateRect(g_list, NULL);
    SendMessageW(g_list, WM_CAPTURECHANGED, 0, 0);
    assert(!g_list_dragging && g_list_drag_target == -1);
    SelectObject(dc, old);
    DeleteObject(brush);
    DeleteObject(bitmap);
    DeleteDC(dc);

    ListView_SetItemState(g_list, 2, LVIS_SELECTED, LVIS_SELECTED);
    ListView_SetItemState(g_list, 3, LVIS_SELECTED, LVIS_SELECTED);
    wchar_t *second = g_tracks[2].path, *third = g_tracks[3].path;
    reorder_media_rows(2, 5);
    assert(g_tracks[4].path == second && g_tracks[5].path == third);
    assert(ListView_GetSelectedCount(g_list) == 2);
    puts("Passed: drop-marker pixels at 100-200% DPI, old-target repaint, no-op drop/Escape/capture cleanup, multi-row reorder and selection.");
}

static void check_playlist_addition(void) {
    g_page = PAGE_LIBRARY;
    populate_list();
    ListView_SetItemState(g_list, -1, LVIS_SELECTED, LVIS_SELECTED);
    size_t count = 0;
    wchar_t **selected = capture_selected_media_paths(g_list, &count);
    assert(selected && count == g_track_count && count > 256);
    /* Simulate an older version's Liked entry whose heart was never set. */
    wchar_t *previous[] = {g_tracks[0].path};
    assert(write_playlist_file(&g_playlists[0], previous, 1));
    assert(set_track_starred(1, TRUE));
    g_active_playlist = 1;
    assert(write_playlist_file(&g_playlists[1], NULL, 0));
    assert(add_paths_to_playlist(0, selected, count) == count);
    assert(g_active_playlist == 1 && g_playlist_track_count == 0);
    for (size_t i = 0; i < g_track_count; ++i) {
        assert(g_tracks[i].liked);
        assert(find_media_flag(g_tracks[i].path)->liked);
    }
    assert(g_tracks[1].starred);
    load_media_flags();
    for (size_t i = 0; i < g_track_count; ++i)
        assert(find_media_flag(g_tracks[i].path)->liked);
    assert(add_paths_to_playlist(0, selected, count) == count); /* No duplicates. */
    assert(sync_liked_playlist());
    g_active_playlist = 0;
    load_active_playlist();
    assert(g_playlist_track_count == count);
    assert(set_track_liked(0, FALSE));
    wchar_t *custom[] = {g_tracks[0].path};
    assert(add_paths_to_playlist(1, custom, 1) == 1);
    assert(g_active_playlist == 0 && !g_tracks[0].liked);
    clear_path_array(&selected, &count);
    puts("Passed: 310-item selection snapshots, batched Liked addition, heart persistence, legacy Liked repair, duplicate prevention and custom-playlist isolation.");
}

int wmain(int argc, wchar_t **argv) {
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    assert(argc == 2);
    g_instance = GetModuleHandleW(NULL);
    g_dpi = 96;
    initialize_theme_palette();
    create_fonts();
    check_compact_windows(argv[1]);
    check_media_length(argv[1]);
    check_theme_media_type_badges(argv[1]);
    INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
    assert(InitCommonControlsEx(&controls));
    HWND parent = CreateWindowExW(0, L"STATIC", L"Charter hidden regression fixture",
        WS_POPUP, 0, 0, 1300, 1000, NULL, NULL, g_instance, NULL);
    assert(parent);
    g_list = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | LVS_REPORT,
        0, 0, 1000, 700, parent, (HMENU)(INT_PTR)ID_LIST, g_instance, NULL);
    assert(g_list);
    assert(SetWindowSubclass(g_list, list_subclass_proc, 1, 0));
    for (int column = 0; column < 4; ++column) {
        LVCOLUMNW item = {0};
        item.mask = LVCF_WIDTH;
        item.cx = column == 0 ? 104 : column == 1 ? 400 : 246;
        assert(ListView_InsertColumn(g_list, column, &item) >= 0);
    }
    g_track_images = ImageList_Create(88, 52, ILC_COLOR32, 1, 0);
    ListView_SetImageList(g_list, g_track_images, LVSIL_SMALL);
    g_play = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE,
        0, 710, 44, 44, parent, (HMENU)(INT_PTR)ID_PLAY, g_instance, NULL);
    assert(g_play);
    g_track_count = g_track_capacity = 310;
    g_tracks = calloc(g_track_count, sizeof(*g_tracks));
    assert(g_tracks);
    for (size_t i = 0; i < g_track_count; ++i) {
        wchar_t path[4096], title[64], artist[64];
        swprintf(path, ARRAY_LEN(path), L"%ls\\track-%zu.wav", argv[1], i);
        swprintf(title, ARRAY_LEN(title), L"Fixture %zu", i);
        swprintf(artist, ARRAY_LEN(artist), L"Creator %zu", i);
        g_tracks[i].path = dup_wstr(path);
        g_tracks[i].title = dup_wstr(title);
        g_tracks[i].artist = dup_wstr(artist);
        g_tracks[i].image_index = -1;
        HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        assert(file != INVALID_HANDLE_VALUE);
        CloseHandle(file);
    }
    swprintf(g_media_flags_path, ARRAY_LEN(g_media_flags_path), L"%ls\\flags.cfg", argv[1]);
    swprintf(g_library_order_path, ARRAY_LEN(g_library_order_path), L"%ls\\order.cfg", argv[1]);
    g_playlist_count = 2;
    for (int i = 0; i < 2; ++i) {
        swprintf(g_playlists[i].path, ARRAY_LEN(g_playlists[i].path), L"%ls\\playlist-%d.cmbpl", argv[1], i);
        wcscpy(g_playlists[i].name, i ? L"Custom fixture" : L"Liked");
    }
    g_playlists[0].is_builtin = TRUE;
    srand(12345);
    check_idle_start();
    check_previous_start();
    check_drag_rendering();
    check_playlist_addition();
    DestroyWindow(parent);
    return 0;
}
