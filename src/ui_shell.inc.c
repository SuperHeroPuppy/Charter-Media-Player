/* Playlist dialog, main layout, painting, and window procedure. */

static void init_list_columns(void) {
    static const wchar_t *labels[] = { L"Icon", L"Name", L"Artist", L"Actions" };
    for (int i = 0; i < 4; ++i) {
        LVCOLUMNW col;
        ZeroMemory(&col, sizeof(col));
        col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM | LVCF_FMT;
        col.pszText = (wchar_t *)labels[i];
        col.cx = S(120);
        col.iSubItem = i;
        col.fmt = LVCFMT_LEFT;
        ListView_InsertColumn(g_list, i, &col);
    }
}

static void init_queue_columns(void) {
    static const wchar_t *labels[] = { L"Icon", L"Name", L"Artist" };
    for (int i = 0; i < 3; ++i) {
        LVCOLUMNW column = {0};
        column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM | LVCF_FMT;
        column.pszText = (wchar_t *)labels[i];
        column.cx = S(120);
        column.iSubItem = i;
        column.fmt = LVCFMT_LEFT;
        ListView_InsertColumn(g_queue_list, i, &column);
    }
}

static HWND make_button(HWND parent, int id, const wchar_t *label) {
    return CreateWindowExW(0, BUTTON_CLASS, label,
                           WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                           0, 0, S(100), S(36), parent,
                           (HMENU)(INT_PTR)id, g_instance, NULL);
}

typedef struct PlaylistDialogState {
    BOOL accepted;
    BOOL editing;
    wchar_t name[128];
    wchar_t icon_source[MAX_PATH * 4];
    HWND name_edit;
    HWND icon_label;
} PlaylistDialogState;

#define ID_PL_NAME_EDIT   6101
#define ID_PL_ICON_PICK   6102
#define ID_PL_OK          6103
#define ID_PL_CANCEL      6104

static BOOL choose_playlist_icon_file(HWND owner, wchar_t *out, size_t out_count) {
    if (!out || out_count == 0) return FALSE;
    out[0] = L'\0';
    IFileOpenDialog *dialog = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_IFileOpenDialog, (void **)&dialog);
    if (FAILED(hr) || !dialog) return FALSE;
    COMDLG_FILTERSPEC types[] = {
        { L"Images", L"*.png;*.jpg;*.jpeg;*.webp;*.bmp;*.gif;*.ico" },
        { L"All files", L"*.*" }
    };
    IFileOpenDialog_SetFileTypes(dialog, ARRAY_LEN(types), types);
    IFileOpenDialog_SetTitle(dialog, L"Choose playlist artwork");
    hr = IFileOpenDialog_Show(dialog, owner);
    if (SUCCEEDED(hr)) {
        IShellItem *item = NULL;
        if (SUCCEEDED(IFileOpenDialog_GetResult(dialog, &item)) && item) {
            PWSTR path = NULL;
            if (SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &path)) && path) {
                wcsncpy(out, path, out_count - 1);
                out[out_count - 1] = L'\0';
                CoTaskMemFree(path);
            }
            IShellItem_Release(item);
        }
    }
    IFileOpenDialog_Release(dialog);
    return out[0] != L'\0';
}

static LRESULT CALLBACK playlist_dialog_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    PlaylistDialogState *st = (PlaylistDialogState *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTW *cs = (CREATESTRUCTW *)lParam;
            st = (PlaylistDialogState *)cs->lpCreateParams;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)st);
            BOOL dark = !g_theme_is_light;
            DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));

            HWND label = CreateWindowExW(0, L"STATIC", L"Playlist name",
                WS_CHILD | WS_VISIBLE, S(24), S(22), S(330), S(24), hwnd, NULL, g_instance, NULL);
            SendMessageW(label, WM_SETFONT, (WPARAM)g_font_body_semibold, TRUE);

            st->name_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", st->name,
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                S(24), S(52), S(350), S(28), hwnd, (HMENU)(INT_PTR)ID_PL_NAME_EDIT, g_instance, NULL);
            SendMessageW(st->name_edit, WM_SETFONT, (WPARAM)g_font_body, TRUE);
            SetWindowTheme(st->name_edit, L"", L"");

            HWND artwork = CreateWindowExW(0, L"STATIC", L"Playlist artwork",
                WS_CHILD | WS_VISIBLE, S(24), S(102), S(330), S(24), hwnd, NULL, g_instance, NULL);
            SendMessageW(artwork, WM_SETFONT, (WPARAM)g_font_body_semibold, TRUE);

            make_button(hwnd, ID_PL_ICON_PICK, L"Choose image");
            st->icon_label = CreateWindowExW(0, L"STATIC",
                st->editing ? L"Keep current artwork, or choose a replacement" : L"Optional. Charter icon is used by default.",
                WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP,
                S(24), S(166), S(350), S(24), hwnd, NULL, g_instance, NULL);
            SendMessageW(st->icon_label, WM_SETFONT, (WPARAM)g_font_small, TRUE);

            make_button(hwnd, ID_PL_OK, st->editing ? L"Save" : L"Create");
            make_button(hwnd, ID_PL_CANCEL, L"Cancel");

            HWND browse = GetDlgItem(hwnd, ID_PL_ICON_PICK);
            HWND ok = GetDlgItem(hwnd, ID_PL_OK);
            HWND cancel = GetDlgItem(hwnd, ID_PL_CANCEL);
            MoveWindow(browse, S(24), S(130), S(140), S(34), TRUE);
            MoveWindow(ok, S(194), S(208), S(84), S(36), TRUE);
            MoveWindow(cancel, S(290), S(208), S(84), S(36), TRUE);
            SetFocus(st->name_edit);
            SendMessageW(st->name_edit, EM_SETSEL, 0, -1);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (!st) return 0;
            if (id == ID_PL_ICON_PICK && HIWORD(wParam) == BN_CLICKED) {
                wchar_t path[MAX_PATH * 4];
                if (choose_playlist_icon_file(hwnd, path, ARRAY_LEN(path))) {
                    wcsncpy(st->icon_source, path, ARRAY_LEN(st->icon_source) - 1);
                    st->icon_source[ARRAY_LEN(st->icon_source) - 1] = L'\0';
                    SetWindowTextW(st->icon_label, base_name(path));
                }
                return 0;
            }
            if (id == ID_PL_OK && HIWORD(wParam) == BN_CLICKED) {
                GetWindowTextW(st->name_edit, st->name, ARRAY_LEN(st->name));
                while (st->name[0] && iswspace(st->name[wcslen(st->name) - 1]))
                    st->name[wcslen(st->name) - 1] = L'\0';
                wchar_t *first = st->name;
                while (*first && iswspace(*first)) ++first;
                if (first != st->name) memmove(st->name, first, (wcslen(first) + 1) * sizeof(wchar_t));
                if (!st->name[0]) {
                    MessageBoxW(hwnd, L"Enter a name for the playlist.", APP_TITLE, MB_OK | MB_ICONINFORMATION);
                    return 0;
                }
                st->accepted = TRUE;
                DestroyWindow(hwnd);
                return 0;
            }
            if (id == ID_PL_CANCEL && HIWORD(wParam) == BN_CLICKED) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_CTLCOLORSTATIC: {
            HDC dc = (HDC)wParam;
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, C_TEXT);
            return (LRESULT)GetStockObject(NULL_BRUSH);
        }
        case WM_CTLCOLOREDIT: {
            HDC dc = (HDC)wParam;
            SetBkMode(dc, OPAQUE);
            SetBkColor(dc, C_SURFACE);
            SetTextColor(dc, C_TEXT);
            return (LRESULT)g_search_brush;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            HBRUSH b = CreateSolidBrush(C_BG);
            FillRect(dc, &rc, b);
            DeleteObject(b);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static BOOL show_playlist_editor(int playlist_index) {
    PlaylistDialogState st;
    ZeroMemory(&st, sizeof(st));
    st.editing = playlist_index >= 0 && playlist_index < g_playlist_count;
    if (st.editing) {
        wcsncpy(st.name, g_playlists[playlist_index].name, ARRAY_LEN(st.name) - 1);
    } else {
        wcscpy(st.name, L"New playlist");
    }

    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, PLAYLIST_DIALOG_CLASS,
        st.editing ? L"Edit playlist" : L"New playlist",
        WS_CAPTION | WS_SYSMENU | WS_POPUP,
        CW_USEDEFAULT, CW_USEDEFAULT, S(420), S(300), g_main, NULL, g_instance, &st);
    if (!dlg) return FALSE;

    RECT dr, pr;
    GetWindowRect(dlg, &dr);
    GetWindowRect(g_main, &pr);
    SetWindowPos(dlg, HWND_TOP,
                 pr.left + ((pr.right - pr.left) - (dr.right - dr.left)) / 2,
                 pr.top + ((pr.bottom - pr.top) - (dr.bottom - dr.top)) / 2,
                 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
    EnableWindow(g_main, FALSE);

    MSG msg;
    while (IsWindow(dlg) && GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(g_main, TRUE);
    SetForegroundWindow(g_main);

    if (!st.accepted) return FALSE;
    if (st.editing) {
        if (!update_playlist_details(playlist_index, st.name, st.icon_source)) return FALSE;
        g_active_playlist = min(playlist_index, g_playlist_count - 1);
        if (g_active_playlist >= 0) load_active_playlist();
    } else {
        int idx = create_new_playlist_named(st.name, st.icon_source);
        if (idx < 0) return FALSE;
        g_active_playlist = idx;
    }
    return TRUE;
}

static void update_page_visibility(void) {
    BOOL library_page = g_page == PAGE_LIBRARY;
    BOOL playlist_page = g_page == PAGE_PLAYLIST;
    BOOL downloads_page = g_page == PAGE_DOWNLOADS;
    BOOL settings_page = g_page == PAGE_SETTINGS;
    BOOL builtin_playlist = playlist_page && g_active_playlist >= 0 &&
                            g_active_playlist < g_playlist_count &&
                            g_playlists[g_active_playlist].is_builtin;

    cgapi_set_visible(g_search_box, ((library_page && !g_queue_view) || playlist_page)
                             ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_list, ((library_page && !g_queue_view) || playlist_page)
                       ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_queue_list, (library_page && g_queue_view) ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_open_library, library_page ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_refresh, library_page ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_import_media, library_page ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_queue_toggle, library_page ? SW_SHOW : SW_HIDE);
    if (g_queue_toggle)
        cgapi_set_text(g_queue_toggle, g_queue_view ? L"Back to library" : L"View queue");
    cgapi_set_visible(g_add_playlist, SW_HIDE);
    cgapi_set_visible(g_remove_playlist, (playlist_page && !builtin_playlist) ? SW_SHOW : SW_HIDE);
    if (g_remove_playlist) cgapi_set_text(g_remove_playlist, L"Delete playlist");
    cgapi_set_visible(g_edit_playlist, (playlist_page && !builtin_playlist) ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_open_folder, SW_HIDE);
    cgapi_set_visible(g_delete_media, SW_HIDE);
    cgapi_set_visible(g_star_media, SW_HIDE);
    cgapi_set_visible(g_heart_media, SW_HIDE);

    cgapi_set_visible(g_url_box, downloads_page ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_source, downloads_page ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_format, downloads_page ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_download, downloads_page ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_clear_matches, downloads_page ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_resolution, (downloads_page && _wcsicmp(g_download_format, L"MP4") == 0) ? SW_SHOW : SW_HIDE);

    BOOL settings_overview = settings_page && !g_theme_builder_open;
    cgapi_set_visible(g_output, settings_overview ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_refresh_outputs, settings_overview ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_discord_app_id_edit,
               (settings_overview && !g_discord_use_provided) ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_discord_mode, settings_overview ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_discord_toggle, settings_overview ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_discord_save, settings_overview ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_discord_privacy, settings_overview ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_migrate_storage, settings_overview ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_library_sync_button, settings_overview ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_streamer_source_button, settings_overview ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_default_apps, settings_overview ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_background_listening, settings_overview ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_compact_minimize, settings_overview ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_pinned_background, settings_overview ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_priority_media_keys, settings_overview ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_theme_select, settings_overview ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_theme_new, settings_overview ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_theme_edit, (settings_overview && g_active_theme_index > 0) ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_theme_delete, (settings_overview && g_active_theme_index > 0) ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_theme_import, settings_overview ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_theme_export, settings_overview ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_theme_refresh, settings_overview ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_theme_back, (settings_page && g_theme_builder_open) ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_theme_save, (settings_page && g_theme_builder_open) ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_theme_name_edit, (settings_page && g_theme_builder_open) ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_theme_body_font_button, (settings_page && g_theme_builder_open) ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_theme_display_font_button, (settings_page && g_theme_builder_open) ? SW_SHOW : SW_HIDE);
    cgapi_set_visible(g_theme_media_type_badges_button, (settings_page && g_theme_builder_open) ? SW_SHOW : SW_HIDE);

    InvalidateRect(g_nav_library, NULL, FALSE);
    InvalidateRect(g_nav_downloads, NULL, FALSE);
    InvalidateRect(g_nav_settings, NULL, FALSE);
    InvalidateRect(g_main, NULL, FALSE);
}

static void set_page(enum AppPage page) {
    if (g_page == page && page != PAGE_PLAYLIST) {
        if (page != PAGE_LIBRARY || !g_queue_view) return;
        g_queue_view = FALSE;
        update_page_visibility();
        layout_ui(g_main);
        return;
    }
    KillTimer(g_main, 3);
    if (page != PAGE_LIBRARY) g_queue_view = FALSE;
    g_page = page;
    if (page != PAGE_PLAYLIST && g_playlist_list) {
        SendMessageW(g_playlist_list, LB_SETCURSEL, (WPARAM)-1, 0);
    }
    if (page == PAGE_LIBRARY || page == PAGE_PLAYLIST) {
        populate_list();
        reset_playback_queue(FALSE);
    }
    update_page_visibility();
    layout_ui(g_main);
}

static void create_ui(HWND hwnd) {
    create_fonts();

    g_nav_library = make_button(hwnd, ID_NAV_LIBRARY, L"Library");
    g_nav_downloads = make_button(hwnd, ID_NAV_DOWNLOADS, L"Downloads");
    g_nav_settings = make_button(hwnd, ID_NAV_SETTINGS, L"Settings");

    g_playlist_list = CreateWindowExW(0, L"LISTBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT,
        0, 0, S(190), S(200), hwnd, (HMENU)(INT_PTR)ID_PLAYLIST_LIST, g_instance, NULL);
    SendMessageW(g_playlist_list, WM_SETFONT, (WPARAM)g_font_body, TRUE);
    SetWindowTheme(g_playlist_list, L"DarkMode_Explorer", NULL);
    g_new_playlist = make_button(hwnd, ID_NEW_PLAYLIST, L"New playlist");

    g_open_library = make_button(hwnd, ID_OPEN_LIBRARY, L"Open folder");
    g_refresh = make_button(hwnd, ID_REFRESH, L"Refresh");
    g_import_media = make_button(hwnd, ID_IMPORT_MEDIA, L"Import media");
    g_queue_toggle = make_button(hwnd, ID_QUEUE_TOGGLE, L"View queue");
    g_add_playlist = make_button(hwnd, ID_ADD_PLAYLIST, L"Add to playlist");
    g_remove_playlist = make_button(hwnd, ID_REMOVE_PLAYLIST, L"Delete playlist");
    g_edit_playlist = make_button(hwnd, ID_EDIT_PLAYLIST, L"Edit playlist");
    g_open_folder = make_button(hwnd, ID_OPEN_FOLDER, L"Show in folder");
    g_delete_media = make_button(hwnd, ID_DELETE_MEDIA, L"Delete");
    g_star_media = make_button(hwnd, ID_STAR_MEDIA, L"Star");
    g_heart_media = make_button(hwnd, ID_HEART_MEDIA, L"Like");

    g_url_box = CreateWindowExW(0, INPUT_CLASS, L"",
                                WS_CHILD | WS_VISIBLE,
                                0, 0, S(600), S(44), hwnd, NULL, g_instance, NULL);
    g_url_edit = CreateWindowExW(0, L"EDIT", L"",
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                 S(42), S(7), S(536), S(30), g_url_box,
                                 (HMENU)(INT_PTR)ID_URL, g_instance, NULL);
    SendMessageW(g_url_edit, WM_SETFONT, (WPARAM)g_font_body, TRUE);
    SendMessageW(g_url_edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(0, S(2)));
    SendMessageW(g_url_edit, EM_SETCUEBANNER, TRUE,
                 (LPARAM)L"Paste a YouTube video or playlist URL");
    g_old_url_edit_proc = (WNDPROC)SetWindowLongPtrW(g_url_edit, GWLP_WNDPROC, (LONG_PTR)url_edit_proc);
    SetWindowTheme(g_url_edit, L"", L"");
    layout_centered_edit(g_url_box, g_url_edit, 42, 54);

    g_source = make_button(hwnd, ID_SOURCE, L"YouTube");
    g_format = make_button(hwnd, ID_FORMAT, L"MP3");
    g_resolution = make_button(hwnd, ID_RESOLUTION, L"Best quality");
    g_download = make_button(hwnd, ID_DOWNLOAD, L"Download");
    g_clear_matches = make_button(hwnd, ID_CLEAR_MATCHES, L"Clear search");
    g_install_tools = make_button(hwnd, ID_INSTALL_TOOLS, L"Repair downloader");
    ShowWindow(g_install_tools, SW_HIDE);

    g_search_box = CreateWindowExW(0, SEARCH_CLASS, L"",
                                   WS_CHILD | WS_VISIBLE,
                                   0, 0, S(440), S(40), hwnd, NULL, g_instance, NULL);
    g_search = CreateWindowExW(0, L"EDIT", L"",
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                               S(38), S(6), S(388), S(28), g_search_box,
                               (HMENU)(INT_PTR)ID_SEARCH, g_instance, NULL);
    SendMessageW(g_search, WM_SETFONT, (WPARAM)g_font_body, TRUE);
    SendMessageW(g_search, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(0, S(2)));
    SendMessageW(g_search, EM_SETCUEBANNER, TRUE, (LPARAM)L"Search audio and video");
    g_old_search_edit_proc = (WNDPROC)SetWindowLongPtrW(g_search, GWLP_WNDPROC, (LONG_PTR)search_edit_proc);
    SetWindowTheme(g_search, L"", L"");
    layout_centered_edit(g_search_box, g_search, 38, 50);

    g_list = CreateWindowExW(0, WC_LISTVIEWW, L"",
                             WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                             LVS_REPORT | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
                             0, 0, S(800), S(400), hwnd,
                             (HMENU)(INT_PTR)ID_LIST, g_instance, NULL);
    ListView_SetExtendedListViewStyle(g_list,
        LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    ListView_SetBkColor(g_list, C_BG);
    ListView_SetTextBkColor(g_list, C_BG);
    ListView_SetTextColor(g_list, C_TEXT);
    SetWindowTheme(g_list, L"DarkMode_Explorer", NULL);
    SendMessageW(g_list, WM_SETFONT, (WPARAM)g_font_body, TRUE);
    init_list_columns();

    g_list_header = ListView_GetHeader(g_list);
    SetWindowTheme(g_list_header, L"DarkMode_Explorer", NULL);
    SetWindowSubclass(g_list, list_subclass_proc, 1, 0);

    g_queue_list = CreateWindowExW(0, WC_LISTVIEWW, L"",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                                  LVS_REPORT | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
                                  0, 0, S(800), S(400), hwnd,
                                  (HMENU)(INT_PTR)ID_QUEUE_LIST, g_instance, NULL);
    ListView_SetExtendedListViewStyle(g_queue_list,
        LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    ListView_SetBkColor(g_queue_list, C_BG);
    ListView_SetTextBkColor(g_queue_list, C_BG);
    ListView_SetTextColor(g_queue_list, C_TEXT);
    SetWindowTheme(g_queue_list, L"DarkMode_Explorer", NULL);
    SendMessageW(g_queue_list, WM_SETFONT, (WPARAM)g_font_body, TRUE);
    init_queue_columns();
    SetWindowTheme(ListView_GetHeader(g_queue_list), L"DarkMode_Explorer", NULL);
    SetWindowSubclass(g_queue_list, queue_list_subclass_proc, 1, 0);

    g_previous = make_button(hwnd, ID_PREVIOUS, L"");
    g_play = make_button(hwnd, ID_PLAY, L"");
    g_next = make_button(hwnd, ID_NEXT, L"");
    g_loop = make_button(hwnd, ID_LOOP, L"");
    g_shuffle = make_button(hwnd, ID_SHUFFLE, L"");

    g_seek = CreateWindowExW(0, SLIDER_CLASS, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                             0, 0, S(420), S(24), hwnd,
                             (HMENU)(INT_PTR)ID_SEEK, g_instance, NULL);
    g_volume = CreateWindowExW(0, SLIDER_CLASS, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                               0, 0, S(100), S(24), hwnd,
                               (HMENU)(INT_PTR)ID_VOLUME, g_instance, NULL);
    slider_set_value(g_seek, 0);
    slider_set_value(g_volume, g_volume_percent);

    g_output = CreateWindowExW(0, L"COMBOBOX", L"",
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL,
                               0, 0, S(210), S(220), hwnd,
                               (HMENU)(INT_PTR)ID_OUTPUT, g_instance, NULL);
    SendMessageW(g_output, WM_SETFONT, (WPARAM)g_font_small, TRUE);
    SetWindowTheme(g_output, L"DarkMode_CFD", NULL);
    g_refresh_outputs = make_button(hwnd, ID_REFRESH_OUTPUTS, L"Refresh devices");
    enumerate_audio_outputs();

    g_discord_app_id_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_NUMBER,
        0, 0, S(320), S(38), hwnd, (HMENU)(INT_PTR)ID_DISCORD_APP_ID, g_instance, NULL);
    SendMessageW(g_discord_app_id_edit, WM_SETFONT, (WPARAM)g_font_body, TRUE);
    SendMessageW(g_discord_app_id_edit, EM_SETLIMITTEXT, 24, 0);
    SendMessageW(g_discord_app_id_edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                 MAKELPARAM(S(10), S(10)));
    SendMessageW(g_discord_app_id_edit, EM_SETCUEBANNER, TRUE,
                 (LPARAM)L"Discord Application ID");
    SetWindowTheme(g_discord_app_id_edit, L"", L"");
    g_discord_toggle = make_button(hwnd, ID_DISCORD_TOGGLE, L"Discord presence: Off");
    g_discord_mode = make_button(hwnd, ID_DISCORD_MODE, L"Provided ID");
    g_discord_save = make_button(hwnd, ID_DISCORD_SAVE, L"Save & connect");
    g_discord_privacy = make_button(hwnd, ID_DISCORD_HIDE_BLACKLIST,
        g_discord_hide_blacklisted ? L"Privacy: On" : L"Privacy: Off");
    g_migrate_storage = make_button(hwnd, ID_MIGRATE_STORAGE, L"Migrate & restart");
    g_library_sync_button = make_button(hwnd, ID_LIBRARY_SYNC, L"Library synchronize");
    g_streamer_source_button = make_button(hwnd, ID_STREAMER_SOURCE, L"Streamer Source");
    g_default_apps = make_button(hwnd, ID_DEFAULT_APPS, L"Choose defaults");
    g_background_listening = make_button(
        hwnd, ID_BACKGROUND_LISTENING, L"Background: Off");
    g_compact_minimize = make_button(
        hwnd, ID_COMPACT_MINIMIZE, L"Shrink: Off");
    g_pinned_background = make_button(
        hwnd, ID_PINNED_BACKGROUND, L"Pinned: Off");
    g_priority_media_keys = make_button(
        hwnd, ID_PRIORITY_MEDIA_KEYS, L"Priority: Off");

    g_theme_select = CreateWindowExW(0, L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST |
        CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL,
        0, 0, S(300), S(220), hwnd, (HMENU)(INT_PTR)ID_THEME_SELECT,
        g_instance, NULL);
    SendMessageW(g_theme_select, WM_SETFONT, (WPARAM)g_font_body, TRUE);
    SetWindowTheme(g_theme_select, L"DarkMode_CFD", NULL);
    g_theme_new = make_button(hwnd, ID_THEME_NEW, L"Create theme");
    g_theme_edit = make_button(hwnd, ID_THEME_EDIT, L"Edit theme");
    g_theme_delete = make_button(hwnd, ID_THEME_DELETE, L"Delete");
    g_theme_import = make_button(hwnd, ID_THEME_IMPORT, L"Import");
    g_theme_export = make_button(hwnd, ID_THEME_EXPORT, L"Export");
    g_theme_refresh = make_button(hwnd, ID_THEME_REFRESH, L"Refresh");
    g_theme_back = make_button(hwnd, ID_THEME_BACK, L"Back");
    g_theme_save = make_button(hwnd, ID_THEME_SAVE, L"Save theme");
    g_theme_body_font_button = make_button(hwnd, ID_THEME_BODY_FONT, L"Body font");
    g_theme_display_font_button = make_button(hwnd, ID_THEME_DISPLAY_FONT, L"Display font");
    g_theme_media_type_badges_button = make_button(hwnd, ID_THEME_MEDIA_TYPE_BADGES,
                                                  L"Media type badges: On");
    g_theme_name_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, S(220), S(32), hwnd, (HMENU)(INT_PTR)ID_THEME_NAME,
        g_instance, NULL);
    SendMessageW(g_theme_name_edit, WM_SETFONT, (WPARAM)g_font_body, TRUE);
    SendMessageW(g_theme_name_edit, EM_SETLIMITTEXT, 63, 0);
    SendMessageW(g_theme_name_edit, EM_SETMARGINS,
                 EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(8), S(8)));
    SetWindowTheme(g_theme_name_edit, L"", L"");

    g_video_window = CreateWindowExW(0, VIDEO_CLASS, L"Charter Media Player - Video",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, S(960), S(600), hwnd, NULL, g_instance, NULL);

    update_page_visibility();
}

static void set_rounded_region(HWND hwnd, int width, int height, int radius) {
    if (!hwnd || width <= 0 || height <= 0) return;
    HRGN region = CreateRoundRectRgn(0, 0, width + 1, height + 1, radius, radius);
    if (region) SetWindowRgn(hwnd, region, TRUE);
}

static void layout_micro_player(HWND hwnd) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    int width = rc.right - rc.left;
    int controls_y = max(S(66), rc.bottom - S(50));
    int play_x = S(112);
    int play_size = S(38);
    int seek_x = play_x + play_size + S(12);
    int volume_w = S(104);
    int volume_x = max(seek_x + S(132), width - S(16) - volume_w);
    int seek_w = max(S(120), volume_x - seek_x - S(12));

    CGapiLayout layout;
    cgapi_layout_begin(&layout, hwnd, 3);
    cgapi_layout_move(&layout, g_play, play_x, controls_y, play_size, play_size);
    cgapi_layout_move(&layout, g_seek, seek_x, controls_y + S(7), seek_w, S(24));
    cgapi_layout_move(&layout, g_volume, volume_x, controls_y + S(7), volume_w, S(24));
    cgapi_layout_end(&layout);
}

