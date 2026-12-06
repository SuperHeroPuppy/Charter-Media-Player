/* Real Win32 list controls and memory rendering, with no visible windows/audio. */
#define wWinMain charter_unused_app_entry
#include "../src/main.c"
#include <assert.h>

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
    check_drag_rendering();
    check_playlist_addition();
    DestroyWindow(parent);
    return 0;
}