static void layout_ui(HWND hwnd) {
    if (g_micro_mode) {
        layout_micro_player(hwnd);
        return;
    }
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    int sidebar = S(220);
    int player_h = S(104);
    int player_top = h - player_h;
    int content_left = sidebar + S(28);
    int content_right = w - S(28);
    int content_w = max(S(420), content_right - content_left);
    CGapiLayout layout;
    cgapi_layout_begin(&layout, hwnd, 48);

    cgapi_layout_move(&layout, g_nav_library, S(14), S(82), sidebar - S(28), S(42));
    cgapi_layout_move(&layout, g_nav_downloads, S(14), S(130), sidebar - S(28), S(42));
    cgapi_layout_move(&layout, g_nav_settings, S(14), S(178), sidebar - S(28), S(42));

    int playlist_top = S(276);
    int playlist_h = max(S(100), player_top - playlist_top - S(58));
    cgapi_layout_move(&layout, g_playlist_list, S(14), playlist_top, sidebar - S(28), playlist_h);
    cgapi_layout_move(&layout, g_new_playlist, S(14), player_top - S(48), sidebar - S(28), S(36));

    int header_y = S(92);
    int action_h = S(38);
    int gap = S(8);

    BOOL editable_playlist = g_page == PAGE_PLAYLIST && g_active_playlist >= 0 &&
                             g_active_playlist < g_playlist_count &&
                             !g_playlists[g_active_playlist].is_builtin;
    int top_actions_w = g_page == PAGE_LIBRARY
        ? S(132 + 100 + 142 + 118) + gap * 4
        : (editable_playlist ? S(136 + 132) + gap * 2 : 0);
    int search_w = max(S(200), min(S(460), content_w - top_actions_w));
    cgapi_layout_move(&layout, g_search_box, content_left, header_y, search_w, S(40));

    int x = content_right;
    cgapi_layout_move(&layout, g_open_library, x - S(132), header_y + S(1), S(132), action_h);
    x -= S(132) + gap;
    cgapi_layout_move(&layout, g_refresh, x - S(100), header_y + S(1), S(100), action_h);
    x -= S(100) + gap;
    cgapi_layout_move(&layout, g_import_media, x - S(142), header_y + S(1), S(142), action_h);
    x -= S(142) + gap;
    cgapi_layout_move(&layout, g_queue_toggle, x - S(118), header_y + S(1), S(118), action_h);

    if (editable_playlist) {
        int playlist_x = content_right;
        cgapi_layout_move(&layout, g_remove_playlist, playlist_x - S(136), header_y + S(1),
                   S(136), action_h);
        playlist_x -= S(136) + gap;
        cgapi_layout_move(&layout, g_edit_playlist, playlist_x - S(132), header_y + S(1),
                   S(132), action_h);
    }

    int list_top = S(168);
    int list_h = max(S(220), player_top - list_top - S(16));
    cgapi_layout_move(&layout, g_list, content_left, list_top, content_w, list_h);
    cgapi_layout_move(&layout, g_queue_list, content_left, list_top, content_w, list_h);
    int queue_icon_w = S(104), queue_artist_w = max(S(140), content_w * 24 / 100);
    ListView_SetColumnWidth(g_queue_list, 0, queue_icon_w);
    ListView_SetColumnWidth(g_queue_list, 1,
                            max(S(140), content_w - queue_icon_w - queue_artist_w));
    ListView_SetColumnWidth(g_queue_list, 2, queue_artist_w);

    int dl_card_left = content_left;
    int dl_card_right = content_right;
    int dl_input_y = S(190);
    int dl_gap = S(10);
    int source_w = S(132);
    int format_w = S(110);
    BOOL video_mode = _wcsicmp(g_download_format, L"MP4") == 0;
    int resolution_w = video_mode ? S(124) : 0;
    int download_w = S(128);
    int url_w = max(S(160), dl_card_right - dl_card_left - source_w - format_w -
                    resolution_w - download_w - dl_gap * (video_mode ? 4 : 3) - S(32));
    cgapi_layout_move(&layout, g_source, dl_card_left + S(16), dl_input_y, source_w, S(44));
    cgapi_layout_move(&layout, g_url_box, dl_card_left + S(16) + source_w + dl_gap, dl_input_y, url_w, S(44));
    cgapi_layout_move(&layout, g_format, dl_card_left + S(16) + source_w + dl_gap + url_w + dl_gap,
               dl_input_y, format_w, S(44));
    int dl_x = dl_card_left + S(16) + source_w + dl_gap + url_w + dl_gap + format_w + dl_gap;
    cgapi_layout_move(&layout, g_resolution, dl_x, dl_input_y, S(124), S(44));
    if (video_mode) dl_x += S(124) + dl_gap;
    cgapi_layout_move(&layout, g_download, dl_x,
               dl_input_y, download_w, S(44));
    cgapi_layout_move(&layout, g_clear_matches, content_right - S(16 + 12 + 106), S(307),
               S(106), S(28));

    PlayerControlsLayout transport = player_controls_layout(w, player_top, sidebar);
    move_player_control(&layout, g_loop, transport.loop);
    move_player_control(&layout, g_previous, transport.previous);
    move_player_control(&layout, g_play, transport.play);
    move_player_control(&layout, g_next, transport.next);
    move_player_control(&layout, g_shuffle, transport.shuffle);
    move_player_control(&layout, g_seek, transport.seek);
    cgapi_set_visible(g_volume, transport.compact ? FALSE : TRUE);
    if (!transport.compact) move_player_control(&layout, g_volume, transport.volume);

    int settings_gap = S(12);
    int settings_col_w = (content_w - settings_gap) / 2;
    int left_card = content_left;
    int right_card = content_left + settings_col_w + settings_gap;
    int inner = S(16);
    cgapi_layout_move(&layout, g_discord_privacy, left_card + settings_col_w - S(140), S(327), S(124), S(30));
    cgapi_layout_move(&layout, g_streamer_source_button, content_right - S(156),
                      S(31), S(156), S(36));
    cgapi_layout_move(&layout, g_theme_select, left_card + inner, S(170),
               settings_col_w - inner * 2, S(220));
    cgapi_layout_move(&layout, g_theme_import, left_card + inner, S(216), S(100), S(34));
    cgapi_layout_move(&layout, g_theme_export, left_card + inner + S(108), S(216), S(100), S(34));
    cgapi_layout_move(&layout, g_theme_refresh, left_card + inner + S(216), S(216), S(118), S(34));
    cgapi_layout_move(&layout, g_theme_new, left_card + inner, S(258), S(112), S(34));
    cgapi_layout_move(&layout, g_theme_edit, left_card + inner + S(120), S(258),
               S(104), S(34));
    cgapi_layout_move(&layout, g_theme_delete, left_card + inner + S(232), S(258),
               S(96), S(34));
    int output_w = max(S(120), settings_col_w - inner * 2 - S(140));
    cgapi_layout_move(&layout, g_output, right_card + inner, S(182), output_w, S(220));
    cgapi_layout_move(&layout, g_refresh_outputs, right_card + inner + output_w + S(8),
               S(182), S(132), S(34));

    cgapi_layout_move(&layout, g_discord_mode, left_card + inner, S(376), S(112), S(32));
    cgapi_layout_move(&layout, g_discord_toggle, left_card + inner + S(120), S(376),
               settings_col_w - inner * 2 - S(120), S(32));
    cgapi_layout_move(&layout, g_discord_save, left_card + inner, S(415), S(130), S(32));
    cgapi_layout_move(&layout, g_discord_app_id_edit, left_card + inner + S(138), S(416),
               settings_col_w - inner * 2 - S(138), S(30));
    int experiment_button_w = (settings_col_w - inner * 2 - S(8)) / 2;
    cgapi_layout_move(&layout, g_background_listening, right_card + inner, S(390),
               experiment_button_w, S(34));
    cgapi_layout_move(&layout, g_compact_minimize,
               right_card + inner + experiment_button_w + S(8), S(390),
               experiment_button_w, S(34));
    cgapi_layout_move(&layout, g_pinned_background, right_card + inner, S(428),
               experiment_button_w, S(30));
    cgapi_layout_move(&layout, g_priority_media_keys,
               right_card + inner + experiment_button_w + S(8), S(428),
               experiment_button_w, S(30));

    cgapi_layout_move(&layout, g_migrate_storage, left_card + settings_col_w - S(180),
               S(487), S(164), S(32));
    cgapi_layout_move(&layout, g_default_apps, right_card + settings_col_w - S(158),
               S(487), S(142), S(32));
    cgapi_layout_move(&layout, g_library_sync_button, right_card + inner,
               S(531), S(164), S(32));

    cgapi_layout_move(&layout, g_theme_back, content_left + inner, S(126), S(82), S(34));
    cgapi_layout_move(&layout, g_theme_save, content_right - inner - S(130), S(126),
               S(130), S(34));
    cgapi_layout_move(&layout, g_theme_name_edit, content_left + inner, S(174), S(260), S(32));
    cgapi_layout_move(&layout, g_theme_body_font_button, content_left + inner + S(270),
               S(174), S(156), S(32));
    cgapi_layout_move(&layout, g_theme_display_font_button, content_left + inner + S(434),
               S(174), S(156), S(32));
    cgapi_layout_move(&layout, g_theme_media_type_badges_button, content_left + inner,
                      S(214), S(210), S(32));

    cgapi_layout_end(&layout);
    static int rounded_width, rounded_height, rounded_radius;
    int radius = S(8);
    if (content_w != rounded_width || list_h != rounded_height ||
        radius != rounded_radius) {
        set_rounded_region(g_list, content_w, list_h, radius);
        set_rounded_region(g_queue_list, content_w, list_h, radius);
        rounded_width = content_w;
        rounded_height = list_h;
        rounded_radius = radius;
    }
    update_list_columns();
    update_page_visibility();
    cgapi_redraw(hwnd, TRUE, FALSE);
}

static void draw_text_line(HDC dc, const wchar_t *text, RECT rc, HFONT font,
                           COLORREF color, UINT format) {
    cgapi_draw_text(dc, text, rc, font, color, format);
}

static void format_time_100ns(LONGLONG value, wchar_t *out, size_t count) {
    if (value < 0) value = 0;
    long long seconds = value / 10000000LL;
    long long minutes = seconds / 60;
    seconds %= 60;
    swprintf(out, count, L"%lld:%02lld", minutes, seconds);
}

static void format_media_size_and_length(const Track *track, wchar_t *out, size_t count) {
    wchar_t size[64], length[32];
    human_size(track->size_bytes, size, ARRAY_LEN(size));
    if (track->duration_100ns > 0) {
        format_time_100ns(track->duration_100ns, length, ARRAY_LEN(length));
        swprintf(out, count, L"%ls  \x00b7  %ls", size, length);
    } else {
        swprintf(out, count, L"%ls", size);
    }
}

typedef struct DownloadPanels {
    RECT queue;
    RECT search;
    int rows_top;
} DownloadPanels;

static DownloadPanels download_panels_for_card(RECT card) {
    DownloadPanels panels;
    int gap = S(14);
    int left = card.left + S(16);
    int right = card.right - S(16);
    int middle = left + (right - left - gap) / 2;
    int top = S(302);
    int bottom = card.bottom - S(16);
    panels.queue = (RECT){ left, top, middle, bottom };
    panels.search = (RECT){ middle + gap, top, right, bottom };
    panels.rows_top = top + S(42);
    return panels;
}

static int download_panel_visible_rows(RECT panel, int rows_top, int row_height) {
    return max(0, (panel.bottom - S(10) - rows_top + S(7)) /
                  max(1, row_height + S(7)));
}

static void draw_match_thumbnail(HDC dc, HBITMAP bitmap, RECT target) {
    if (!bitmap) {
        if (g_icon_musical)
            draw_themed_ui_icon(dc, g_icon_musical,
                                target.left + S(16), target.top + S(5),
                                S(42), S(42), C_TEXT_DIM);
        return;
    }
    BITMAP bm;
    if (!GetObjectW(bitmap, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight == 0)
        return;
    int source_w = bm.bmWidth, source_h = abs(bm.bmHeight);
    int box_w = target.right - target.left, box_h = target.bottom - target.top;
    int draw_w = box_w, draw_h = max(1, MulDiv(box_w, source_h, source_w));
    if (draw_h > box_h) {
        draw_h = box_h;
        draw_w = max(1, MulDiv(box_h, source_w, source_h));
    }
    int x = target.left + (box_w - draw_w) / 2;
    int y = target.top + (box_h - draw_h) / 2;
    HDC image_dc = CreateCompatibleDC(dc);
    if (!image_dc) return;
    HGDIOBJ old = SelectObject(image_dc, bitmap);
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    if (!AlphaBlend(dc, x, y, draw_w, draw_h, image_dc, 0, 0,
                    source_w, source_h, blend)) {
        SetStretchBltMode(dc, HALFTONE);
        StretchBlt(dc, x, y, draw_w, draw_h, image_dc, 0, 0,
                   source_w, source_h, SRCCOPY);
    }
    SelectObject(image_dc, old);
    DeleteDC(image_dc);
}

static void paint_settings_card(HDC dc, RECT card, const wchar_t *heading,
                                const wchar_t *description, int action_width) {
    fill_round_rect(dc, card, S(11), C_CARD);
    stroke_round_rect(dc, card, S(11), C_BORDER_SOFT);
    RECT title = { card.left + S(16), card.top + S(8),
                   card.right - S(16) - action_width, card.top + S(36) };
    RECT detail = { card.left + S(16), card.top + S(36),
                    card.right - S(16), card.top + S(59) };
    draw_text_line(dc, heading, title,
                   action_width ? g_font_body_semibold : g_font_section, C_TEXT,
                   DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    draw_text_line(dc, description, detail, g_font_small, C_TEXT_DIM,
                   DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

static void paint_settings_overview(HDC dc, int content_left, int content_right) {
    int gap = S(12);
    int col_w = (content_right - content_left - gap) / 2;
    int right = content_left + col_w + gap;
    RECT themes = { content_left, S(112), content_left + col_w, S(305) };
    RECT audio = { right, S(112), content_right, S(305) };
    RECT discord = { content_left, S(315), content_left + col_w, S(465) };
    RECT experimental = { right, S(315), content_right, S(465) };
    RECT storage = { content_left, S(475), content_left + col_w, S(577) };
    RECT windows = { right, S(475), content_right, S(577) };
    paint_settings_card(dc, themes, L"Themes",
                        g_active_theme_index == 0
                            ? L"Original palette is locked. Create or import a theme."
                            : L"Edit, import, export, or refresh your themes.",
                        0);
    paint_settings_card(dc, audio, L"Audio output",
                        L"Choose where Charter plays audio.", 0);
    paint_settings_card(dc, discord, L"Discord Rich Presence",
                        L"Privacy hides titles and artwork for blacklisted media.", S(132));
    paint_settings_card(dc, experimental, L"Additional settings",
                        L"Background playback, minimize behavior, and media keys.", 0);
    paint_settings_card(dc, storage, L"Storage migrator", L"", S(164));
    paint_settings_card(dc, windows, L"Windows integration", L"", S(142));

    RECT audio_note = { audio.left + S(16), S(231), audio.right - S(16), S(277) };
    draw_text_line(dc,
                   L"Changes apply to the current track. Your output choice is saved.",
                   audio_note, g_font_small, C_TEXT_DIM,
                   DT_LEFT | DT_TOP | DT_WORDBREAK);
    RECT discord_status = { discord.left + S(16), S(447),
                            discord.right - S(16), S(463) };
    draw_text_line(dc, g_discord_status, discord_status, g_font_small,
                   g_discord_enabled ? C_ACCENT : C_TEXT_DIM,
                   DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    RECT migration_info = { storage.left + S(16), S(526),
                            storage.right - S(16), S(570) };
    draw_text_line(dc, g_migration_status, migration_info, g_font_small, C_TEXT_DIM,
                   DT_LEFT | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS);
    RECT windows_info = { windows.left + S(190), S(528),
                          windows.right - S(16), S(566) };
    draw_text_line(dc, g_sync_status, windows_info, g_font_small, C_TEXT_DIM,
                   DT_LEFT | DT_VCENTER | DT_WORDBREAK | DT_END_ELLIPSIS);
    wchar_t version[128];
    swprintf(version, ARRAY_LEN(version), L"%ls  |  %ls  |  Build %ls",
             APP_RELEASE_VERSION, APP_RELEASE_NAME, APP_BUILD_NUMBER);
    RECT version_info = { windows.left + S(16), S(513),
                          windows.right - S(16), S(531) };
    draw_text_line(dc, version, version_info, g_font_small, C_ACCENT,
                   DT_LEFT | DT_VCENTER | DT_SINGLELINE);
}

#define THEME_COLOR_GRID_TOP 258

static int theme_builder_columns(int card_width) {
    return card_width >= S(720) ? 2 : 1;
}

static void paint_theme_builder(HDC dc, int content_left, int content_right,
                                int player_top) {
    RECT card = { content_left, S(112), content_right, player_top - S(16) };
    fill_round_rect(dc, card, S(11), C_CARD);
    stroke_round_rect(dc, card, S(11), C_BORDER_SOFT);
    RECT title = { card.left + S(112), S(124), card.right - S(160), S(156) };
    draw_text_line(dc, L"Theme Builder", title, g_font_section, C_TEXT,
                   DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    RECT hint = { card.left + S(236), S(214), card.right - S(16), S(246) };
    draw_text_line(dc,
                   L"Each color lists where it appears. Click to edit, scroll for more, then save.",
                   hint, g_font_small, C_TEXT_DIM,
                   DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    int grid_top = S(THEME_COLOR_GRID_TOP), grid_bottom = card.bottom - S(12);
    int row_h = S(70), gap = S(12);
    int columns = theme_builder_columns(card.right - card.left);
    int col_w = (card.right - card.left - S(32) - gap * (columns - 1)) / columns;
    int visible = max(0, (grid_bottom - grid_top) / row_h);
    int total_rows = (TC_COUNT + columns - 1) / columns;
    g_theme_builder_scroll = min(g_theme_builder_scroll,
                                 max(0, total_rows - visible));
    int saved = SaveDC(dc);
    IntersectClipRect(dc, card.left + S(10), grid_top,
                      card.right - S(10), grid_bottom);
    for (int row = 0; row < visible; ++row) {
        for (int column = 0; column < columns; ++column) {
            int color = (g_theme_builder_scroll + row) * columns + column;
            if (color >= TC_COUNT) continue;
            int x = card.left + S(16) + column * (col_w + gap);
            int y = grid_top + row * row_h;
            RECT tile = { x, y, x + col_w, y + S(64) };
            fill_round_rect(dc, tile, S(6), C_SURFACE);
            RECT patch = { x + S(7), y + S(8), x + S(35), y + S(36) };
            if (color == TC_ACCENT_TEXT ||
                (color >= TC_TEXT && color <= TC_TEXT_FAINT)) {
                fill_round_rect(dc, patch, S(4),
                                color == TC_ACCENT_TEXT ? C_ACCENT : C_CARD);
                draw_text_line(dc, L"Aa", patch, g_font_small,
                               g_theme_colors[color],
                               DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            } else if (color == TC_BORDER || color == TC_BORDER_SOFT) {
                fill_round_rect(dc, patch, S(4), C_CARD);
                stroke_round_rect(dc, patch, S(4), g_theme_colors[color]);
            } else if (color == TC_SLIDER_TRACK) {
                fill_round_rect(dc, patch, S(4), C_PLAYER);
                draw_line(dc, patch.left + S(4), patch.top + S(14),
                          patch.right - S(4), patch.top + S(14),
                          C_SLIDER_TRACK, max(2, S(3)));
            } else {
                fill_round_rect(dc, patch, S(4), g_theme_colors[color]);
            }
            RECT label = { x + S(44), y + S(5), x + col_w - S(82), y + S(27) };
            draw_text_line(dc, g_theme_color_labels[color], label, g_font_small,
                           C_TEXT, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            RECT description = { x + S(44), y + S(28), x + col_w - S(9), y + S(61) };
            draw_text_line(dc, g_theme_color_descriptions[color], description,
                           g_font_small, C_TEXT_DIM, DT_LEFT | DT_TOP | DT_WORDBREAK);
            COLORREF rgb = g_theme_colors[color];
            wchar_t hex[16];
            swprintf(hex, ARRAY_LEN(hex), L"#%02X%02X%02X",
                     GetRValue(rgb), GetGValue(rgb), GetBValue(rgb));
            RECT value = { x + col_w - S(80), y + S(5),
                           x + col_w - S(8), y + S(27) };
            draw_text_line(dc, hex, value, g_font_small, C_TEXT_DIM,
                           DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        }
    }
    RestoreDC(dc, saved);
}

static void paint_compact_track(HDC dc, RECT client, const wchar_t *idle_detail,
                                BOOL show_track) {
    BOOL active = show_track && g_playing_path[0] && (g_is_playing || g_is_paused);
    RECT cover = { S(14), S(14), S(86), min(client.bottom - S(14), S(86)) };
    fill_round_rect(dc, cover, S(9), C_SURFACE);
    RECT artwork = cover;
    InflateRect(&artwork, -S(6), -S(6));
    BOOL art_drawn = active && draw_cached_artwork_fit(dc, g_playing_path, artwork);
    if (!art_drawn && g_icon_musical)
        draw_themed_ui_icon(dc, g_icon_musical, cover.left + S(8), cover.top + S(8),
                            S(56), S(56), C_TEXT_DIM);
    if (active) draw_media_type_badge(dc, cover, g_playing_is_video);
    RECT title = { S(104), S(18), client.right - S(18), S(50) };
    RECT artist = { S(104), S(50), client.right - S(18), S(76) };
    UINT flags = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX;
    draw_text_line(dc, active ? g_playing_title : L"Nothing playing",
                   title, g_font_section, C_TEXT, flags);
    draw_text_line(dc, active ? g_playing_artist : idle_detail,
                   artist, g_font_body, C_TEXT_DIM, flags);
}

static void paint_main(HWND hwnd, HDC dc) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right;
    int h = rc.bottom;
    int sidebar = S(220);
    int player_h = S(104);
    int player_top = h - player_h;
    int content_left = sidebar + S(28);
    int content_right = w - S(28);

    HBRUSH bg = CreateSolidBrush(C_BG);
    FillRect(dc, &rc, bg);
    DeleteObject(bg);

    if (g_micro_mode) {
        RECT cover = { S(16), S(16), S(96), S(96) };
        fill_round_rect(dc, cover, S(10), C_SURFACE);
        if (g_icon_musical)
            draw_themed_ui_icon(dc, g_icon_musical,
                                cover.left + S(10), cover.top + S(10),
                                S(60), S(60), C_TEXT_DIM);

        wchar_t fallback_title[MAX_PATH * 2] = L"Ready to play";
        if (!g_playing_title[0] && g_micro_media_path[0])
            title_from_filename(base_name(g_micro_media_path), fallback_title,
                                ARRAY_LEN(fallback_title));
        RECT title = { S(112), S(10), w - S(16), S(40) };
        if (g_playing_path[0]) draw_media_type_badge(dc, cover, g_playing_is_video);
        draw_text_line(dc, g_playing_title[0] ? g_playing_title : fallback_title,
                       title, g_font_section, C_TEXT,
                       DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        RECT detail = { S(112), S(38), w - S(16), S(62) };
        draw_text_line(dc,
                       g_playing_path[0]
                           ? (g_is_paused ? L"Paused - external media" : L"Playing external media")
                           : L"Opened directly without adding it to your library",
                       detail, g_font_small, C_TEXT_DIM,
                       DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        return;
    }

    if (g_compact_mode) {
        paint_compact_track(dc, rc, L"Charter is in background mode", TRUE);
        return;
    }

    RECT side = { 0, 0, sidebar, player_top };
    HBRUSH sb = CreateSolidBrush(C_SIDEBAR);
    FillRect(dc, &side, sb);
    DeleteObject(sb);

    draw_app_mark(dc, S(16), S(18), S(34));
    RECT app_title = { S(58), S(16), sidebar - S(10), S(42) };
    draw_text_line(dc, L"Charter", app_title, g_font_body_semibold, C_TEXT,
                   DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    RECT app_sub = { S(58), S(39), sidebar - S(10), S(59) };
    draw_text_line(dc, L"Media Player", app_sub, g_font_small, C_TEXT_DIM,
                   DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    RECT pl_label = { S(18), S(238), sidebar - S(18), S(264) };
    draw_text_line(dc, L"PLAYLISTS", pl_label, g_font_small_semibold, C_TEXT_FAINT,
                   DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    const wchar_t *page_title = L"Library";
    const wchar_t *page_sub = L"Everything saved in Charter Media Player";
    if (g_page == PAGE_LIBRARY && g_queue_view) {
        page_title = L"Active queue";
        page_sub = L"Tracks that will play next, including your queued choices";
    }
    if (g_page == PAGE_DOWNLOADS) {
        page_title = L"Add music";
        page_sub = L"Download audio or MP4 video directly into your library";
    } else if (g_page == PAGE_PLAYLIST) {
        if (g_active_playlist >= 0 && g_active_playlist < g_playlist_count) page_title = g_playlists[g_active_playlist].name;
        else page_title = L"Playlist";
        page_sub = L"Your saved playlist";
    } else if (g_page == PAGE_SETTINGS) {
        page_title = L"Settings";
        page_sub = L"Themes, playback, integrations, and storage";
    }

    RECT title_rc = { content_left, S(20), content_right, S(54) };
    draw_text_line(dc, page_title, title_rc, g_font_title, C_TEXT,
                   DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    RECT sub_rc = { content_left, S(52), content_right, S(74) };
    draw_text_line(dc, page_sub, sub_rc, g_font_small, C_TEXT_DIM,
                   DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    if (g_page == PAGE_LIBRARY || g_page == PAGE_PLAYLIST) {
        wchar_t count_text[128];
        if (g_page == PAGE_LIBRARY && g_queue_view)
            swprintf(count_text, ARRAY_LEN(count_text), L"%zu upcoming", g_queue_view_entry_count);
        else if (g_visible_count != g_track_count && g_page == PAGE_LIBRARY)
            swprintf(count_text, ARRAY_LEN(count_text), L"%zu shown", g_visible_count);
        else
            swprintf(count_text, ARRAY_LEN(count_text), L"%zu media item%ls", g_visible_count, g_visible_count == 1 ? L"" : L"s");
        RECT count_rc = { content_left, S(135), content_left + S(180), S(162) };
        draw_text_line(dc, count_text, count_rc, g_font_small, C_TEXT_DIM,
                       DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    if (g_page == PAGE_DOWNLOADS) {
        RECT card = { content_left, S(112), content_right, player_top - S(24) };
        fill_round_rect(dc, card, S(12), C_CARD);
        stroke_round_rect(dc, card, S(12), C_BORDER_SOFT);
        RECT dl_title = { card.left + S(16), card.top + S(14), card.right - S(16), card.top + S(42) };
        draw_text_line(dc, L"Download into Charter", dl_title, g_font_section, C_TEXT,
                       DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        RECT dl_sub = { card.left + S(16), card.top + S(42), card.right - S(16), card.top + S(64) };
        draw_text_line(dc, L"Download a supported link, or find a Spotify/Amazon song on YouTube by name.",
                       dl_sub, g_font_small, C_TEXT_DIM,
                       DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        wchar_t tools_text[256];
        BOOL core_ready = g_ytdlp_path[0] && g_qjs_path[0];
        if (InterlockedCompareExchange(&g_installing_tools, 0, 0)) wcscpy(tools_text, L"Preparing downloader...");
        else if (core_ready) wcscpy(tools_text, L"Downloader ready");
        else wcscpy(tools_text, L"Downloader prepares itself on first use");
        RECT tools_rc = { card.left + S(16), S(240), card.right - S(16), S(264) };
        draw_text_line(dc, tools_text, tools_rc, g_font_small, core_ready ? C_TEXT_DIM : C_ACCENT,
                       DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        RECT status_rc = { card.left + S(16), S(268), card.right - S(16), S(294) };
        draw_text_line(dc, g_download_status, status_rc, g_font_small,
                       InterlockedCompareExchange(&g_downloading, 0, 0) ? C_TEXT : C_TEXT_DIM,
                       DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        DownloadPanels panels = download_panels_for_card(card);
        fill_round_rect(dc, panels.queue, S(9), C_CARD_ALT);
        fill_round_rect(dc, panels.search, S(9), C_CARD_ALT);
        wchar_t queue_title[96];
        swprintf(queue_title, ARRAY_LEN(queue_title), L"Downloads (%zu running, %zu queued)",
                 g_download_active_count, g_download_job_count - g_download_active_count);
        RECT queue_title_rc = { panels.queue.left + S(12), S(305), panels.queue.right - S(12), S(336) };
        draw_text_line(dc, queue_title, queue_title_rc, g_font_body_semibold, C_TEXT,
                       DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        int row_y = panels.rows_top;
        int row_h = S(90);
        int row_gap = S(7);
        size_t max_rows = download_panel_visible_rows(panels.queue, row_y, row_h);
        g_queue_scroll = min(g_queue_scroll, max(0, (int)g_download_job_count - (int)max_rows));
        if (!g_download_job_count) {
            RECT empty = { panels.queue.left + S(10), row_y,
                           panels.queue.right - S(10), row_y + row_h };
            fill_round_rect(dc, empty, S(8), C_SURFACE);
            RECT empty_text = empty;
            empty_text.left += S(14);
            draw_text_line(dc, L"No active downloads. Add a URL above to begin.", empty_text,
                           g_font_small, C_TEXT_DIM,
                           DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        } else {
            size_t rows = min(g_download_job_count - g_queue_scroll, max_rows);
            for (size_t i = 0; i < rows; ++i) {
                DownloadJob *job = g_download_jobs[g_queue_scroll + i];
                if (!job) continue;
                RECT item = { panels.queue.left + S(10), row_y,
                              panels.queue.right - S(10), row_y + row_h };
                fill_round_rect(dc, item, S(8), C_SURFACE);

                wchar_t number[24];
                swprintf(number, ARRAY_LEN(number), L"#%u", job->id);
                RECT number_rc = { item.left + S(12), item.top + S(7), item.left + S(54), item.top + S(28) };
                draw_text_line(dc, number, number_rc, g_font_small_semibold, C_ACCENT,
                               DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                RECT url_rc = { item.left + S(50), item.top + S(6), item.right - S(58), item.top + S(29) };
                draw_text_line(dc, job->title[0] ? job->title : job->url, url_rc, g_font_small_semibold, C_TEXT,
                               DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

                wchar_t detail[352];
                const wchar_t *phase = job->phase == DOWNLOAD_TRANSFER ? L"Downloading" :
                    job->phase == DOWNLOAD_PROCESSING ? L"Processing" :
                    job->phase == DOWNLOAD_SAVED ? L"Saved" :
                    job->phase == DOWNLOAD_WAITING ? L"Queued" : L"Preparing";
                if (job->playlist_index > 0 && job->playlist_total > 0)
                    swprintf(detail, ARRAY_LEN(detail), L"%ls  |  %ls  |  Song %d of %d",
                             job->format, phase, job->playlist_index, job->playlist_total);
                else if (job->playlist_index > 0)
                    swprintf(detail, ARRAY_LEN(detail), L"%ls  |  %ls  |  Song %d",
                             job->format, phase, job->playlist_index);
                else swprintf(detail, ARRAY_LEN(detail), L"%ls  |  %ls  |  %ls",
                              job->source, job->format, phase);
                RECT detail_rc = { item.left + S(10), item.top + S(30), item.right - S(10), item.top + S(51) };
                draw_text_line(dc, detail, detail_rc, g_font_small, C_TEXT_DIM,
                               DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                wchar_t metrics[256];
                download_transfer_details(job, metrics, ARRAY_LEN(metrics));
                RECT metrics_rc = { item.left + S(10), item.top + S(52), item.right - S(10), item.top + S(74) };
                draw_text_line(dc, metrics, metrics_rc, g_font_small, C_TEXT_DIM,
                               DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                wchar_t percent[24];
                if (job->percent >= 0)
                    swprintf(percent, ARRAY_LEN(percent), L"%d%%", min(100, job->percent));
                else wcscpy(percent, L"...");
                RECT percent_rc = { item.right - S(54), item.top + S(7), item.right - S(10), item.top + S(29) };
                draw_text_line(dc, percent, percent_rc, g_font_small_semibold, C_TEXT,
                               DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

                RECT progress_bg = { item.left + S(10), item.bottom - S(8), item.right - S(10), item.bottom - S(4) };
                fill_round_rect(dc, progress_bg, S(2), C_CARD);
                RECT progress = progress_bg;
                progress.right = progress.left + MulDiv(progress_bg.right - progress_bg.left,
                                                        min(100, max(0, job->percent)), 100);
                if (progress.right > progress.left) fill_round_rect(dc, progress, S(2), C_ACCENT);
                row_y += row_h + row_gap;
            }
            if (rows + g_queue_scroll < g_download_job_count) {
                wchar_t more[64];
                swprintf(more, ARRAY_LEN(more), L"+ %zu more active download%ls",
                         g_download_job_count - rows - g_queue_scroll,
                         g_download_job_count - rows - g_queue_scroll == 1 ? L"" : L"s");
                RECT more_rc = { panels.queue.left + S(12), row_y,
                                 panels.queue.right - S(12), panels.queue.bottom - S(8) };
                draw_text_line(dc, more, more_rc, g_font_small, C_TEXT_DIM,
                               DT_LEFT | DT_TOP | DT_SINGLELINE);
            }
        }

        wchar_t search_title[96];
        int match_count = g_match_results ? g_match_results->count : 0;
        swprintf(search_title, ARRAY_LEN(search_title), L"Search results (%d)", match_count);
        RECT search_heading = { panels.search.left + S(12), S(305),
                                panels.search.right - S(132), S(336) };
        draw_text_line(dc, search_title, search_heading, g_font_body_semibold, C_TEXT,
                       DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        int match_row_h = S(70);
        int match_visible = download_panel_visible_rows(panels.search, panels.rows_top,
                                                       match_row_h);
        g_match_scroll = min(g_match_scroll, max(0, match_count - match_visible));
        if (!match_count) {
            RECT empty = { panels.search.left + S(10), panels.rows_top,
                           panels.search.right - S(10), panels.rows_top + S(70) };
            fill_round_rect(dc, empty, S(8), C_SURFACE);
            empty.left += S(12);
            draw_text_line(dc, g_match_searching ? L"Searching YouTube..." :
                           L"Search by name to preview YouTube matches here.", empty,
                           g_font_small, C_TEXT_DIM,
                           DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        } else {
            for (int row = 0; row < match_visible && g_match_scroll + row < match_count; ++row) {
                MatchCandidate *candidate = &g_match_results->candidates[g_match_scroll + row];
                int y = panels.rows_top + row * (match_row_h + S(7));
                RECT item = { panels.search.left + S(10), y,
                              panels.search.right - S(10), y + match_row_h };
                fill_round_rect(dc, item, S(8), C_SURFACE);
                RECT thumbnail = { item.left + S(6), y + S(7),
                                   item.left + S(98), y + S(63) };
                fill_round_rect(dc, thumbnail, S(5), C_CARD);
                draw_match_thumbnail(dc, candidate->thumbnail, thumbnail);
                RECT title = { thumbnail.right + S(9), y + S(8),
                               item.right - S(45), y + S(33) };
                RECT creator = { title.left, y + S(35), title.right, y + S(59) };
                draw_text_line(dc, candidate->title, title, g_font_small_semibold, C_TEXT,
                               DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                draw_text_line(dc, candidate->channel[0] ? candidate->channel : L"Unknown creator",
                               creator, g_font_small, C_TEXT_DIM,
                               DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                RECT action = { item.right - S(37), y + S(19),
                                item.right - S(7), y + S(49) };
                fill_round_rect(dc, action, S(6), C_ACCENT);
                draw_text_line(dc, L"↓", action, g_font_body_semibold, C_ACCENT_TEXT,
                               DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }
            RECT hint = { panels.search.left + S(12), panels.search.bottom - S(28),
                          panels.search.right - S(12), panels.search.bottom - S(6) };
            draw_text_line(dc, match_visible < match_count
                           ? L"Click to download; scroll for more matches"
                           : L"Click a match to download it",
                           hint, g_font_small, C_TEXT_FAINT,
                           DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }

    if (g_page == PAGE_SETTINGS) {
        if (g_theme_builder_open)
            paint_theme_builder(dc, content_left, content_right, player_top);
        else
            paint_settings_overview(dc, content_left, content_right);
    }

    RECT player = { 0, player_top, w, h };
    HBRUSH pb = CreateSolidBrush(C_PLAYER);
    FillRect(dc, &player, pb);
    DeleteObject(pb);
    draw_line(dc, 0, player_top, w, player_top, C_PLAYER_TOP, 1);

    RECT art = { S(14), player_top + S(16), S(82), player_top + S(84) };
    fill_round_rect(dc, art, S(7), C_SURFACE);

    Track *playing = g_current_track_index < g_track_count ? &g_tracks[g_current_track_index] : NULL;
    RECT art_content = { art.left + S(4), art.top + S(4),
                         art.right - S(4), art.bottom - S(4) };
    BOOL art_drawn = playing && draw_cached_artwork_fit(dc, playing->path, art_content);
    if (!art_drawn && playing && g_track_images && playing->image_index >= 0) {
        HICON cover = ImageList_GetIcon(g_track_images, playing->image_index, ILD_NORMAL);
        if (cover) {
            DrawIconEx(dc, art.left + S(4), art.top + S(4), cover,
                       S(60), S(60), 0, NULL, DI_NORMAL);
            art_drawn = TRUE;
            DestroyIcon(cover);
        }
    }
    if (!art_drawn && (g_icon_musical || g_app_icon)) {
        HICON fallback = g_icon_musical ? g_icon_musical : g_app_icon;
        draw_themed_ui_icon(dc, fallback, art.left + S(8), art.top + S(8),
                            S(52), S(52), C_TEXT_DIM);
    }
    RECT np_title = { S(94), player_top + S(19), min(w / 2 - S(250), S(390)), player_top + S(45) };
    if (g_playing_path[0]) draw_media_type_badge(dc, art, g_playing_is_video);
    draw_text_line(dc, g_playing_path[0] ? g_playing_title : L"Nothing playing", np_title,
                   g_font_body_semibold, C_TEXT, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    RECT np_sub = { S(94), player_top + S(47), min(w / 2 - S(250), S(390)), player_top + S(72) };
    draw_text_line(dc, g_playing_path[0] ? g_playing_artist : (g_status_text[0] ? g_status_text : L"Choose a track from your library"),
                   np_sub, g_font_small, C_TEXT_DIM,
                   DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    PlayerControlsLayout transport = player_controls_layout(w, player_top, sidebar);
    BOOL compact_player = transport.compact;
    int seek_left = transport.seek.left;
    int seek_right = transport.seek.right;
    LONGLONG pos = player_position_100ns();
    LONGLONG dur = player_duration_100ns();
    wchar_t left_time[32], right_time[32];
    format_time_100ns(pos, left_time, ARRAY_LEN(left_time));
    format_time_100ns(dur, right_time, ARRAY_LEN(right_time));
    RECT time_l = { seek_left - S(52), player_top + S(64), seek_left - S(6), player_top + S(88) };
    RECT time_r = { seek_right + S(6), player_top + S(64), seek_right + S(52), player_top + S(88) };
    draw_text_line(dc, left_time, time_l, g_font_small, C_TEXT_FAINT,
                   DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    draw_text_line(dc, right_time, time_r, g_font_small, C_TEXT_FAINT,
                   DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    if (!compact_player) {
        RECT vol_label = { transport.volume.right + S(4), player_top + S(60),
                           transport.volume.right + S(60), player_top + S(84) };
        wchar_t vol_text[32];
        swprintf(vol_text, ARRAY_LEN(vol_text), L"%d%%", g_volume_percent);
        draw_text_line(dc, vol_text, vol_label, g_font_small, C_TEXT_DIM,
                       DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }
}

static LRESULT list_custom_draw(NMLVCUSTOMDRAW *cd) {
    if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) {
        return CDRF_NOTIFYITEMDRAW;
    }

    if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
        HWND list = cd->nmcd.hdr.hwndFrom;
        BOOL queue = list == g_queue_list;
        int row = (int)cd->nmcd.dwItemSpec;
        LVITEMW item;
        ZeroMemory(&item, sizeof(item));
        item.mask = LVIF_PARAM;
        item.iItem = row;
        if (!ListView_GetItem(list, &item) || (size_t)item.lParam >= g_track_count)
            return CDRF_DODEFAULT;
        Track *track = &g_tracks[(size_t)item.lParam];
        HDC dc = cd->nmcd.hdc;
        RECT bounds;
        ListView_GetItemRect(list, row, &bounds, LVIR_BOUNDS);
        BOOL selected = (ListView_GetItemState(list, row, LVIS_SELECTED) & LVIS_SELECTED) != 0;
        BOOL hot = !queue && row == g_list_hover_row;
        BOOL blacklisted = current_context_path_is_blacklisted(track->path);
        COLORREF background = blacklisted
            ? (selected ? blend_color(C_BLACKLIST, C_ACCENT, 22)
                        : (hot ? blend_color(C_BLACKLIST_DARK, C_BLACKLIST, 45)
                               : C_BLACKLIST_DARK))
            : (selected ? C_SELECTED
                        : (hot ? C_CARD_ALT : C_BG));
        if (track->starred && !selected && !hot)
            background = blend_color(C_BG, C_ACCENT, 13);
        HBRUSH brush = CreateSolidBrush(background);
        FillRect(dc, &bounds, brush);
        DeleteObject(brush);
        if (track->starred) {
            RECT marker = { bounds.left, bounds.top + S(5), bounds.left + S(4), bounds.bottom - S(5) };
            fill_round_rect(dc, marker, S(2), C_ACCENT);
        }
        RECT icon_rc, title_rc, artist_rc, actions_rc = {0};
        ListView_GetSubItemRect(list, row, 0, LVIR_BOUNDS, &icon_rc);
        ListView_GetSubItemRect(list, row, 1, LVIR_BOUNDS, &title_rc);
        ListView_GetSubItemRect(list, row, 2, LVIR_BOUNDS, &artist_rc);
        if (!queue) ListView_GetSubItemRect(list, row, 3, LVIR_BOUNDS, &actions_rc);
        if (g_track_images && track->image_index >= 0) {
            HICON cover = ImageList_GetIcon(g_track_images, track->image_index, ILD_NORMAL);
            if (cover) {
                int image_w = S(88);
                int image_h = S(52);
                DrawIconEx(dc, icon_rc.left + S(8),
                           icon_rc.top + (icon_rc.bottom - icon_rc.top - image_h) / 2,
                           cover, image_w, image_h, 0, NULL, DI_NORMAL);
                DestroyIcon(cover);
            }
        } else {
            HICON fallback = track->is_video && g_icon_youtube ? g_icon_youtube :
                             (g_icon_musical ? g_icon_musical : g_app_icon);
            if (fallback) {
                int size = S(34);
                draw_themed_ui_icon(dc, fallback,
                    icon_rc.left + (icon_rc.right - icon_rc.left - size) / 2,
                    icon_rc.top + (icon_rc.bottom - icon_rc.top - size) / 2,
                    size, size, C_TEXT_DIM);
            }
        }

        RECT media_art = {icon_rc.left + S(8), icon_rc.top + (icon_rc.bottom - icon_rc.top - S(52)) / 2,
            icon_rc.left + S(96), icon_rc.top + (icon_rc.bottom - icon_rc.top + S(52)) / 2};
        draw_media_type_badge(dc, media_art, track->is_video);
        RECT title_line = title_rc;
        title_line.left += S(10);
        title_line.top += S(7);
        title_line.bottom = title_line.top + S(24);
        draw_text_line(dc, track->title, title_line, g_font_body_semibold, C_TEXT,
                       DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        wchar_t size_text[104];
        if (queue && (size_t)row < g_queue_view_entry_count)
            wcscpy(size_text, g_queue_view_entries[row].manual
                                ? (row == 0 ? L"Next in queue" : L"Added to queue")
                                : L"Automatic playback");
        else format_media_size_and_length(track, size_text, ARRAY_LEN(size_text));
        RECT size_line = title_rc;
        size_line.left += S(10);
        size_line.top += S(31);
        size_line.bottom -= S(5);
        draw_text_line(dc, size_text, size_line, g_font_small, C_TEXT_FAINT,
                       DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        artist_rc.left += S(10);
        artist_rc.right -= S(8);
        draw_text_line(dc, track->artist, artist_rc, g_font_body, C_TEXT_DIM,
                       DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        if (!queue) {
            BOOL playlist_actions = g_page == PAGE_PLAYLIST;
            HICON library_icons[] = { g_icon_star, g_icon_heart, g_icon_blacklist,
                                      g_icon_add, g_icon_folder, g_icon_trash };
            HICON playlist_icons[] = { g_icon_star, g_icon_heart, g_icon_blacklist,
                                       g_icon_folder, g_icon_close };
            HICON *action_icons = playlist_actions ? playlist_icons : library_icons;
            int action_count = playlist_actions ? 5 : 6;
            for (int i = 0; i < action_count; ++i) {
                RECT action = { actions_rc.left + S(4 + i * 40), actions_rc.top + S(10),
                                actions_rc.left + S(36 + i * 40), actions_rc.bottom - S(10) };
                if ((i == 0 && track->starred) || (i == 1 && track->liked))
                    fill_round_rect(dc, action, S(7), blend_color(C_SURFACE, C_ACCENT, i == 1 ? 72 : 30));
                if (i == 2 && blacklisted)
                    fill_round_rect(dc, action, S(7), C_BLACKLIST);
                if (action_icons[i]) {
                    int icon_size = S(20);
                    draw_themed_ui_icon(dc, action_icons[i],
                        action.left + (action.right - action.left - icon_size) / 2,
                        action.top + (action.bottom - action.top - icon_size) / 2,
                        icon_size, icon_size, C_TEXT);
                }
            }
        }
        draw_line(dc, bounds.left, bounds.bottom - 1, bounds.right, bounds.bottom - 1,
                  C_BORDER_SOFT, 1);
        if (!queue && g_list_dragging && row == g_list_drag_target) {
            /* The move operation inserts after the target when moving down.
               Keep the entire marker inside that row's repaint bounds. */
            int thickness = min(bounds.bottom - bounds.top, max(1, S(2)));
            BOOL after = g_list_drag_start < g_list_drag_target;
            RECT marker = { bounds.left, after ? bounds.bottom - thickness : bounds.top,
                            bounds.right, after ? bounds.bottom : bounds.top + thickness };
            HBRUSH marker_brush = CreateSolidBrush(C_ACCENT);
            FillRect(dc, &marker, marker_brush);
            DeleteObject(marker_brush);
        }
        return CDRF_SKIPDEFAULT;
    }

    return CDRF_DODEFAULT;
}

static void update_button_enabled_state(void) {
    BOOL has_selection = selected_track() != NULL;
    BOOL downloading = InterlockedCompareExchange(&g_downloading, 0, 0) != 0;
    BOOL installing = InterlockedCompareExchange(&g_installing_tools, 0, 0) != 0;

    if (g_download) {
        BOOL matching = g_download_source == ID_SOURCE_SPOTIFY ||
                        g_download_source == ID_SOURCE_AMAZON ||
                        g_download_source == ID_SOURCE_SEARCH;
        const wchar_t *label = installing ? L"Preparing..." :
                               matching ? L"Find match" : L"Download";
        cgapi_set_text(g_download, label);
    }

    if (g_play) EnableWindow(g_play, has_selection ||
                             (g_playing_path[0] && (g_is_playing || g_is_paused)) ||
                             ListView_GetItemCount(g_list) > 0 ||
                             (g_queue_view && g_queue_view_entry_count > 0) ||
                             (g_micro_mode && g_micro_media_path[0]));
    if (g_previous) EnableWindow(g_previous,
        ListView_GetItemCount(g_list) > 0 || g_manual_queue_count > 0);
    if (g_next) EnableWindow(g_next,
        ListView_GetItemCount(g_list) > 0 || g_manual_queue_count > 0);
    if (g_open_folder) EnableWindow(g_open_folder, has_selection);
    if (g_add_playlist) EnableWindow(g_add_playlist, has_selection);
    if (g_delete_media) EnableWindow(g_delete_media, has_selection);
    if (g_star_media) EnableWindow(g_star_media, has_selection);
    if (g_heart_media) EnableWindow(g_heart_media, has_selection);
    if (g_remove_playlist) EnableWindow(g_remove_playlist,
        g_page == PAGE_PLAYLIST && g_active_playlist >= 0 &&
        g_active_playlist < g_playlist_count && !g_playlists[g_active_playlist].is_builtin);
    if (g_edit_playlist) EnableWindow(g_edit_playlist, g_active_playlist >= 0 &&
        g_page == PAGE_PLAYLIST && !g_playlists[g_active_playlist].is_builtin);
    if (g_open_library) EnableWindow(g_open_library, g_library_ready);
    if (g_refresh) EnableWindow(g_refresh, g_library_ready);
    if (g_import_media) EnableWindow(g_import_media, g_library_ready);

    if (g_url_edit) EnableWindow(g_url_edit, !installing);
    if (g_source) EnableWindow(g_source, !installing);
    if (g_format) EnableWindow(g_format, !installing);
    if (g_resolution) EnableWindow(g_resolution, !installing);
    if (g_download) EnableWindow(g_download, g_library_ready && !installing &&
        !InterlockedCompareExchange(&g_match_searching, 0, 0));
    if (g_clear_matches) EnableWindow(g_clear_matches,
        !InterlockedCompareExchange(&g_match_searching, 0, 0) &&
        (g_match_results || (g_url_edit && GetWindowTextLengthW(g_url_edit) > 0)));
    if (g_install_tools) EnableWindow(g_install_tools, !downloading && !installing);
    if (g_output) EnableWindow(g_output, TRUE);
    if (g_discord_app_id_edit) {
        EnableWindow(g_discord_app_id_edit, TRUE);
        SendMessageW(g_discord_app_id_edit, EM_SETREADONLY, g_discord_use_provided, 0);
    }
    if (g_discord_mode) EnableWindow(g_discord_mode, TRUE);
    if (g_discord_toggle) EnableWindow(g_discord_toggle, TRUE);
    if (g_discord_save) EnableWindow(g_discord_save, TRUE);
    if (g_default_apps) EnableWindow(g_default_apps, TRUE);
    if (g_background_listening) {
        EnableWindow(g_background_listening, TRUE);
        cgapi_set_text(g_background_listening,
            g_background_listening_enabled
                ? L"Background: On" : L"Background: Off");
    }
    if (g_compact_minimize) {
        cgapi_set_text(g_compact_minimize, g_compact_background_enabled
            ? L"Shrink: On" : L"Shrink: Off");
    }
    if (g_pinned_background) {
        EnableWindow(g_pinned_background, g_compact_background_enabled);
        cgapi_set_text(g_pinned_background,
            g_pinned_background_enabled ? L"Pinned: On" : L"Pinned: Off");
    }
    if (g_priority_media_keys) {
        EnableWindow(g_priority_media_keys, TRUE);
        cgapi_set_text(g_priority_media_keys,
            !g_priority_media_keys_enabled ? L"Priority: Off"
            : g_priority_media_keys_hook ? L"Priority: On" : L"Priority: Retry");
    }
    if (g_migrate_storage) {
        EnableWindow(g_migrate_storage, g_using_legacy_storage);
        cgapi_set_text(g_migrate_storage,
                       g_using_legacy_storage ? L"Migrate & restart" : L"No migration needed");
    }

    if (g_play) InvalidateRect(g_play, NULL, FALSE);
    if (g_star_media) InvalidateRect(g_star_media, NULL, FALSE);
    if (g_heart_media) InvalidateRect(g_heart_media, NULL, FALSE);
    if (g_loop) InvalidateRect(g_loop, NULL, FALSE);
    if (g_shuffle) InvalidateRect(g_shuffle, NULL, FALSE);
    if (g_discord_toggle) InvalidateRect(g_discord_toggle, NULL, FALSE);
    if (g_background_listening) InvalidateRect(g_background_listening, NULL, FALSE);
    if (g_compact_minimize) InvalidateRect(g_compact_minimize, NULL, FALSE);
    if (g_pinned_background) InvalidateRect(g_pinned_background, NULL, FALSE);
    if (g_priority_media_keys) InvalidateRect(g_priority_media_keys, NULL, FALSE);
}

static void paint_owner_draw_item(const DRAWITEMSTRUCT *dis) {
    if (!dis || dis->itemID == (UINT)-1) return;
    HDC dc = dis->hDC;
    RECT rc = dis->rcItem;
    BOOL selected = (dis->itemState & ODS_SELECTED) != 0;
    BOOL focused = (dis->itemState & ODS_FOCUS) != 0;
    COLORREF bg = C_SIDEBAR;
    COLORREF fg = C_TEXT_DIM;

    if (dis->CtlID == ID_OUTPUT || dis->CtlID == ID_THEME_SELECT) {
        bg = selected ? C_SURFACE_HOVER : C_SURFACE;
        fg = C_TEXT;
    } else if (dis->CtlID == ID_PLAYLIST_LIST) {
        bg = selected ? C_SURFACE : C_SIDEBAR;
        fg = selected ? C_TEXT : C_TEXT_DIM;
    }

    HBRUSH brush = CreateSolidBrush(bg);
    FillRect(dc, &rc, brush);
    DeleteObject(brush);

    wchar_t text[256] = L"";
    if (dis->CtlID == ID_OUTPUT || dis->CtlID == ID_THEME_SELECT) {
        SendMessageW(dis->hwndItem, CB_GETLBTEXT, dis->itemID, (LPARAM)text);
    } else {
        SendMessageW(dis->hwndItem, LB_GETTEXT, dis->itemID, (LPARAM)text);
    }

    RECT tr = rc;
    if (dis->CtlID == ID_PLAYLIST_LIST) {
        int icon_size = S(36);
        int ix = rc.left + S(10);
        int iy = rc.top + ((rc.bottom - rc.top) - icon_size) / 2;
        if ((int)dis->itemID < g_playlist_count && g_playlists[dis->itemID].artwork) {
            BITMAP bm;
            ZeroMemory(&bm, sizeof(bm));
            GetObject(g_playlists[dis->itemID].artwork, sizeof(bm), &bm);
            HDC mem = CreateCompatibleDC(dc);
            HGDIOBJ old = SelectObject(mem, g_playlists[dis->itemID].artwork);
            BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
            if (!AlphaBlend(dc, ix, iy, icon_size, icon_size, mem, 0, 0,
                            max(1, bm.bmWidth), max(1, abs(bm.bmHeight)), blend)) {
                SetStretchBltMode(dc, HALFTONE);
                StretchBlt(dc, ix, iy, icon_size, icon_size, mem, 0, 0,
                           max(1, bm.bmWidth), max(1, abs(bm.bmHeight)), SRCCOPY);
            }
            SelectObject(mem, old);
            DeleteDC(mem);
        } else if ((int)dis->itemID < g_playlist_count && g_playlists[dis->itemID].is_builtin && g_icon_heart) {
            draw_themed_ui_icon(dc, g_icon_heart, ix, iy,
                                icon_size, icon_size, C_TEXT_DIM);
        } else if (g_app_icon) {
            DrawIconEx(dc, ix, iy, g_app_icon, icon_size, icon_size, 0, NULL, DI_NORMAL);
        }
        tr.left = ix + icon_size + S(10);
    } else {
        tr.left += S(10);
    }
    tr.right -= S(8);

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, fg);
    SelectObject(dc, dis->CtlID == ID_OUTPUT ? g_font_small : g_font_body);
    DrawTextW(dc, text, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    if (dis->CtlID == ID_PLAYLIST_LIST && selected) {
        RECT mark = { rc.left + S(2), rc.top + S(7), rc.left + S(5), rc.bottom - S(7) };
        fill_round_rect(dc, mark, S(2), C_ACCENT);
    }
    if (focused && dis->CtlID == ID_OUTPUT) {
        RECT focus = rc;
        InflateRect(&focus, -S(1), -S(1));
        stroke_round_rect(dc, focus, S(5), C_ACCENT);
    }
}

static void apply_windows_11_window_style(HWND hwnd) {
    BOOL dark = !g_theme_is_light;
    HRESULT hr = DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
    if (FAILED(hr)) {
        DwmSetWindowAttribute(hwnd, 19, &dark, sizeof(dark));
    }

    int corner_preference = 2; /* DWMWCP_ROUND */
    DwmSetWindowAttribute(hwnd, 33, &corner_preference, sizeof(corner_preference));
}

#include "streamer_source.inc.c"

/* Win32 popup menus do not inherit a window's DWM title-bar setting. Ask the
   Windows theme service to use its native dark menu renderer for this dark app. */
static void enable_dark_app_mode(void) {
    typedef int (WINAPI *SetPreferredAppModeFn)(int mode);
    typedef void (WINAPI *FlushMenuThemesFn)(void);
    union { FARPROC raw; SetPreferredAppModeFn call; } preferred;
    union { FARPROC raw; FlushMenuThemesFn call; } flush;
    HMODULE theme = LoadLibraryW(L"uxtheme.dll");
    if (!theme) return;
    preferred.raw = GetProcAddress(theme, MAKEINTRESOURCEA(135));
    flush.raw = GetProcAddress(theme, MAKEINTRESOURCEA(136));
    if (preferred.call) preferred.call(g_theme_is_light ? 3 : 2); /* ForceLight / ForceDark */
    if (flush.call) flush.call();
    FreeLibrary(theme);
}

static void discord_read_app_id_field(wchar_t *output, size_t output_count) {
    if (!output || output_count == 0) return;
    output[0] = L'\0';
    if (!g_discord_app_id_edit) return;
    wchar_t raw[64] = L"";
    GetWindowTextW(g_discord_app_id_edit, raw, ARRAY_LEN(raw));
    wchar_t *start = raw;
    while (*start && iswspace(*start)) ++start;
    wchar_t *end = start + wcslen(start);
    while (end > start && iswspace(end[-1])) --end;
    *end = L'\0';
    wcsncpy(output, start, output_count - 1);
    output[output_count - 1] = L'\0';
}

static void save_discord_settings_from_ui(void) {
    wchar_t app_id[ARRAY_LEN(g_discord_app_id)];
    if (g_discord_use_provided) {
        wcscpy(app_id, DISCORD_PROVIDED_APP_ID);
    } else {
        discord_read_app_id_field(app_id, ARRAY_LEN(app_id));
        wcsncpy(g_discord_custom_app_id, app_id, ARRAY_LEN(g_discord_custom_app_id) - 1);
        g_discord_custom_app_id[ARRAY_LEN(g_discord_custom_app_id) - 1] = L'\0';
    }
    BOOL changed = wcscmp(app_id, g_discord_app_id) != 0;
    if (changed) discord_disconnect(TRUE);
    wcsncpy(g_discord_app_id, app_id, ARRAY_LEN(g_discord_app_id) - 1);
    g_discord_app_id[ARRAY_LEN(g_discord_app_id) - 1] = L'\0';
    SetWindowTextW(g_discord_app_id_edit, g_discord_app_id);

    if (!save_discord_config()) {
        discord_set_status(L"Could not save Discord settings.");
    } else if (!g_discord_enabled) {
        discord_set_status(L"Saved. Discord presence is off.");
    } else if (!discord_app_id_valid(g_discord_app_id)) {
        discord_disconnect(FALSE);
        discord_set_status(L"Enter a valid numeric Discord Application ID.");
    } else {
        g_discord_last_attempt = 0;
        discord_mark_dirty();
        discord_set_status(L"Waiting for the Discord desktop app...");
        discord_tick();
    }
    update_button_enabled_state();
}

static void toggle_discord_id_mode(void) {
    if (!g_discord_use_provided) {
        discord_read_app_id_field(g_discord_custom_app_id, ARRAY_LEN(g_discord_custom_app_id));
    }
    discord_disconnect(TRUE);
    g_discord_use_provided = !g_discord_use_provided;
    if (g_discord_use_provided) wcscpy(g_discord_app_id, DISCORD_PROVIDED_APP_ID);
    else wcsncpy(g_discord_app_id, g_discord_custom_app_id, ARRAY_LEN(g_discord_app_id) - 1);
    g_discord_app_id[ARRAY_LEN(g_discord_app_id) - 1] = L'\0';
    update_discord_mode_ui();
    discord_set_status(g_discord_use_provided
        ? L"Using Charter's provided Discord application. Save to connect."
        : L"Enter your custom Discord Application ID, then save.");
    save_discord_config();
    update_button_enabled_state();
}

static void toggle_discord_presence(void) {
    g_discord_enabled = !g_discord_enabled;
    update_discord_toggle_label();
    if (!g_discord_enabled) {
        discord_disconnect(TRUE);
        discord_set_status(L"Disabled");
    } else {
        wchar_t app_id[ARRAY_LEN(g_discord_app_id)];
        if (g_discord_use_provided) wcscpy(app_id, DISCORD_PROVIDED_APP_ID);
        else discord_read_app_id_field(app_id, ARRAY_LEN(app_id));
        wcsncpy(g_discord_app_id, app_id, ARRAY_LEN(g_discord_app_id) - 1);
        g_discord_app_id[ARRAY_LEN(g_discord_app_id) - 1] = L'\0';
        if (!discord_app_id_valid(g_discord_app_id)) {
            discord_set_status(L"Enter a valid numeric Discord Application ID.");
        } else {
            g_discord_last_attempt = 0;
            discord_mark_dirty();
            discord_set_status(L"Waiting for the Discord desktop app...");
            discord_tick();
        }
    }
    save_discord_config();
    update_button_enabled_state();
}

static void request_storage_migration(void) {
    if (!g_using_legacy_storage || !g_legacy_storage_available) {
        set_status(L"No automatic legacy migration is currently available.");
        return;
    }
    int answer = MessageBoxW(
        g_main,
        L"Charter Media Player will close, move all Charter Music Browser data "
        L"to the new AppData folder, update playlist paths, and restart.\n\n"
        L"Any active downloads will be cancelled. Continue?",
        L"Migrate legacy storage",
        MB_YESNO | MB_ICONINFORMATION | MB_DEFBUTTON2);
    if (answer != IDYES) return;
    g_storage_migration_requested = TRUE;
    g_force_exit_requested = TRUE;
    SendMessageW(g_main, WM_CLOSE, 0, 0);
}

static BOOL CALLBACK set_child_visibility(HWND child, LPARAM show) {
    ShowWindow(child, show ? SW_SHOW : SW_HIDE);
    return TRUE;
}

static void enter_micro_player_mode(void) {
    if (!g_main) return;
    g_micro_mode = TRUE;
    g_compact_mode = FALSE;
    EnumChildWindows(g_main, set_child_visibility, FALSE);
    ShowWindow(g_play, SW_SHOW);
    ShowWindow(g_seek, SW_SHOW);
    ShowWindow(g_volume, SW_SHOW);
    SetWindowTextW(g_main, L"Charter Media Player - Micro player");

    RECT current;
    GetWindowRect(g_main, &current);
    int width = S(620);
    int height = S(170);
    SetWindowPos(g_main, NULL, current.left, current.top, width, height,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    layout_micro_player(g_main);
    update_button_enabled_state();
}

static void enter_compact_mode(BOOL resize_for_capture) {
    if (!g_compact_background_enabled || g_compact_mode || !g_main) return;
    g_restore_window_placement.length = 0;
    RECT original;
    if (resize_for_capture && !IsIconic(g_main)) {
        g_restore_window_placement.length = sizeof(g_restore_window_placement);
        if (!GetWindowPlacement(g_main, &g_restore_window_placement) ||
            !GetWindowRect(g_main, &original))
            g_restore_window_placement.length = 0;
    }
    g_compact_mode = TRUE;
    g_compact_pinned_active = g_restore_window_placement.length && g_pinned_background_enabled;
    EnumChildWindows(g_main, set_child_visibility, FALSE);
    if (g_restore_window_placement.length) {
        int width = S(560), height = S(132);
        int x = original.left;
        int y = original.top;
        HWND insert_after = NULL;
        UINT flags = SWP_NOACTIVATE | SWP_FRAMECHANGED;
        if (g_compact_pinned_active) {
            HMONITOR monitor = MonitorFromWindow(g_main, MONITOR_DEFAULTTONEAREST);
            MONITORINFO info = { .cbSize = sizeof(info) };
            if (GetMonitorInfoW(monitor, &info)) {
                x = info.rcWork.left + (info.rcWork.right - info.rcWork.left - width) / 2;
                y = info.rcWork.top + S(8);
            }
            insert_after = HWND_TOPMOST;
            flags |= SWP_SHOWWINDOW;
            SetWindowTextW(g_main, L"Charter Media Player - Pinned player");
        } else {
            flags |= SWP_NOZORDER;
        }
        g_compact_resize_in_progress = TRUE;
        /* A compact rectangle needs the restored non-client frame. Resizing
           while maximized would retain the maximized caption and border insets. */
        if (IsZoomed(g_main)) ShowWindow(g_main, SW_RESTORE);
        SetWindowPos(g_main, insert_after, x, y, width, height, flags);
        g_compact_resize_in_progress = FALSE;
    }
    RedrawWindow(g_main, NULL, NULL,
                 RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_UPDATENOW | RDW_ALLCHILDREN);
    /* Commit the compact frame before Windows hides the minimized window. This
       leaves capture software with a useful last frame instead of the full UI. */
    DwmFlush();
}

static void leave_compact_mode(void) {
    if (!g_compact_mode || !g_main) return;
    BOOL was_pinned = g_compact_pinned_active;
    g_compact_mode = FALSE;
    g_compact_pinned_active = FALSE;
    SetWindowTextW(g_main, APP_TITLE);
    if (was_pinned)
        SetWindowPos(g_main, HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (g_restore_window_placement.length) {
        SetWindowPlacement(g_main, &g_restore_window_placement);
        g_restore_window_placement.length = 0;
    }
    EnumChildWindows(g_main, set_child_visibility, TRUE);
    if (g_install_tools) ShowWindow(g_install_tools, SW_HIDE);
    update_page_visibility();
    layout_ui(g_main);
    RedrawWindow(g_main, NULL, NULL, RDW_INVALIDATE | RDW_FRAME);
}

static void select_only_list_row(int row) {
    ListView_SetItemState(g_list, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    ListView_SetItemState(g_list, row, LVIS_SELECTED | LVIS_FOCUSED,
                          LVIS_SELECTED | LVIS_FOCUSED);
}

static void handle_row_action(const NMLISTVIEW *click) {
    if (!click || click->iItem < 0 || click->iSubItem != 3) return;
    LVITEMW item = {0};
    item.mask = LVIF_PARAM;
    item.iItem = click->iItem;
    if (!ListView_GetItem(g_list, &item) || (size_t)item.lParam >= g_track_count) return;
    RECT actions;
    ListView_GetSubItemRect(g_list, click->iItem, 3, LVIR_BOUNDS, &actions);
    int relative_x = click->ptAction.x - actions.left - S(4);
    int action_count = g_page == PAGE_PLAYLIST ? 5 : 6;
    if (relative_x < 0 || relative_x >= S(40) * action_count) return;
    int slot = relative_x / max(1, S(40));
    size_t index = (size_t)item.lParam;
    if (slot == 0) {
        set_track_starred(index, !g_tracks[index].starred);
        save_media_flags();
        populate_list_preserving_position();
    } else if (slot == 1) {
        set_track_liked(index, !g_tracks[index].liked);
        save_media_flags();
        sync_liked_playlist();
        if (g_page == PAGE_PLAYLIST && g_active_playlist >= 0 &&
            g_active_playlist < g_playlist_count &&
            g_playlists[g_active_playlist].is_builtin) load_active_playlist();
        populate_list_preserving_position();
    } else if (slot == 2) {
        toggle_track_blacklisted(index);
    } else if (g_page == PAGE_PLAYLIST && slot == 3) {
        wchar_t args[MAX_PATH * 4 + 32];
        swprintf(args, ARRAY_LEN(args), L"/select,\"%ls\"", g_tracks[index].path);
        ShellExecuteW(g_main, L"open", L"explorer.exe", args, NULL, SW_SHOWNORMAL);
    } else if (g_page == PAGE_PLAYLIST && slot == 4) {
        select_only_list_row(click->iItem);
        remove_selected_from_active_playlist();
    } else if (g_page == PAGE_LIBRARY && slot == 3) {
        select_only_list_row(click->iItem);
        show_add_to_playlist_menu(g_list);
    } else if (g_page == PAGE_LIBRARY && slot == 4) {
        wchar_t args[MAX_PATH * 4 + 32];
        swprintf(args, ARRAY_LEN(args), L"/select,\"%ls\"", g_tracks[index].path);
        ShellExecuteW(g_main, L"open", L"explorer.exe", args, NULL, SW_SHOWNORMAL);
    } else if (g_page == PAGE_LIBRARY && slot == 5) {
        select_only_list_row(click->iItem);
        delete_selected_media();
    }
    update_button_enabled_state();
}

static void show_track_queue_menu(HWND list, int row, POINT screen) {
    if (row < 0) return;
    LVITEMW item = {0};
    item.mask = LVIF_PARAM;
    item.iItem = row;
    if (!ListView_GetItem(list, &item) || (size_t)item.lParam >= g_track_count)
        return;
    size_t index = (size_t)item.lParam;
    const wchar_t *path = g_tracks[index].path;
    if (!(ListView_GetItemState(list, row, LVIS_SELECTED) & LVIS_SELECTED)) {
        ListView_SetItemState(list, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_SetItemState(list, row, LVIS_SELECTED | LVIS_FOCUSED,
                              LVIS_SELECTED | LVIS_FOCUSED);
    }

    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    enum { MENU_QUEUE_ADD = 7001, MENU_QUEUE_NEXT, MENU_QUEUE_REMOVE, MENU_PLAYLIST_ADD };
    AppendMenuW(menu, MF_STRING, MENU_QUEUE_ADD, L"Add to queue");
    AppendMenuW(menu, MF_STRING, MENU_QUEUE_NEXT, L"Queue next");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING |
        ((list == g_queue_list || queue_path_is_pending(path)) ? 0 : MF_GRAYED),
        MENU_QUEUE_REMOVE, L"Remove from current queue");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, MENU_PLAYLIST_ADD, L"Add to playlist...");
    SetForegroundWindow(g_main);
    UINT choice = TrackPopupMenu(menu,
        TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON,
        screen.x, screen.y, 0, g_main, NULL);
    DestroyMenu(menu);
    if (choice == MENU_PLAYLIST_ADD) {
        show_add_to_playlist_menu(list);
    } else if (choice == MENU_QUEUE_ADD || choice == MENU_QUEUE_NEXT) {
        BOOL next = choice == MENU_QUEUE_NEXT;
        if (enqueue_manual_track(path, next))
            set_status(next ? L"Track queued next." : L"Track added to queue.");
        else set_status(L"Could not add that track to the queue.");
    } else if (choice == MENU_QUEUE_REMOVE) {
        remove_from_current_queue(path);
        set_status(L"Track removed from the current queue.");
    }
    if (choice) update_button_enabled_state();
}

static void fill_background_tray_data(NOTIFYICONDATAW *data) {
    if (!data) return;
    ZeroMemory(data, sizeof(*data));
    data->cbSize = sizeof(*data);
    data->hWnd = g_main;
    data->uID = 1;
    data->uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    data->uCallbackMessage = WM_APP_BACKGROUND_TRAY;
    data->hIcon = g_app_icon_small ? g_app_icon_small : g_app_icon;

    wchar_t tooltip[256];
    if (g_playing_title[0])
        swprintf(tooltip, ARRAY_LEN(tooltip), L"Charter Media Player - %ls",
                 g_playing_title);
    else
        wcscpy(tooltip, L"Charter Media Player - Background listening");
    wcsncpy(data->szTip, tooltip, ARRAY_LEN(data->szTip) - 1);
    data->szTip[ARRAY_LEN(data->szTip) - 1] = L'\0';
}

static BOOL show_background_tray_icon(void) {
    NOTIFYICONDATAW data;
    fill_background_tray_data(&data);
    if (g_background_tray_visible &&
        Shell_NotifyIconW(NIM_MODIFY, &data))
        return TRUE;
    g_background_tray_visible = FALSE;
    if (!Shell_NotifyIconW(NIM_ADD, &data)) return FALSE;
    g_background_tray_visible = TRUE;
    return TRUE;
}

static void update_background_tray_icon(void) {
    if (g_background_hidden && g_background_tray_visible)
        show_background_tray_icon();
}

static void remove_background_tray_icon(void) {
    if (!g_background_tray_visible || !g_main) return;
    NOTIFYICONDATAW data;
    fill_background_tray_data(&data);
    Shell_NotifyIconW(NIM_DELETE, &data);
    g_background_tray_visible = FALSE;
}

static void restore_from_background(void) {
    if (!g_main) return;
    g_background_hidden = FALSE;
    remove_background_tray_icon();
    ShowWindow(g_main, SW_SHOW);
    ShowWindow(g_main, SW_RESTORE);
    SetForegroundWindow(g_main);
}

static void show_background_tray_menu(void) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, ID_TRAY_RESTORE, L"Open Charter Media Player");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    UINT playback_flags = g_playing_path[0] ? MF_STRING : MF_STRING | MF_GRAYED;
    AppendMenuW(menu, playback_flags, ID_TRAY_PREVIOUS, L"Previous track");
    AppendMenuW(menu, playback_flags, ID_TRAY_PLAY_PAUSE,
                g_is_playing ? L"Pause" : L"Play");
    AppendMenuW(menu, playback_flags, ID_TRAY_NEXT, L"Next track");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, ID_TRAY_SETTINGS, L"Settings");
    HMENU streamer = create_streamer_menu();
    if (streamer && !AppendMenuW(menu, MF_POPUP, (UINT_PTR)streamer, L"Streamer Source"))
        DestroyMenu(streamer);
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, ID_TRAY_EXIT, L"Exit");
    SetMenuDefaultItem(menu, ID_TRAY_RESTORE, FALSE);
    POINT cursor;
    GetCursorPos(&cursor);
    SetForegroundWindow(g_main);
    UINT choice = TrackPopupMenu(menu,
        TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
        cursor.x, cursor.y, 0, g_main, NULL);
    DestroyMenu(menu);
    PostMessageW(g_main, WM_NULL, 0, 0);
    if (choice == ID_TRAY_RESTORE) {
        restore_from_background();
    } else if (choice == ID_TRAY_PREVIOUS) {
        play_previous_track();
    } else if (choice == ID_TRAY_PLAY_PAUSE) {
        pause_resume();
    } else if (choice == ID_TRAY_NEXT) {
        play_next_track();
    } else if (choice == ID_TRAY_SETTINGS) {
        restore_from_background();
        set_page(PAGE_SETTINGS);
    } else if (choice == ID_TRAY_EXIT) {
        g_force_exit_requested = TRUE;
        SendMessageW(g_main, WM_CLOSE, 0, 0);
    } else {
        handle_streamer_menu(choice);
    }
}

static void handle_background_tray_message(LPARAM event) {
    if (event == WM_LBUTTONUP || event == WM_LBUTTONDBLCLK) {
        restore_from_background();
    } else if (event == WM_RBUTTONUP || event == WM_CONTEXTMENU) {
        show_background_tray_menu();
    }
}

static void remember_playing_duration(void) {
    if (!g_playing_path[0] || g_current_track_index >= g_track_count) return;
    Track *track = &g_tracks[g_current_track_index];
    if (track->duration_100ns || _wcsicmp(track->path, g_playing_path) != 0) return;
    LONGLONG duration = player_duration_100ns();
    if (duration <= 0) return;
    track->duration_100ns = duration;
    MediaDetailsCacheEntry *cached = find_media_details_cache(track->path);
    if (media_details_cache_is_current(cached, track->size_bytes, track->last_write_time))
        cached->duration_100ns = duration;
    InvalidateRect(g_list, NULL, FALSE);
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (g_taskbar_created_message && msg == g_taskbar_created_message) {
        g_background_tray_visible = FALSE;
        if (g_background_hidden) show_background_tray_icon();
        return 0;
    }
    switch (msg) {
        case WM_COPYDATA: {
            const COPYDATASTRUCT *data = (const COPYDATASTRUCT *)lParam;
            if (!data || data->dwData != APP_COPYDATA_OPEN_MEDIA || !data->lpData ||
                data->cbData < sizeof(wchar_t) ||
                data->cbData > sizeof(g_micro_media_path) ||
                data->cbData % sizeof(wchar_t)) return FALSE;
            size_t chars = data->cbData / sizeof(wchar_t);
            const wchar_t *incoming = (const wchar_t *)data->lpData;
            if (!wmemchr(incoming, L'\0', chars)) return FALSE;
            wchar_t path[ARRAY_LEN(g_micro_media_path)];
            wcsncpy(path, incoming, ARRAY_LEN(path) - 1);
            path[ARRAY_LEN(path) - 1] = L'\0';
            if (g_compact_mode) leave_compact_mode();
            restore_from_background();
            if (g_micro_mode) {
                wcsncpy(g_micro_media_path, path, ARRAY_LEN(g_micro_media_path) - 1);
                g_micro_media_path[ARRAY_LEN(g_micro_media_path) - 1] = L'\0';
            }
            if (!play_external_media_at(path, 0, FALSE))
                set_status(L"Charter could not open the requested media file.");
            return TRUE;
        }

        case WM_CREATE:
            g_main = hwnd;
            g_dpi = GetDpiForWindow(hwnd);
            if (!g_dpi) g_dpi = 96;
            apply_windows_11_window_style(hwnd);
            if (g_standalone_role != STANDALONE_NONE) {
                create_standalone_ui(hwnd);
                initialize_standalone_preferences();
                SetTimer(hwnd, 1, 250, NULL);
                if (g_standalone_parent)
                    PostMessageW(g_standalone_parent, WM_APP_CHILD_READY,
                                 (WPARAM)hwnd, (LPARAM)GetCurrentProcessId());
                return 0;
            }
            g_taskbar_created_message = RegisterWindowMessageW(L"TaskbarCreated");
            create_ui(hwnd);
            if (initialize_library_path()) {
                streamer_source_changed();
                if (camera_registered()) start_camera_output();
                if (g_micro_media_path[0])
                    set_status(L"Opening external media in the micro player...");
                else
                    refresh_library();
            } else {
                set_status(L"Could not create the Charter music library in AppData.");
            }
            SetTimer(hwnd, 1, 250, NULL);
            update_button_enabled_state();
            return 0;

        case WM_SIZE:
            if (g_standalone_role == STANDALONE_VIDEO) return 0;
            if (wParam == SIZE_MINIMIZED) {
                if (!g_micro_mode) enter_compact_mode(FALSE);
                return 0;
            }
            if (g_compact_mode) {
                if (g_compact_resize_in_progress) {
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                leave_compact_mode();
                return 0;
            }
            layout_ui(hwnd);
            return 0;

        case WM_ACTIVATEAPP:
            /* Losing focus must not change the window or its rendering mode. */
            break;

        case WM_SYSCOMMAND:
            if (g_compact_pinned_active && (wParam & 0xFFF0) == SC_RESTORE) {
                leave_compact_mode();
                return 0;
            }
            if (g_compact_background_enabled && !g_micro_mode &&
                (wParam & 0xFFF0) == SC_MINIMIZE) {
                enter_compact_mode(TRUE);
                if (g_compact_pinned_active) return 0;
            }
            /* Let DefWindowProc perform a real minimize after the capture frame
               is prepared. The compact player is never left visible on-screen. */
            break;

        case WM_APP_CHILD_READY:
            if (g_standalone_role == STANDALONE_NONE && g_child_process &&
                GetProcessId(g_child_process) == (DWORD)lParam) {
                g_child_window = (HWND)wParam;
                PostMessageW(g_child_window, WM_APP_CHILD_VOLUME,
                             (WPARAM)g_volume_percent, 0);
                if (g_pending_child_output) {
                    PostMessageW(g_child_window, WM_APP_CHILD_OUTPUT, 0, 0);
                    g_pending_child_output = FALSE;
                }
                if (g_pending_child_toggle) {
                    PostMessageW(g_child_window, WM_APP_CHILD_TOGGLE, 0, 0);
                    g_pending_child_toggle = FALSE;
                }
            }
            return 0;
        case WM_APP_CHILD_TOGGLE:
            if (g_standalone_role != STANDALONE_NONE) pause_resume();
            return 0;
        case WM_APP_CHILD_SEEK:
            if (g_standalone_role != STANDALONE_NONE)
                player_seek_to((LONGLONG)(UINT_PTR)wParam);
            return 0;
        case WM_APP_CHILD_VOLUME:
            if (g_standalone_role != STANDALONE_NONE)
                set_player_volume_percent((int)wParam);
            return 0;
        case WM_APP_CHILD_OUTPUT:
            if (g_standalone_role == STANDALONE_VIDEO) {
                LONGLONG position = player_position_100ns();
                load_player_preferences();
                enumerate_audio_outputs();
                apply_player_volume();
                player_seek_to(position);
            }
            return 0;
        case WM_APP_CHILD_POSITION:
            if (g_standalone_role == STANDALONE_NONE && g_child_process &&
                (HWND)wParam == g_child_window) {
                InterlockedExchange64(&g_player_position, (LONGLONG)(UINT_PTR)lParam);
            }
            return 0;
        case WM_APP_CHILD_DURATION:
            if (g_standalone_role == STANDALONE_NONE && g_child_process &&
                (HWND)wParam == g_child_window) {
                InterlockedExchange64(&g_player_duration, (LONGLONG)(UINT_PTR)lParam);
            }
            return 0;
        case WM_APP_CHILD_ENDED:
            if (g_standalone_role == STANDALONE_NONE && g_child_process &&
                GetProcessId(g_child_process) == (DWORD)lParam) {
                g_is_playing = FALSE;
                g_is_paused = TRUE;
                set_status(L"Video finished. Its player remains open.");
                discord_mark_dirty();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;

        case WM_LBUTTONUP:
            if (g_compact_pinned_active) {
                leave_compact_mode();
                SetForegroundWindow(hwnd);
                return 0;
            }
            break;

        case WM_LBUTTONDOWN:
            if (g_page == PAGE_SETTINGS && g_theme_builder_open &&
                !g_micro_mode && !g_compact_mode) {
                POINT point = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
                RECT client;
                GetClientRect(hwnd, &client);
                int left = S(220) + S(28), right = client.right - S(28);
                int grid_top = S(THEME_COLOR_GRID_TOP);
                int grid_bottom = client.bottom - S(104) - S(28);
                int gap = S(12);
                int columns = theme_builder_columns(right - left);
                int col_w = (right - left - S(32) - gap * (columns - 1)) / columns;
                if (point.y >= grid_top && point.y < grid_bottom) {
                    int row = (point.y - grid_top) / S(70);
                    int row_y = grid_top + row * S(70);
                    int visible = max(0, (grid_bottom - grid_top) / S(70));
                    for (int column = 0; column < columns; ++column) {
                        int x = left + S(16) + column * (col_w + gap);
                        int color = (g_theme_builder_scroll + row) * columns + column;
                        if (row < visible && color < TC_COUNT &&
                            point.y < row_y + S(64) &&
                            point.x >= x && point.x < x + col_w) {
                            theme_pick_color((ThemeColor)color);
                            return 0;
                        }
                    }
                }
            }
            if (g_page == PAGE_DOWNLOADS && !g_micro_mode && !g_compact_mode &&
                g_match_results) {
                RECT client;
                GetClientRect(hwnd, &client);
                RECT card = { S(220) + S(28), S(112), client.right - S(28),
                              client.bottom - S(104) - S(24) };
                DownloadPanels panels = download_panels_for_card(card);
                POINT point = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
                int row_h = S(70), stride = row_h + S(7);
                if (PtInRect(&panels.search, point) && point.y >= panels.rows_top) {
                    int row = (point.y - panels.rows_top) / stride;
                    int y = panels.rows_top + row * stride;
                    int visible = download_panel_visible_rows(panels.search,
                                                               panels.rows_top, row_h);
                    int index = g_match_scroll + row;
                    if (row < visible && point.y < y + row_h &&
                        point.x >= panels.search.left + S(10) &&
                        point.x < panels.search.right - S(10) &&
                        index < g_match_results->count) {
                        download_match_at(index);
                        return 0;
                    }
                }
            }
            break;

        case WM_MOUSEWHEEL:
            if (g_page == PAGE_SETTINGS && g_theme_builder_open &&
                !g_micro_mode && !g_compact_mode) {
                RECT client;
                GetClientRect(hwnd, &client);
                POINT point = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
                ScreenToClient(hwnd, &point);
                if (point.x >= S(220) + S(28) && point.x < client.right - S(28) &&
                    point.y >= S(THEME_COLOR_GRID_TOP) &&
                    point.y < client.bottom - S(104) - S(16)) {
                    int grid_bottom = client.bottom - S(104) - S(28);
                    int visible = max(0, (grid_bottom - S(THEME_COLOR_GRID_TOP)) / S(70));
                    int columns = theme_builder_columns(client.right - S(220) - S(56));
                    int max_scroll = max(0, (TC_COUNT + columns - 1) / columns - visible);
                    int change = (short)HIWORD(wParam) > 0 ? -1 : 1;
                    g_theme_builder_scroll = max(0, min(max_scroll,
                                                         g_theme_builder_scroll + change));
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            if (g_page == PAGE_DOWNLOADS && !g_micro_mode && !g_compact_mode) {
                RECT client;
                GetClientRect(hwnd, &client);
                RECT card = { S(220) + S(28), S(112), client.right - S(28),
                              client.bottom - S(104) - S(24) };
                DownloadPanels panels = download_panels_for_card(card);
                POINT point = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
                ScreenToClient(hwnd, &point);
                int change = (short)HIWORD(wParam) > 0 ? -1 : 1;
                if (PtInRect(&panels.search, point)) {
                    int count = g_match_results ? g_match_results->count : 0;
                    int visible = download_panel_visible_rows(panels.search,
                                                               panels.rows_top, S(70));
                    g_match_scroll = max(0, min(max(0, count - visible),
                                                g_match_scroll + change));
                    InvalidateRect(hwnd, &panels.search, FALSE);
                    return 0;
                }
                if (PtInRect(&panels.queue, point)) {
                    int visible = download_panel_visible_rows(panels.queue,
                                                               panels.rows_top, S(90));
                    g_queue_scroll = max(0, min(max(0, (int)g_download_job_count - visible),
                                                g_queue_scroll + change));
                    InvalidateRect(hwnd, &panels.queue, FALSE);
                    return 0;
                }
            }
            break;

        case WM_DPICHANGED: {
            UINT new_dpi = HIWORD(wParam);
            if (!new_dpi) new_dpi = LOWORD(wParam);
            if (new_dpi) g_dpi = new_dpi;
            RECT *suggested = (RECT *)lParam;
            SetWindowPos(hwnd, NULL,
                         suggested->left, suggested->top,
                         suggested->right - suggested->left,
                         suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            create_fonts();
            SendMessageW(g_playlist_list, WM_SETFONT, (WPARAM)g_font_body, TRUE);
            SendMessageW(g_list, WM_SETFONT, (WPARAM)g_font_body, TRUE);
            SendMessageW(g_output, WM_SETFONT, (WPARAM)g_font_small, TRUE);
            layout_ui(hwnd);
            return 0;
        }

        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (id == ID_NAV_LIBRARY && code == BN_CLICKED) {
                set_page(PAGE_LIBRARY);
            } else if (id == ID_NAV_DOWNLOADS && code == BN_CLICKED) {
                set_page(PAGE_DOWNLOADS);
            } else if (id == ID_NAV_SETTINGS && code == BN_CLICKED) {
                set_page(PAGE_SETTINGS);
            } else if (id == ID_PLAYLIST_LIST && code == LBN_SELCHANGE) {
                int sel = (int)SendMessageW(g_playlist_list, LB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < g_playlist_count) {
                    g_active_playlist = sel;
                    load_active_playlist();
                    set_page(PAGE_PLAYLIST);
                }
            } else if (id == ID_NEW_PLAYLIST && code == BN_CLICKED) {
                if (show_playlist_editor(-1)) {
                    load_active_playlist();
                    set_page(PAGE_PLAYLIST);
                    set_status(L"Created a new playlist.");
                }
            } else if (id == ID_EDIT_PLAYLIST && code == BN_CLICKED) {
                if (g_active_playlist >= 0 && show_playlist_editor(g_active_playlist)) {
                    set_page(PAGE_PLAYLIST);
                    set_status(L"Playlist updated.");
                }
            } else if (id == ID_ADD_PLAYLIST && code == BN_CLICKED) {
                show_add_to_playlist_menu(g_list);
                update_button_enabled_state();
            } else if (id == ID_REMOVE_PLAYLIST && code == BN_CLICKED) {
                if (delete_active_playlist()) {
                    set_page(PAGE_LIBRARY);
                    set_status(L"Playlist deleted. Its media remains in the Library.");
                }
                update_button_enabled_state();
            } else if (id == ID_OPEN_LIBRARY && code == BN_CLICKED) {
                open_library_folder();
                update_button_enabled_state();
            } else if (id == ID_REFRESH && code == BN_CLICKED) {
                refresh_library();
                update_button_enabled_state();
            } else if (id == ID_IMPORT_MEDIA && code == BN_CLICKED) {
                import_media_files();
                update_button_enabled_state();
            } else if (id == ID_QUEUE_TOGGLE && code == BN_CLICKED) {
                g_queue_view = !g_queue_view;
                if (g_queue_view) populate_queue_view();
                update_page_visibility();
                layout_ui(hwnd);
            } else if (id == ID_DELETE_MEDIA && code == BN_CLICKED) {
                delete_selected_media();
                update_button_enabled_state();
            } else if (id == ID_STAR_MEDIA && code == BN_CLICKED) {
                toggle_selected_star();
                update_button_enabled_state();
            } else if (id == ID_HEART_MEDIA && code == BN_CLICKED) {
                toggle_selected_heart();
                update_button_enabled_state();
            } else if (id == ID_DOWNLOAD && code == BN_CLICKED) {
                start_download();
                update_button_enabled_state();
            } else if (id == ID_CLEAR_MATCHES && code == BN_CLICKED) {
                clear_match_search();
            } else if (id == ID_SOURCE && code == BN_CLICKED) {
                show_source_menu();
            } else if (id == ID_URL && code == EN_CHANGE) {
                wchar_t source_url[4096];
                GetWindowTextW(g_url_edit, source_url, ARRAY_LEN(source_url));
                if (is_http_url(source_url)) {
                    int detected = source_for_url(source_url);
                    if (detected != g_download_source) set_download_source(detected);
                }
                if (g_clear_matches) EnableWindow(g_clear_matches,
                    !InterlockedCompareExchange(&g_match_searching, 0, 0) &&
                    (g_match_results || source_url[0]));
            } else if (id == ID_FORMAT && code == BN_CLICKED) {
                show_format_menu();
                update_button_enabled_state();
            } else if (id == ID_RESOLUTION && code == BN_CLICKED) {
                show_resolution_menu();
                update_button_enabled_state();
            } else if (id == ID_INSTALL_TOOLS && code == BN_CLICKED) {
                start_install_tools();
                update_button_enabled_state();
            } else if (id == ID_SEARCH && code == EN_CHANGE) {
                SetTimer(hwnd, 3, 120, NULL);
            } else if (id == ID_PLAY && code == BN_CLICKED) {
                pause_resume();
                update_button_enabled_state();
            } else if (id == ID_PREVIOUS && code == BN_CLICKED) {
                play_previous_track();
                update_button_enabled_state();
            } else if (id == ID_NEXT && code == BN_CLICKED) {
                play_next_track();
                update_button_enabled_state();
            } else if (id == ID_LOOP && code == BN_CLICKED) {
                g_loop_enabled = !g_loop_enabled;
                mark_player_preferences_dirty();
                set_status(g_loop_enabled ? L"Loop is on." : L"Loop is off.");
                update_button_enabled_state();
            } else if (id == ID_SHUFFLE && code == BN_CLICKED) {
                g_shuffle_mode = (enum ShuffleMode)(((int)g_shuffle_mode + 1) % 3);
                reset_playback_queue(TRUE);
                populate_queue_view();
                mark_player_preferences_dirty();
                set_status(g_shuffle_mode == SHUFFLE_SMART
                    ? L"Smart Shuffle is on. Recent artists are held back for five songs."
                    : (g_shuffle_mode == SHUFFLE_STANDARD
                        ? L"Shuffle is on. Previous and Next now follow playback history."
                        : L"Shuffle is off. Playback history and the upcoming queue were reset."));
                update_button_enabled_state();
                /* Replace the entire old button frame before the new mode is shown. */
                RedrawWindow(g_shuffle, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
            } else if (id == ID_OPEN_FOLDER && code == BN_CLICKED) {
                open_selected_folder();
            } else if (id == ID_REFRESH_OUTPUTS && code == BN_CLICKED) {
                enumerate_audio_outputs();
                set_status(L"Audio output devices refreshed.");
            } else if (id == ID_THEME_SELECT && code == CBN_SELCHANGE &&
                       !g_theme_selector_updating) {
                int selected = (int)SendMessageW(g_theme_select, CB_GETCURSEL, 0, 0);
                theme_select_entry(selected);
                update_page_visibility();
                set_status(L"Theme applied.");
            } else if (id == ID_THEME_NEW && code == BN_CLICKED) {
                if (theme_create_custom()) {
                    theme_open_builder();
                    set_status(L"New theme created. Choose its colors and fonts, then save.");
                } else {
                    MessageBoxW(hwnd, L"Charter could not create a theme JSON file.",
                                APP_TITLE, MB_OK | MB_ICONERROR);
                }
            } else if (id == ID_THEME_EDIT && code == BN_CLICKED) {
                theme_open_builder();
            } else if (id == ID_THEME_DELETE && code == BN_CLICKED) {
                if (theme_delete_selected()) set_status(L"Theme moved to the Recycle Bin.");
            } else if (id == ID_THEME_IMPORT && code == BN_CLICKED) {
                if (theme_import_file()) set_status(L"Theme imported and selected.");
            } else if (id == ID_THEME_EXPORT && code == BN_CLICKED) {
                if (theme_export_active()) set_status(L"Theme exported as JSON.");
            } else if (id == ID_THEME_REFRESH && code == BN_CLICKED) {
                load_themes();
                g_theme_refresh_pending = FALSE;
                set_status(L"Themes refreshed from disk.");
            } else if (id == ID_THEME_BACK && code == BN_CLICKED) {
                theme_close_builder(FALSE);
            } else if (id == ID_THEME_SAVE && code == BN_CLICKED) {
                theme_close_builder(TRUE);
                if (!g_theme_builder_open) set_status(L"Theme saved.");
            } else if (id == ID_THEME_BODY_FONT && code == BN_CLICKED) {
                theme_pick_font(FALSE);
            } else if (id == ID_THEME_DISPLAY_FONT && code == BN_CLICKED) {
                theme_pick_font(TRUE);
            } else if (id == ID_THEME_MEDIA_TYPE_BADGES && code == BN_CLICKED) {
                theme_toggle_media_type_badges();
            } else if (id == ID_DISCORD_TOGGLE && code == BN_CLICKED) {
                toggle_discord_presence();
            } else if (id == ID_DISCORD_MODE && code == BN_CLICKED) {
                toggle_discord_id_mode();
            } else if (id == ID_DISCORD_SAVE && code == BN_CLICKED) {
                save_discord_settings_from_ui();
            } else if (id == ID_DISCORD_HIDE_BLACKLIST && code == BN_CLICKED) {
                g_discord_hide_blacklisted = !g_discord_hide_blacklisted;
                update_discord_toggle_label();
                save_discord_config();
                discord_mark_dirty();
                discord_tick();
            } else if (id == ID_MIGRATE_STORAGE && code == BN_CLICKED) {
                request_storage_migration();
            } else if (id == ID_LIBRARY_SYNC && code == BN_CLICKED) {
                sync_show_dialog();
            } else if (id == ID_STREAMER_SOURCE && code == BN_CLICKED) {
                HMENU menu = create_streamer_menu();
                if (menu) {
                    RECT button;
                    GetWindowRect(g_streamer_source_button, &button);
                    UINT choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN,
                                                 button.right, button.bottom, 0, hwnd, NULL);
                    DestroyMenu(menu);
                    handle_streamer_menu(choice);
                }
            } else if (id == ID_DEFAULT_APPS && code == BN_CLICKED) {
                if (register_media_file_handlers()) {
                    set_status(L"Charter is registered for supported media. Choose its defaults in Windows Settings.");
                    open_default_apps_settings();
                } else {
                    set_status(L"Windows could not register Charter's media-file handlers.");
                    MessageBoxW(hwnd,
                        L"Charter could not register its media-file handlers for this Windows account.",
                        APP_TITLE, MB_OK | MB_ICONERROR);
                }
            } else if (id == ID_BACKGROUND_LISTENING && code == BN_CLICKED) {
                g_background_listening_enabled = !g_background_listening_enabled;
                mark_player_preferences_dirty();
                set_status(g_background_listening_enabled
                    ? L"Background listening is enabled. Close hides Charter without stopping playback."
                    : L"Background listening is disabled. Close exits Charter normally.");
                update_button_enabled_state();
            } else if (id == ID_COMPACT_MINIMIZE && code == BN_CLICKED) {
                g_compact_background_enabled = !g_compact_background_enabled;
                if (!g_compact_background_enabled) g_pinned_background_enabled = FALSE;
                mark_player_preferences_dirty();
                set_status(g_compact_background_enabled
                    ? L"Charter will shrink when minimized. Pinning can now be enabled."
                    : L"Charter will minimize normally. Pinning has been disabled.");
                update_button_enabled_state();
            } else if (id == ID_PINNED_BACKGROUND && code == BN_CLICKED) {
                if (!g_compact_background_enabled) return 0;
                g_pinned_background_enabled = !g_pinned_background_enabled;
                mark_player_preferences_dirty();
                set_status(g_pinned_background_enabled
                    ? L"Pinned background player is enabled. Minimize to pin it above other windows."
                    : L"Pinned background player is disabled. Minimize will hide Charter normally.");
                update_button_enabled_state();
            } else if (id == ID_PRIORITY_MEDIA_KEYS && code == BN_CLICKED) {
                if (g_priority_media_keys_enabled && g_priority_media_keys_hook)
                    g_priority_media_keys_enabled = FALSE;
                else
                    g_priority_media_keys_enabled = TRUE;
                BOOL hooked = apply_priority_media_keys();
                mark_player_preferences_dirty();
                set_status(!g_priority_media_keys_enabled
                    ? L"Priority media keys are off; Windows and other players receive them normally."
                    : hooked
                        ? L"Priority media keys are on while Charter plays, even in the background."
                        : L"Windows could not capture priority media keys. Click Retry or turn them off.");
                update_button_enabled_state();
            } else if (id == ID_OUTPUT &&
                       (code == CBN_SELCHANGE || code == CBN_SELENDOK)) {
                int sel = (int)SendMessageW(g_output, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < g_audio_output_count) {
                    BOOL output_changed = sel != g_audio_output_index;
                    BOOL preference_changed = _wcsicmp(
                        g_audio_output_preference, g_audio_outputs[sel].name) != 0;
                    g_audio_output_index = sel;
                    if (preference_changed) {
                        wcsncpy(g_audio_output_preference, g_audio_outputs[sel].name,
                                ARRAY_LEN(g_audio_output_preference) - 1);
                        g_audio_output_preference[
                            ARRAY_LEN(g_audio_output_preference) - 1] = L'\0';
                        mark_player_preferences_dirty();
                    }
                    if (output_changed) restart_on_selected_output();
                    if (output_changed || preference_changed)
                        set_status(L"Audio output changed.");
                }
            }
            return 0;
        }

        case WM_APP_SLIDER_CHANGED:
            if ((int)wParam == ID_VOLUME) {
                set_player_volume_percent((int)lParam);
            } else if (((int)wParam == ID_SEEK || (int)wParam == ID_VIDEO_SEEK) &&
                       g_playing_path[0]) {
                LONGLONG duration = player_duration_100ns();
                if (duration > 0) {
                    LONGLONG target = (duration * (LONGLONG)(int)lParam) / 1000LL;
                    player_seek_to(target);
                }
            }
            return 0;

        case WM_APP_AUDIO_COMPLETE: {
            if ((LONG)lParam != InterlockedCompareExchange(&g_playback_generation, 0, 0))
                return 0;
            BOOL failed = wParam != 0;
            if (failed) {
                BOOL return_to_micro = g_external_launch && g_external_playback;
                stop_playback();
                set_status(L"Charter could not decode this track with the Windows Media Foundation audio engine.");
                if (return_to_micro) {
                    enter_micro_player_mode();
                    ShowWindow(g_main, SW_SHOW);
                }
            } else if (g_external_playback || g_current_track_index < g_track_count) {
                play_after_completion();
            }
            update_button_enabled_state();
            return 0;
        }

        case WM_APP_VIDEO_COMPLETE: {
            if ((IMFPMediaPlayer *)lParam != g_video_player) return 0;
            BOOL failed = wParam != 0;
            if (failed) {
                BOOL return_to_micro = g_external_launch && g_external_playback &&
                    g_standalone_role != STANDALONE_VIDEO;
                stop_playback();
                set_status(L"Charter could not decode this video. Try MP4 (H.264/AAC) or install the needed Windows codec.");
                if (g_standalone_role == STANDALONE_VIDEO) {
                    MessageBoxW(g_video_window ? g_video_window : hwnd,
                        L"Charter could not decode this video. Try MP4 (H.264/AAC) or install the needed Windows codec.",
                        APP_TITLE, MB_OK | MB_ICONERROR);
                    g_force_exit_requested = TRUE;
                    PostMessageW(g_main, WM_CLOSE, 0, 0);
                }
                if (return_to_micro) {
                    enter_micro_player_mode();
                    ShowWindow(g_main, SW_SHOW);
                }
            } else if (g_external_playback || g_current_track_index < g_track_count) {
                play_after_completion();
            }
            update_button_enabled_state();
            return 0;
        }

        case WM_APP_VIDEO_AUDIO_READY: {
            LONG generation = (LONG)lParam;
            if (generation != InterlockedCompareExchange(
                                  &g_video_audio_generation, 0, 0) ||
                !g_video_player)
                return 0;
            BOOL failed = wParam != 0;
            g_video_audio_ready = TRUE;
            g_video_audio_failed = failed;
            if (failed && g_video_start_dispatched) {
                g_video_uses_custom_audio = FALSE;
                apply_player_volume();
            } else {
                start_video_when_ready();
            }
            if (failed)
                set_status(L"Video is playing through the Windows default output because the selected device could not decode this audio track.");
            return 0;
        }

        case WM_APP_VIDEO_MEDIA_READY:
            if ((IMFPMediaPlayer *)lParam == g_video_player) {
                g_video_media_ready = TRUE;
                start_video_when_ready();
            }
            return 0;

        case WM_TIMER:
            if (wParam == DOWNLOAD_REFRESH_TIMER) {
                KillTimer(hwnd, DOWNLOAD_REFRESH_TIMER);
                g_download_refresh_pending = FALSE;
                refresh_library();
                return 0;
            }
            if (wParam == 1 && g_standalone_role == STANDALONE_VIDEO &&
                g_standalone_parent && IsWindow(g_standalone_parent)) {
                PostMessageW(g_standalone_parent, WM_APP_CHILD_POSITION,
                    (WPARAM)hwnd, (LPARAM)player_position_100ns());
                PostMessageW(g_standalone_parent, WM_APP_CHILD_DURATION,
                    (WPARAM)hwnd, (LPARAM)player_duration_100ns());
            }
            if (wParam == 1 && g_standalone_role != STANDALONE_NONE) {
                if (!g_seek_dragging && g_playing_path[0]) {
                    LONGLONG duration = player_duration_100ns();
                    if (duration > 0) {
                        int value = (int)((player_position_100ns() * 1000LL) / duration);
                        if (g_seek) slider_set_value(g_seek, value);
                        if (g_video_seek) slider_set_value(g_video_seek, value);
                    }
                }
                if (g_standalone_role == STANDALONE_AUDIO && g_is_playing)
                    InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (wParam == 1 && g_child_process &&
                WaitForSingleObject(g_child_process, 0) == WAIT_OBJECT_0) {
                CloseHandle(g_child_process);
                g_child_process = NULL;
                g_child_window = NULL;
                stop_playback();
                set_status(L"Video player closed.");
            }
            if (wParam == 3) {
                KillTimer(hwnd, 3);
                if (g_page == PAGE_LIBRARY || g_page == PAGE_PLAYLIST) {
                    reset_playback_queue(FALSE);
                    populate_list();
                }
                return 0;
            }
            if (wParam == 1) {
                theme_check_for_changes();
                streamer_tick();
                remember_playing_duration();
                if (g_background_hidden && !g_background_tray_visible)
                    show_background_tray_icon();
                if (g_player_preferences_dirty &&
                    GetTickCount64() - g_player_preferences_changed_at >= 750) {
                    if (!save_player_preferences())
                        g_player_preferences_changed_at = GetTickCount64();
                }
                if (!g_compact_mode && !g_seek_dragging && g_playing_path[0]) {
                    LONGLONG duration = player_duration_100ns();
                    LONGLONG pos = player_position_100ns();
                    if (duration > 0) {
                        int value = (int)((pos * 1000LL) / duration);
                        slider_set_value(g_seek, value);
                        if (g_video_seek) slider_set_value(g_video_seek, value);
                    }
                }
                if (!g_compact_mode && g_is_playing && !g_background_hidden &&
                    !IsIconic(hwnd)) {
                    RECT player_rc;
                    GetClientRect(hwnd, &player_rc);
                    player_rc.top = max(0, player_rc.bottom - S(110));
                    InvalidateRect(hwnd, &player_rc, FALSE);
                }
                discord_tick();
            }
            return 0;

        case WM_APPCOMMAND:
            if (handle_media_app_command(lParam)) return TRUE;
            break;

        case WM_APP_PRIORITY_MEDIA_KEY:
            if (g_priority_media_keys_enabled && g_priority_media_keys_hook)
                handle_media_command((int)wParam);
            return 0;

        case WM_APP_BACKGROUND_TRAY:
            handle_background_tray_message(lParam);
            return 0;

        case WM_APP_SYNC_STATUS: {
            sync_handle_status((int)wParam, (wchar_t *)lParam);
            return 0;
        }

        case WM_APP_LIBRARY_BATCH: {
            LibraryBatchResult *batch = (LibraryBatchResult *)lParam;
            if (!batch) return 0;
            if (batch->generation != current_library_generation()) {
                free_library_batch_result(batch);
                return 0;
            }

            for (size_t b = 0; b < batch->count; ++b) {
                LibraryItemResult *result = &batch->items[b];
                size_t track_index = (size_t)-1;
                for (size_t i = 0; i < g_track_count; ++i) {
                    if (_wcsicmp(g_tracks[i].path, result->path) == 0 &&
                        g_tracks[i].size_bytes == result->size_bytes &&
                        g_tracks[i].last_write_time == result->last_write_time) {
                        track_index = i;
                        break;
                    }
                }

                if (track_index < g_track_count) {
                    Track *track = &g_tracks[track_index];
                    if (result->duration_100ns > 0)
                        track->duration_100ns = result->duration_100ns;
                    else
                        result->duration_100ns = track->duration_100ns;
                    wchar_t title_buf[MAX_PATH * 2];
                    title_from_filename(base_name(track->path), title_buf,
                                        ARRAY_LEN(title_buf));
                    const wchar_t *title = result->title && result->title[0]
                                               ? result->title : title_buf;
                    const wchar_t *artist = result->artist && result->artist[0]
                                                ? result->artist : L"Unknown artist";
                    wchar_t *new_title = dup_wstr(title);
                    wchar_t *new_artist = dup_wstr(artist);
                    if (new_title && new_artist) {
                        free(track->title);
                        free(track->artist);
                        track->title = new_title;
                        track->artist = new_artist;
                        if (_wcsicmp(g_playing_path, track->path) == 0) {
                            set_playing_snapshot_values(track->path, track->title,
                                                        track->artist, track->is_video);
                            discord_mark_dirty();
                        }
                    } else {
                        free(new_title);
                        free(new_artist);
                    }

                    BOOL cached = store_media_details_cache(result);
                    if (cached) result->thumbnail = NULL;
                    MediaDetailsCacheEntry *cache_entry =
                        find_media_details_cache(track->path);
                    HBITMAP thumbnail = cached && cache_entry
                                            ? cache_entry->thumbnail
                                            : result->thumbnail;
                    if (track->image_index < 0 && thumbnail && g_track_images)
                        track->image_index = ImageList_Add(
                            g_track_images, thumbnail, NULL);

                    int rows = ListView_GetItemCount(g_list);
                    for (int row = 0; row < rows; ++row) {
                        LVITEMW item;
                        ZeroMemory(&item, sizeof(item));
                        item.mask = LVIF_PARAM;
                        item.iItem = row;
                        if (!ListView_GetItem(g_list, &item) ||
                            (size_t)item.lParam != track_index)
                            continue;
                        ListView_SetItemText(g_list, row, 1, track->title);
                        ListView_SetItemText(g_list, row, 2, track->artist);
                        item.mask = LVIF_IMAGE;
                        item.iImage = track->image_index;
                        ListView_SetItem(g_list, &item);
                        break;
                    }
                }
                ++g_library_details_loaded;
            }

            if (g_library_details_loaded > g_library_details_total)
                g_library_details_loaded = g_library_details_total;
            wchar_t status[256];
            swprintf(status, ARRAY_LEN(status),
                     L"Library ready. Loading details... %zu of %zu.",
                     g_library_details_loaded, g_library_details_total);
            set_status(status);
            InvalidateRect(g_list, NULL, FALSE);
            if (g_queue_view) InvalidateRect(g_queue_list, NULL, FALSE);
            free_library_batch_result(batch);
            return 0;
        }

        case WM_APP_LIBRARY_DONE: {
            if ((LONG)wParam != current_library_generation()) return 0;
            g_library_details_loaded = g_library_details_total;
            wchar_t query[512] = L"";
            if (g_search) GetWindowTextW(g_search, query, ARRAY_LEN(query));
            if (query[0] && (g_page == PAGE_LIBRARY || g_page == PAGE_PLAYLIST))
                populate_list();
            wchar_t status[256];
            swprintf(status, ARRAY_LEN(status),
                     L"Library ready. %zu media item%ls found.",
                     g_track_count, g_track_count == 1 ? L"" : L"s");
            set_status(status);
            update_button_enabled_state();
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }

        case WM_APP_DOWNLOAD_UPDATE: {
            DownloadUpdate *update = (DownloadUpdate *)lParam;
            if (update) {
                int pct = update->percent;
                if (pct < 0 && InterlockedCompareExchange(&g_downloading, 0, 0)) pct = g_download_percent;
                DownloadJob *updated_job = (DownloadJob *)update->job;
                if (updated_job) {
                    for (size_t i = 0; i < g_download_job_count; ++i) {
                        if (g_download_jobs[i] != updated_job) continue;
                        apply_download_progress(updated_job, update);
                        invalidate_download_progress();
                        break;
                    }
                }
                set_download_status(update->text, pct);
                free(update);
            }
            return 0;
        }

        case WM_APP_PLAYLIST_ENTRY:
            handle_playlist_entry((PlaylistDownloadEntry *)lParam);
            return 0;
        case WM_APP_DOWNLOAD_DONE:
            complete_download_job((DWORD)wParam, (DownloadJob *)lParam);
            return 0;

        case WM_APP_MATCH_READY:
            handle_match_ready((MatchRequest *)lParam);
            return 0;

        case WM_APP_MATCH_THUMBNAIL:
            handle_match_thumbnail((MatchThumbnailUpdate *)lParam);
            return 0;

        case WM_APP_TOOLS_DONE: {
            DWORD failed = (DWORD)wParam;
            if (g_tools_thread) { CloseHandle(g_tools_thread); g_tools_thread = NULL; }
            InterlockedExchange(&g_installing_tools, 0);
            refresh_tool_paths();

            BOOL pending = InterlockedExchange(&g_pending_download, 0) != 0;
            BOOL pending_playback = InterlockedExchange(&g_pending_playback, 0) != 0;
            BOOL need_ffmpeg = InterlockedExchange(&g_pending_need_ffmpeg, 0) != 0;
            BOOL ready = g_ytdlp_path[0] && g_qjs_path[0] && (!need_ffmpeg || g_ffmpeg_path[0]);
            if (!failed && ready) {
                set_download_status(L"Downloader ready.", -1);
                update_button_enabled_state();
                InvalidateRect(hwnd, NULL, FALSE);
                if (pending) start_download();
                if (pending_playback) {
                    if (g_pending_playback_external && g_pending_external_path[0]) {
                        play_external_media_at(g_pending_external_path,
                                               g_pending_playback_position,
                                               g_pending_playback_paused);
                    } else if (g_pending_playback_index < g_track_count) {
                        play_track_index_at(g_pending_playback_index,
                                            g_pending_playback_position,
                                            g_pending_playback_paused);
                    }
                }
            } else {
                g_pending_playback_index = (size_t)-1;
                set_download_status(L"Charter could not prepare the downloader automatically. Check your internet connection and try again.", -1);
                if (pending_playback) set_status(L"Charter could not prepare the compatibility decoder for this media file.");
                update_button_enabled_state();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            g_pending_playback_external = FALSE;
            g_pending_external_path[0] = L'\0';
            return 0;
        }

        case WM_NOTIFY: {
            NMHDR *hdr = (NMHDR *)lParam;
            if (!hdr) return 0;
            if (hdr->idFrom == ID_LIST) {
                if (hdr->code == NM_RCLICK) {
                    NMLISTVIEW *click = (NMLISTVIEW *)lParam;
                    POINT screen = click->ptAction;
                    ClientToScreen(g_list, &screen);
                    show_track_queue_menu(g_list, click->iItem, screen);
                    return 0;
                }
                if (hdr->code == NM_DBLCLK) {
                    NMLISTVIEW *click = (NMLISTVIEW *)lParam;
                    if (click->iItem >= 0 && click->iSubItem != 3) {
                        play_selected();
                        update_button_enabled_state();
                    }
                    return 0;
                }
                if (hdr->code == LVN_ITEMCHANGED) {
                    if (g_list_populating) return 0;
                    NMLISTVIEW *changed = (NMLISTVIEW *)lParam;
                    if (changed->iItem >= 0) {
                        RECT item_rect;
                        if (ListView_GetItemRect(g_list, changed->iItem,
                                                 &item_rect, LVIR_BOUNDS))
                            InvalidateRect(g_list, &item_rect, FALSE);
                    }
                    update_button_enabled_state();
                    return 0;
                }
                if (hdr->code == LVN_BEGINDRAG) {
                    NMLISTVIEW *drag = (NMLISTVIEW *)lParam;
                    g_list_dragging = TRUE;
                    g_list_drag_start = drag->iItem;
                    g_list_drag_target = drag->iItem;
                    SetCapture(g_list);
                    return 0;
                }
                if (hdr->code == NM_CLICK) {
                    NMLISTVIEW *click = (NMLISTVIEW *)lParam;
                    if (click->iItem >= 0 && click->iSubItem == 3) {
                        handle_row_action(click);
                    }
                    return 0;
                }
                if (hdr->code == NM_CUSTOMDRAW) return list_custom_draw((NMLVCUSTOMDRAW *)lParam);
            }
            if (hdr->idFrom == ID_QUEUE_LIST) {
                if (hdr->code == NM_RCLICK) {
                    NMLISTVIEW *click = (NMLISTVIEW *)lParam;
                    POINT screen = click->ptAction;
                    ClientToScreen(g_queue_list, &screen);
                    show_track_queue_menu(g_queue_list, click->iItem, screen);
                    return 0;
                }
                if (hdr->code == NM_DBLCLK) {
                    NMLISTVIEW *click = (NMLISTVIEW *)lParam;
                    if (click->iItem >= 0) play_queue_row(click->iItem);
                    return 0;
                }
                if (hdr->code == LVN_ITEMCHANGED) {
                    NMLISTVIEW *changed = (NMLISTVIEW *)lParam;
                    if (changed->iItem >= 0) {
                        RECT bounds;
                        if (ListView_GetItemRect(g_queue_list, changed->iItem,
                                                 &bounds, LVIR_BOUNDS))
                            InvalidateRect(g_queue_list, &bounds, FALSE);
                    }
                    return 0;
                }
                if (hdr->code == NM_CUSTOMDRAW)
                    return list_custom_draw((NMLVCUSTOMDRAW *)lParam);
            }
            return 0;
        }

        case WM_MEASUREITEM: {
            MEASUREITEMSTRUCT *mis = (MEASUREITEMSTRUCT *)lParam;
            if (mis->CtlID == ID_PLAYLIST_LIST) { mis->itemHeight = S(46); return TRUE; }
            if (mis->CtlID == ID_OUTPUT || mis->CtlID == ID_THEME_SELECT) {
                mis->itemHeight = S(30);
                return TRUE;
            }
            break;
        }

        case WM_DRAWITEM: {
            DRAWITEMSTRUCT *dis = (DRAWITEMSTRUCT *)lParam;
            if (dis && (dis->CtlID == ID_PLAYLIST_LIST || dis->CtlID == ID_OUTPUT ||
                        dis->CtlID == ID_THEME_SELECT)) {
                paint_owner_draw_item(dis);
                return TRUE;
            }
            break;
        }

        case WM_CTLCOLORLISTBOX: {
            HDC dc = (HDC)wParam;
            HWND control = (HWND)lParam;
            SetBkMode(dc, TRANSPARENT);
            if (control == g_playlist_list) {
                SetBkColor(dc, C_SIDEBAR);
                SetTextColor(dc, C_TEXT_DIM);
            } else {
                SetBkColor(dc, C_SURFACE);
                SetTextColor(dc, C_TEXT);
            }
            return (LRESULT)(control == g_playlist_list ? g_sidebar_brush : g_search_brush);
        }

        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT: {
            HDC dc = (HDC)wParam;
            HWND control = (HWND)lParam;
            if (control == g_discord_app_id_edit || control == g_theme_name_edit) {
                SetBkMode(dc, OPAQUE);
                SetBkColor(dc, C_SURFACE);
                SetTextColor(dc, C_TEXT);
                return (LRESULT)g_search_brush;
            }
            break;
        }

        case WM_KEYDOWN:
            if (wParam == VK_DELETE && GetFocus() != g_search && GetFocus() != g_url_edit &&
                GetFocus() != g_discord_app_id_edit && GetFocus() != g_queue_list) {
                if (g_page == PAGE_PLAYLIST) remove_selected_from_active_playlist();
                else if (g_page == PAGE_LIBRARY && !g_queue_view) delete_selected_media();
                update_button_enabled_state();
                return 0;
            }
            if ((GetKeyState(VK_CONTROL) & 0x8000) && wParam == 'O') {
                open_library_folder();
                return 0;
            }
            if ((GetKeyState(VK_CONTROL) & 0x8000) && wParam == 'I') {
                import_media_files();
                update_button_enabled_state();
                return 0;
            }
            if (wParam == VK_F5) {
                refresh_library();
                update_button_enabled_state();
                return 0;
            }
            if ((GetKeyState(VK_CONTROL) & 0x8000) && wParam == 'F') {
                set_page(PAGE_LIBRARY);
                SetFocus(g_search);
                SendMessageW(g_search, EM_SETSEL, 0, -1);
                return 0;
            }
            if ((GetKeyState(VK_CONTROL) & 0x8000) && wParam == 'D') {
                set_page(PAGE_DOWNLOADS);
                SetFocus(g_url_edit);
                SendMessageW(g_url_edit, EM_SETSEL, 0, -1);
                return 0;
            }
            if ((GetKeyState(VK_CONTROL) & 0x8000) && wParam == '1') { set_page(PAGE_LIBRARY); return 0; }
            if ((GetKeyState(VK_CONTROL) & 0x8000) && wParam == '2') { set_page(PAGE_DOWNLOADS); return 0; }
            if ((GetKeyState(VK_CONTROL) & 0x8000) && wParam == '3') { set_page(PAGE_SETTINGS); return 0; }
            if (wParam == VK_SPACE && GetFocus() != g_search && GetFocus() != g_url_edit &&
                GetFocus() != g_discord_app_id_edit) {
                pause_resume();
                update_button_enabled_state();
                return 0;
            }
            break;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            CGapiPaint frame;
            if (cgapi_paint_begin(&frame, hwnd)) {
                paint_main(hwnd, cgapi_paint_dc(&frame));
                cgapi_paint_end(&frame);
            }
            return 0;
        }

        case WM_GETMINMAXINFO: {
            MINMAXINFO *mmi = (MINMAXINFO *)lParam;
            if (g_micro_mode) {
                mmi->ptMinTrackSize.x = S(520);
                mmi->ptMinTrackSize.y = S(150);
            } else {
                mmi->ptMinTrackSize.x = g_compact_mode ? S(420) : S(1020);
                mmi->ptMinTrackSize.y = g_compact_mode ? S(118) : S(700);
            }
            return 0;
        }

        case WM_CLOSE:
            if (g_standalone_role == STANDALONE_NONE &&
                g_background_listening_enabled && !g_force_exit_requested &&
                !g_storage_migration_requested) {
                if (g_compact_mode) leave_compact_mode();
                if (!show_background_tray_icon()) {
                    MessageBoxW(hwnd,
                        L"Windows could not add Charter to the notification area, so the app was not hidden.",
                        APP_TITLE, MB_OK | MB_ICONWARNING);
                    return 0;
                }
                g_background_hidden = TRUE;
                ShowWindow(hwnd, SW_HIDE);
                if (g_player_preferences_dirty) save_player_preferences();
                return 0;
            }
            remove_background_tray_icon();
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            if (g_streamer_source) DestroyWindow(g_streamer_source);
            stop_camera_output();
            if (g_streamer_image_path[0] && (g_streamer_enabled || g_streamer_image_dirty))
                write_streamer_image(FALSE);
            sync_stop_for_exit();
            stop_priority_media_keys();
            remove_background_tray_icon();
            KillTimer(hwnd, 1);
            KillTimer(hwnd, 3);
            theme_stop_watching();
            if (g_player_preferences_dirty) save_player_preferences();
            InterlockedIncrement(&g_library_load_generation);
            discord_disconnect(TRUE);
            stop_playback();
            if (g_video_window) {
                DestroyWindow(g_video_window);
                g_video_window = NULL;
            }
            free_audio_outputs();
            free_playlist_tracks();
            shutdown_download_jobs();
            shutdown_match_search();
            if (g_tools_thread) { CloseHandle(g_tools_thread); g_tools_thread = NULL; }
            free_tracks();
            free_media_details_cache();
            free_media_flags();
            reset_playback_queue(TRUE);
            free(g_queue_view_entries);
            g_queue_view_entries = NULL;
            g_queue_view_entry_count = 0;
            if (g_track_images) {
                ListView_SetImageList(g_list, NULL, LVSIL_SMALL);
                ListView_SetImageList(g_queue_list, NULL, LVSIL_SMALL);
                ImageList_Destroy(g_track_images);
                g_track_images = NULL;
            }
            for (int i = 0; i < g_playlist_count; ++i) {
                free_playlist_blacklist(&g_playlists[i]);
                if (g_playlists[i].artwork) {
                    DeleteObject(g_playlists[i].artwork);
                    g_playlists[i].artwork = NULL;
                }
            }
            PostQuitMessage(0);
            return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
