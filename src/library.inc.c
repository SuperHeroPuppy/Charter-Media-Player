/* Library scanning, flags, playlists, and media deletion. */

static void scan_folder_recursive(const wchar_t *folder) {
    wchar_t pattern[MAX_PATH * 4];
    swprintf(pattern, ARRAY_LEN(pattern), L"%ls\\*", folder);

    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return;

    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;

        wchar_t full[MAX_PATH * 4];
        swprintf(full, ARRAY_LEN(full), L"%ls\\%ls", folder, fd.cFileName);

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            scan_folder_recursive(full);
        } else if (is_media_extension(fd.cFileName)) {
            ULONGLONG size = ((ULONGLONG)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
            ULARGE_INTEGER last_write;
            last_write.LowPart = fd.ftLastWriteTime.dwLowDateTime;
            last_write.HighPart = fd.ftLastWriteTime.dwHighDateTime;
            add_track(full, size, last_write.QuadPart);
        }
    } while (FindNextFileW(h, &fd));

    FindClose(h);
}

static BOOL contains_ci(const wchar_t *haystack, const wchar_t *needle) {
    if (!needle || !*needle) return TRUE;
    if (!haystack) return FALSE;

    size_t nlen = wcslen(needle);
    for (const wchar_t *p = haystack; *p; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] && towlower(p[i]) == towlower(needle[i])) ++i;
        if (i == nlen) return TRUE;
    }
    return FALSE;
}

static void update_list_columns(void) {
    if (!g_list) return;
    RECT rc;
    GetClientRect(g_list, &rc);
    int width = rc.right - rc.left;
    if (width <= 0) return;

    int actions_min = S(g_page == PAGE_PLAYLIST ? 214 : 254);
    int icon_w = g_list_columns_user_resized ? ListView_GetColumnWidth(g_list, 0) : S(104);
    int artist_w = g_list_columns_user_resized ? ListView_GetColumnWidth(g_list, 2)
                                             : max(S(130), width * 24 / 100);
    int title_w = g_list_columns_user_resized ? ListView_GetColumnWidth(g_list, 1)
                                            : width - icon_w - artist_w - actions_min;
    icon_w = max(S(72), icon_w);
    artist_w = max(S(110), artist_w);
    title_w = max(S(140), title_w);
    int excess = icon_w + title_w + artist_w + actions_min - width;
    if (excess > 0) {
        int *columns[3] = { &icon_w, &title_w, &artist_w };
        int minimums[3] = { S(72), S(140), S(110) };
        int active = g_list_columns_user_resized ? g_list_last_resized_column : 0;
        int shrink_order[3] = { 1, 2, 0 };
        if (active == 1) {
            shrink_order[0] = 2; shrink_order[1] = 0; shrink_order[2] = 1;
        } else if (active == 2) {
            shrink_order[0] = 1; shrink_order[1] = 0; shrink_order[2] = 2;
        }
        for (int i = 0; i < 3 && excess > 0; ++i) {
            int column = shrink_order[i];
            int shrink = min(excess, *columns[column] - minimums[column]);
            *columns[column] -= shrink;
            excess -= shrink;
        }
    }
    int spare = width - actions_min - icon_w - title_w - artist_w;
    if (spare > 0) {
        if (g_list_columns_user_resized && g_list_last_resized_column == 1)
            artist_w += spare;
        else title_w += spare;
    }
    int actions_w = max(actions_min, width - icon_w - title_w - artist_w);
    int sizes[4] = { icon_w, title_w, artist_w, actions_w };
    g_list_columns_adjusting = TRUE;
    for (int i = 0; i < 4; ++i)
        if (ListView_GetColumnWidth(g_list, i) != sizes[i])
            ListView_SetColumnWidth(g_list, i, sizes[i]);
    g_list_columns_adjusting = FALSE;
}

static void free_playlist_tracks(void) {
    for (size_t i = 0; i < g_playlist_track_count; ++i) free(g_playlist_tracks[i]);
    free(g_playlist_tracks);
    g_playlist_tracks = NULL;
    g_playlist_track_count = 0;
}

static void free_playlist_blacklist(PlaylistInfo *playlist) {
    if (!playlist) return;
    for (size_t i = 0; i < playlist->blacklist_count; ++i)
        free(playlist->blacklisted_paths[i]);
    free(playlist->blacklisted_paths);
    playlist->blacklisted_paths = NULL;
    playlist->blacklist_count = 0;
}

static BOOL playlist_path_is_blacklisted(const PlaylistInfo *playlist,
                                         const wchar_t *path) {
    if (!playlist || !path) return FALSE;
    for (size_t i = 0; i < playlist->blacklist_count; ++i)
        if (playlist->blacklisted_paths[i] &&
            _wcsicmp(playlist->blacklisted_paths[i], path) == 0)
            return TRUE;
    return FALSE;
}

static BOOL current_context_path_is_blacklisted(const wchar_t *path) {
    if (!path) return FALSE;
    if (g_page == PAGE_PLAYLIST && g_active_playlist >= 0 &&
        g_active_playlist < g_playlist_count)
        return playlist_path_is_blacklisted(&g_playlists[g_active_playlist], path);
    MediaFlagEntry *flags = find_media_flag(path);
    return flags ? flags->blacklisted : FALSE;
}

static BOOL playlist_contains_path(const wchar_t *path) {
    if (!path) return FALSE;
    for (size_t i = 0; i < g_playlist_track_count; ++i) {
        if (_wcsicmp(g_playlist_tracks[i], path) == 0) return TRUE;
    }
    return FALSE;
}

static BOOL write_playlist_file(const PlaylistInfo *pl, wchar_t **items, size_t count) {
    if (!pl || !pl->path[0]) return FALSE;
    HANDLE h = CreateFileW(pl->path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    DWORD written = 0;
    const WORD bom = 0xFEFF;
    WriteFile(h, &bom, sizeof(bom), &written, NULL);

    wchar_t header[1024];
    swprintf(header, ARRAY_LEN(header),
             L"#CHARTERPLAYLIST\r\n#NAME=%ls\r\n#ICON=%ls\r\n",
             pl->name, pl->icon_path);
    if (!WriteFile(h, header, (DWORD)(wcslen(header) * sizeof(wchar_t)), &written, NULL)) {
        CloseHandle(h);
        return FALSE;
    }

    for (size_t i = 0; i < pl->blacklist_count; ++i) {
        if (!pl->blacklisted_paths[i] || !pl->blacklisted_paths[i][0]) continue;
        wchar_t line[MAX_PATH * 4 + 32];
        swprintf(line, ARRAY_LEN(line), L"#BLACKLIST=%ls\r\n",
                 pl->blacklisted_paths[i]);
        if (!WriteFile(h, line, (DWORD)(wcslen(line) * sizeof(wchar_t)),
                       &written, NULL)) {
            CloseHandle(h);
            return FALSE;
        }
    }

    for (size_t i = 0; i < count; ++i) {
        if (!items[i] || !items[i][0]) continue;
        DWORD bytes = (DWORD)(wcslen(items[i]) * sizeof(wchar_t));
        if (!WriteFile(h, items[i], bytes, &written, NULL)) {
            CloseHandle(h);
            return FALSE;
        }
        const wchar_t eol[] = L"\r\n";
        if (!WriteFile(h, eol, (DWORD)(2 * sizeof(wchar_t)), &written, NULL)) {
            CloseHandle(h);
            return FALSE;
        }
    }
    CloseHandle(h);
    return TRUE;
}

static wchar_t *read_utf16_file(const wchar_t *path, size_t *out_chars) {
    if (out_chars) *out_chars = 0;
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    LARGE_INTEGER size;
    if (!GetFileSizeEx(h, &size) || size.QuadPart <= 0 || size.QuadPart > 16 * 1024 * 1024) {
        CloseHandle(h);
        return NULL;
    }
    DWORD bytes = (DWORD)size.QuadPart;
    BYTE *raw = (BYTE *)calloc(1, bytes + sizeof(wchar_t) * 2);
    if (!raw) { CloseHandle(h); return NULL; }
    DWORD got = 0;
    BOOL ok = ReadFile(h, raw, bytes, &got, NULL);
    CloseHandle(h);
    if (!ok) { free(raw); return NULL; }
    raw[got] = 0;
    raw[got + 1] = 0;
    wchar_t *text = (wchar_t *)raw;
    size_t chars = got / sizeof(wchar_t);
    if (chars && text[0] == 0xFEFF) {
        memmove(text, text + 1, chars * sizeof(wchar_t));
        --chars;
    }
    if (out_chars) *out_chars = chars;
    return text;
}

static void save_library_order(void) {
    if (!g_library_order_path[0]) return;
    HANDLE file = CreateFileW(g_library_order_path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return;
    wchar_t buffer[8192];
    size_t used = 0;
    buffer[used++] = 0xFEFF;
    DWORD written = 0;
    for (size_t i = 0; i < g_track_count; ++i) {
        size_t length = wcslen(g_tracks[i].path);
        if (used + length + 2 > ARRAY_LEN(buffer)) {
            DWORD bytes = (DWORD)(used * sizeof(wchar_t));
            if (!WriteFile(file, buffer, bytes, &written, NULL) || written != bytes) {
                CloseHandle(file);
                return;
            }
            used = 0;
        }
        if (length + 2 > ARRAY_LEN(buffer)) {
            DWORD bytes = (DWORD)(length * sizeof(wchar_t));
            if (!WriteFile(file, g_tracks[i].path, bytes, &written, NULL) ||
                written != bytes) { CloseHandle(file); return; }
            buffer[used++] = L'\r';
            buffer[used++] = L'\n';
            continue;
        }
        wmemcpy(buffer + used, g_tracks[i].path, length);
        used += length;
        buffer[used++] = L'\r';
        buffer[used++] = L'\n';
    }
    if (used) WriteFile(file, buffer, (DWORD)(used * sizeof(wchar_t)), &written, NULL);
    CloseHandle(file);
}

static void apply_library_order(void) {
    if (g_track_count < 2 || !g_library_order_path[0]) return;
    size_t chars = 0;
    wchar_t *text = read_utf16_file(g_library_order_path, &chars);
    if (!text) return;
    Track *ordered = (Track *)calloc(g_track_count, sizeof(Track));
    BOOL *used = (BOOL *)calloc(g_track_count, sizeof(BOOL));
    if (!ordered || !used) { free(ordered); free(used); free(text); return; }
    size_t out = 0, start = 0;
    for (size_t i = 0; i <= chars; ++i) {
        if (i == chars || text[i] == L'\r' || text[i] == L'\n' || text[i] == L'\0') {
            text[i] = L'\0';
            wchar_t *path = text + start;
            if (path[0]) {
                for (size_t t = 0; t < g_track_count; ++t) {
                    if (!used[t] && _wcsicmp(g_tracks[t].path, path) == 0) {
                        ordered[out++] = g_tracks[t]; used[t] = TRUE; break;
                    }
                }
            }
            while (i + 1 < chars && (text[i + 1] == L'\r' || text[i + 1] == L'\n')) ++i;
            start = i + 1;
        }
    }
    for (size_t i = 0; i < g_track_count; ++i) if (!used[i]) ordered[out++] = g_tracks[i];
    memcpy(g_tracks, ordered, g_track_count * sizeof(Track));
    free(ordered); free(used); free(text);
}

static BOOL discord_app_id_valid(const wchar_t *value) {
    if (!value) return FALSE;
    size_t len = wcslen(value);
    if (len < 15 || len > 24) return FALSE;
    for (size_t i = 0; i < len; ++i) {
        if (!iswdigit(value[i])) return FALSE;
    }
    return TRUE;
}

static void mark_player_preferences_dirty(void) {
    g_player_preferences_dirty = TRUE;
    g_player_preferences_changed_at = GetTickCount64();
}

static BOOL save_player_preferences(void) {
    if (!g_player_config_path[0]) return FALSE;
    HANDLE file = CreateFileW(g_player_config_path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return FALSE;

    wchar_t text[896];
    swprintf(text, ARRAY_LEN(text),
             L"volume=%d\r\noutput=%ls\r\nloop=%d\r\nshuffle_mode=%d\r\n"
             L"background_listening=%d\r\ncompact_minimize=%d\r\npinned_background_player=%d\r\n"
             L"priority_media_keys=%d\r\nstreamer_source=%d\r\n",
             max(0, min(100, g_volume_percent)),
             g_audio_output_preference[0]
                 ? g_audio_output_preference : L"System default",
             g_loop_enabled ? 1 : 0,
             (int)g_shuffle_mode,
             g_background_listening_enabled ? 1 : 0,
             g_compact_background_enabled ? 1 : 0,
             g_pinned_background_enabled ? 1 : 0,
             g_priority_media_keys_enabled ? 1 : 0,
             g_streamer_enabled ? 1 : 0);
    const WORD bom = 0xFEFF;
    DWORD written = 0;
    BOOL ok = WriteFile(file, &bom, sizeof(bom), &written, NULL) &&
              written == sizeof(bom);
    DWORD text_bytes = (DWORD)(wcslen(text) * sizeof(wchar_t));
    ok = ok && WriteFile(file, text, text_bytes, &written, NULL) &&
         written == text_bytes;
    CloseHandle(file);
    if (ok) g_player_preferences_dirty = FALSE;
    return ok;
}

static void load_player_preferences(void) {
    g_volume_percent = 78;
    wcscpy(g_audio_output_preference, L"System default");
    g_loop_enabled = FALSE;
    g_shuffle_mode = SHUFFLE_OFF;
    g_background_listening_enabled = FALSE;
    g_compact_background_enabled = FALSE;
    g_pinned_background_enabled = FALSE;
    g_priority_media_keys_enabled = FALSE;
    g_streamer_enabled = FALSE;

    size_t chars = 0;
    wchar_t *text = read_utf16_file(g_player_config_path, &chars);
    if (text) {
        size_t start = 0;
        for (size_t i = 0; i <= chars; ++i) {
            if (i == chars || text[i] == L'\r' || text[i] == L'\n' ||
                text[i] == L'\0') {
                text[i] = L'\0';
                wchar_t *line = text + start;
                if (_wcsnicmp(line, L"volume=", 7) == 0) {
                    wchar_t *end = NULL;
                    long value = wcstol(line + 7, &end, 10);
                    if (end != line + 7 && value >= 0 && value <= 100)
                        g_volume_percent = (int)value;
                } else if (_wcsnicmp(line, L"output=", 7) == 0 && line[7]) {
                    wcsncpy(g_audio_output_preference, line + 7,
                            ARRAY_LEN(g_audio_output_preference) - 1);
                    g_audio_output_preference[
                        ARRAY_LEN(g_audio_output_preference) - 1] = L'\0';
                } else if (_wcsnicmp(line, L"loop=", 5) == 0) {
                    g_loop_enabled = wcstol(line + 5, NULL, 10) != 0;
                } else if (_wcsnicmp(line, L"shuffle_mode=", 13) == 0) {
                    long mode = wcstol(line + 13, NULL, 10);
                    if (mode >= SHUFFLE_OFF && mode <= SHUFFLE_SMART)
                        g_shuffle_mode = (enum ShuffleMode)mode;
                } else if (_wcsnicmp(line, L"shuffle=", 8) == 0) {
                    g_shuffle_mode = wcstol(line + 8, NULL, 10)
                        ? SHUFFLE_STANDARD : SHUFFLE_OFF;
                } else if (_wcsnicmp(line, L"background_listening=", 21) == 0) {
                    g_background_listening_enabled =
                        wcstol(line + 21, NULL, 10) != 0;
                } else if (_wcsnicmp(line, L"compact_minimize=", 17) == 0) {
                    g_compact_background_enabled =
                        wcstol(line + 17, NULL, 10) != 0;
                } else if (_wcsnicmp(line, L"pinned_background_player=", 25) == 0) {
                    g_pinned_background_enabled =
                        wcstol(line + 25, NULL, 10) != 0;
                } else if (_wcsnicmp(line, L"priority_media_keys=", 20) == 0) {
                    g_priority_media_keys_enabled =
                        wcstol(line + 20, NULL, 10) != 0;
                } else if (_wcsnicmp(line, L"streamer_source=", 16) == 0) {
                    g_streamer_enabled = wcstol(line + 16, NULL, 10) != 0;
                }
                while (i + 1 < chars &&
                       (text[i + 1] == L'\r' || text[i + 1] == L'\n'))
                    ++i;
                start = i + 1;
            }
        }
        free(text);
    }
    if (!g_compact_background_enabled) g_pinned_background_enabled = FALSE;
    g_player_preferences_dirty = FALSE;
    g_player_preferences_changed_at = 0;
}

static void update_discord_toggle_label(void) {
    if (g_discord_toggle) {
        cgapi_set_text(g_discord_toggle,
                       g_discord_enabled ? L"Discord presence: On" : L"Discord presence: Off");
        InvalidateRect(g_discord_toggle, NULL, FALSE);
    }
    if (g_discord_privacy) {
        cgapi_set_text(g_discord_privacy,
                       g_discord_hide_blacklisted ? L"Privacy: On" : L"Privacy: Off");
        InvalidateRect(g_discord_privacy, NULL, FALSE);
    }
}

static void update_discord_mode_ui(void) {
    if (g_discord_mode) {
        SetWindowTextW(g_discord_mode, g_discord_use_provided ? L"Provided ID" : L"Custom ID");
        InvalidateRect(g_discord_mode, NULL, FALSE);
    }
    if (g_discord_app_id_edit) {
        SetWindowTextW(g_discord_app_id_edit,
                       g_discord_use_provided ? L"" : g_discord_custom_app_id);
        EnableWindow(g_discord_app_id_edit, TRUE);
        SendMessageW(g_discord_app_id_edit, EM_SETREADONLY, g_discord_use_provided, 0);
        ShowWindow(g_discord_app_id_edit, g_discord_use_provided ? SW_HIDE : SW_SHOW);
    }
    if (g_main) layout_ui(g_main);
}

static void discord_set_status(const wchar_t *status) {
    wcsncpy(g_discord_status, status ? status : L"", ARRAY_LEN(g_discord_status) - 1);
    g_discord_status[ARRAY_LEN(g_discord_status) - 1] = L'\0';
    if (g_main && g_page == PAGE_SETTINGS) InvalidateRect(g_main, NULL, FALSE);
}

static void discord_mark_dirty(void) {
    ++g_discord_revision;
    g_discord_changed_at = GetTickCount64();
    InterlockedExchange(&g_discord_dirty, 1);
}

static BOOL save_discord_config(void) {
    if (!g_discord_config_path[0]) return FALSE;
    HANDLE file = CreateFileW(g_discord_config_path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return FALSE;

    wchar_t text[512];
    swprintf(text, ARRAY_LEN(text),
             L"enabled=%d\r\nmode=%ls\r\napplication_id=%ls\r\ncustom_id=%ls\r\nhide_blacklisted=%d\r\n",
             g_discord_enabled ? 1 : 0,
             g_discord_use_provided ? L"provided" : L"custom",
             g_discord_app_id, g_discord_custom_app_id,
             g_discord_hide_blacklisted ? 1 : 0);
    const WORD bom = 0xFEFF;
    DWORD written = 0;
    BOOL ok = WriteFile(file, &bom, sizeof(bom), &written, NULL) &&
              WriteFile(file, text, (DWORD)(wcslen(text) * sizeof(wchar_t)), &written, NULL);
    CloseHandle(file);
    return ok;
}

static void load_discord_config(void) {
    g_discord_enabled = FALSE;
    g_discord_hide_blacklisted = FALSE;
    g_discord_use_provided = TRUE;
    wcscpy(g_discord_app_id, DISCORD_PROVIDED_APP_ID);
    g_discord_custom_app_id[0] = L'\0';
    BOOL explicit_mode = FALSE;
    size_t chars = 0;
    wchar_t *text = read_utf16_file(g_discord_config_path, &chars);
    if (text) {
        size_t start = 0;
        for (size_t i = 0; i <= chars; ++i) {
            if (i == chars || text[i] == L'\r' || text[i] == L'\n' || text[i] == L'\0') {
                text[i] = L'\0';
                wchar_t *line = text + start;
                if (_wcsnicmp(line, L"enabled=", 8) == 0)
                    g_discord_enabled = wcstol(line + 8, NULL, 10) != 0;
                else if (_wcsnicmp(line, L"hide_blacklisted=", 17) == 0)
                    g_discord_hide_blacklisted = wcstol(line + 17, NULL, 10) != 0;
                else if (_wcsnicmp(line, L"mode=", 5) == 0) {
                    explicit_mode = TRUE;
                    g_discord_use_provided = _wcsicmp(line + 5, L"custom") != 0;
                }
                else if (_wcsnicmp(line, L"application_id=", 15) == 0) {
                    wcsncpy(g_discord_app_id, line + 15, ARRAY_LEN(g_discord_app_id) - 1);
                    g_discord_app_id[ARRAY_LEN(g_discord_app_id) - 1] = L'\0';
                } else if (_wcsnicmp(line, L"custom_id=", 10) == 0) {
                    wcsncpy(g_discord_custom_app_id, line + 10,
                            ARRAY_LEN(g_discord_custom_app_id) - 1);
                    g_discord_custom_app_id[ARRAY_LEN(g_discord_custom_app_id) - 1] = L'\0';
                }
                while (i + 1 < chars && (text[i + 1] == L'\r' || text[i + 1] == L'\n')) ++i;
                start = i + 1;
            }
        }
        free(text);
    }

    if (!explicit_mode && g_discord_app_id[0] &&
        wcscmp(g_discord_app_id, DISCORD_PROVIDED_APP_ID) != 0) {
        g_discord_use_provided = FALSE;
        wcsncpy(g_discord_custom_app_id, g_discord_app_id,
                ARRAY_LEN(g_discord_custom_app_id) - 1);
    }
    if (g_discord_use_provided) wcscpy(g_discord_app_id, DISCORD_PROVIDED_APP_ID);
    else wcsncpy(g_discord_app_id, g_discord_custom_app_id, ARRAY_LEN(g_discord_app_id) - 1);
    g_discord_app_id[ARRAY_LEN(g_discord_app_id) - 1] = L'\0';
    update_discord_mode_ui();
    update_discord_toggle_label();
    if (!g_discord_enabled) discord_set_status(L"Disabled");
    else if (!discord_app_id_valid(g_discord_app_id))
        discord_set_status(L"Enter a valid numeric Discord Application ID.");
    else {
        discord_set_status(L"Waiting for the Discord desktop app...");
        discord_mark_dirty();
    }
}

static void free_media_flags(void) {
    for (size_t i = 0; i < g_media_flag_count; ++i) free(g_media_flags[i].path);
    free(g_media_flags);
    g_media_flags = NULL;
    g_media_flag_count = 0;
}

static void load_media_flags(void) {
    free_media_flags();
    if (!g_media_flags_path[0]) return;
    size_t chars = 0;
    wchar_t *text = read_utf16_file(g_media_flags_path, &chars);
    if (!text) return;
    size_t start = 0;
    for (size_t i = 0; i <= chars; ++i) {
        if (i == chars || text[i] == L'\r' || text[i] == L'\n' || text[i] == L'\0') {
            text[i] = L'\0';
            wchar_t *line = text + start;
            wchar_t *tab = wcschr(line, L'\t');
            if (line[0] && tab && tab[1]) {
                *tab = L'\0';
                MediaFlagEntry *entry = ensure_media_flag(tab + 1);
                if (entry) {
                    for (wchar_t *flag = line; *flag; ++flag) {
                        if (*flag == L'S' || *flag == L'B') entry->starred = TRUE;
                        if (*flag == L'H' || *flag == L'B') entry->liked = TRUE;
                        if (*flag == L'X') entry->blacklisted = TRUE;
                    }
                }
            }
            while (i + 1 < chars && (text[i + 1] == L'\r' || text[i + 1] == L'\n')) ++i;
            start = i + 1;
        }
    }
    free(text);
}

static BOOL save_media_flags(void) {
    if (!g_media_flags_path[0]) return FALSE;
    HANDLE h = CreateFileW(g_media_flags_path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    DWORD written = 0;
    const WORD bom = 0xFEFF;
    BOOL ok = WriteFile(h, &bom, sizeof(bom), &written, NULL);
    for (size_t i = 0; ok && i < g_media_flag_count; ++i) {
        MediaFlagEntry *entry = &g_media_flags[i];
        if (!entry->path || (!entry->starred && !entry->liked && !entry->blacklisted))
            continue;
        wchar_t flags[4];
        size_t flag_count = 0;
        if (entry->starred) flags[flag_count++] = L'S';
        if (entry->liked) flags[flag_count++] = L'H';
        if (entry->blacklisted) flags[flag_count++] = L'X';
        flags[flag_count] = L'\0';
        wchar_t line[MAX_PATH * 4 + 12];
        swprintf(line, ARRAY_LEN(line), L"%ls\t%ls\r\n", flags, entry->path);
        ok = WriteFile(h, line, (DWORD)(wcslen(line) * sizeof(wchar_t)), &written, NULL);
    }
    CloseHandle(h);
    return ok;
}

static BOOL ensure_liked_playlist_file(void) {
    if (!g_playlists_root[0]) return FALSE;
    wchar_t path[MAX_PATH * 4];
    swprintf(path, ARRAY_LEN(path), L"%ls\\Liked.cmbpl", g_playlists_root);
    if (file_exists(path)) return TRUE;
    PlaylistInfo liked;
    ZeroMemory(&liked, sizeof(liked));
    wcscpy(liked.name, L"Liked");
    wcsncpy(liked.path, path, ARRAY_LEN(liked.path) - 1);
    liked.is_builtin = TRUE;
    return write_playlist_file(&liked, NULL, 0);
}

static BOOL sync_liked_playlist(void) {
    PlaylistInfo *liked = NULL;
    for (int i = 0; i < g_playlist_count; ++i) {
        if (g_playlists[i].is_builtin) { liked = &g_playlists[i]; break; }
    }
    if (!liked) return FALSE;
    wchar_t **items = NULL;
    size_t count = 0;
    for (size_t i = 0; i < g_media_flag_count; ++i) {
        if (!g_media_flags[i].liked || !g_media_flags[i].path || !file_exists(g_media_flags[i].path)) continue;
        wchar_t **next = (wchar_t **)realloc(items, (count + 1) * sizeof(wchar_t *));
        if (!next) break;
        items = next;
        items[count++] = g_media_flags[i].path;
    }
    BOOL ok = write_playlist_file(liked, items, count);
    free(items);
    return ok;
}

static void load_active_playlist(void) {
    free_playlist_tracks();
    if (g_active_playlist < 0 || g_active_playlist >= g_playlist_count) return;

    size_t wchar_count = 0;
    wchar_t *text = read_utf16_file(g_playlists[g_active_playlist].path, &wchar_count);
    if (!text) return;

    size_t start = 0;
    for (size_t i = 0; i <= wchar_count; ++i) {
        if (i == wchar_count || text[i] == L'\r' || text[i] == L'\n' || text[i] == L'\0') {
            text[i] = L'\0';
            wchar_t *line = text + start;
            if (*line && line[0] != L'#') {
                wchar_t **tmp = (wchar_t **)realloc(g_playlist_tracks,
                                    (g_playlist_track_count + 1) * sizeof(wchar_t *));
                if (tmp) {
                    g_playlist_tracks = tmp;
                    g_playlist_tracks[g_playlist_track_count] = dup_wstr(line);
                    if (g_playlist_tracks[g_playlist_track_count]) ++g_playlist_track_count;
                }
            }
            while (i + 1 < wchar_count && (text[i + 1] == L'\r' || text[i + 1] == L'\n')) ++i;
            start = i + 1;
        }
    }
    free(text);
}

static void read_playlist_metadata(PlaylistInfo *pl) {
    if (!pl) return;
    free_playlist_blacklist(pl);
    size_t chars = 0;
    wchar_t *text = read_utf16_file(pl->path, &chars);
    if (!text) return;
    size_t start = 0;
    for (size_t i = 0; i <= chars; ++i) {
        if (i == chars || text[i] == L'\r' || text[i] == L'\n' || text[i] == L'\0') {
            text[i] = L'\0';
            wchar_t *line = text + start;
            if (_wcsnicmp(line, L"#NAME=", 6) == 0 && line[6]) {
                wcsncpy(pl->name, line + 6, ARRAY_LEN(pl->name) - 1);
                pl->name[ARRAY_LEN(pl->name) - 1] = L'\0';
            } else if (_wcsnicmp(line, L"#ICON=", 6) == 0 && line[6]) {
                wcsncpy(pl->icon_path, line + 6, ARRAY_LEN(pl->icon_path) - 1);
                pl->icon_path[ARRAY_LEN(pl->icon_path) - 1] = L'\0';
            } else if (_wcsnicmp(line, L"#BLACKLIST=", 11) == 0 && line[11]) {
                wchar_t **next = (wchar_t **)realloc(
                    pl->blacklisted_paths,
                    (pl->blacklist_count + 1) * sizeof(wchar_t *));
                if (next) {
                    pl->blacklisted_paths = next;
                    pl->blacklisted_paths[pl->blacklist_count] = dup_wstr(line + 11);
                    if (pl->blacklisted_paths[pl->blacklist_count])
                        ++pl->blacklist_count;
                }
            }
            while (i + 1 < chars && (text[i + 1] == L'\r' || text[i + 1] == L'\n')) ++i;
            start = i + 1;
        }
    }
    free(text);
    if (pl->icon_path[0] && file_exists(pl->icon_path)) {
        pl->artwork = prepare_thumbnail_for_dark_ui(
            shell_thumbnail_for_path(pl->icon_path, S(36)));
    }
}

static int compare_playlists(const void *a, const void *b) {
    const PlaylistInfo *pa = (const PlaylistInfo *)a;
    const PlaylistInfo *pb = (const PlaylistInfo *)b;
    if (pa->is_builtin != pb->is_builtin) return pa->is_builtin ? -1 : 1;
    return _wcsicmp(pa->name, pb->name);
}

static void reload_playlists(void) {
    wchar_t active_path[MAX_PATH * 4] = L"";
    if (g_active_playlist >= 0 && g_active_playlist < g_playlist_count)
        wcsncpy(active_path, g_playlists[g_active_playlist].path, ARRAY_LEN(active_path) - 1);
    for (int i = 0; i < g_playlist_count; ++i) {
        if (g_playlists[i].artwork) DeleteObject(g_playlists[i].artwork);
        g_playlists[i].artwork = NULL;
        free_playlist_blacklist(&g_playlists[i]);
    }
    g_playlist_count = 0;
    if (g_playlist_list) SendMessageW(g_playlist_list, LB_RESETCONTENT, 0, 0);
    if (!g_playlists_root[0]) return;

    wchar_t pattern[MAX_PATH * 4];
    swprintf(pattern, ARRAY_LEN(pattern), L"%ls\\*.cmbpl", g_playlists_root);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            if (g_playlist_count >= (int)ARRAY_LEN(g_playlists)) break;
            PlaylistInfo *pl = &g_playlists[g_playlist_count];
            ZeroMemory(pl, sizeof(*pl));
            wcsncpy(pl->name, fd.cFileName, ARRAY_LEN(pl->name) - 1);
            wchar_t *dot = wcsrchr(pl->name, L'.');
            if (dot) *dot = L'\0';
            swprintf(pl->path, ARRAY_LEN(pl->path), L"%ls\\%ls", g_playlists_root, fd.cFileName);
            pl->is_builtin = _wcsicmp(fd.cFileName, L"Liked.cmbpl") == 0;
            read_playlist_metadata(pl);
            ++g_playlist_count;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }

    if (g_playlist_count > 1)
        qsort(g_playlists, g_playlist_count, sizeof(PlaylistInfo), compare_playlists);
    if (g_playlist_list) {
        for (int i = 0; i < g_playlist_count; ++i)
            SendMessageW(g_playlist_list, LB_ADDSTRING, 0, (LPARAM)g_playlists[i].name);
    }

    if (active_path[0]) {
        g_active_playlist = -1;
        for (int i = 0; i < g_playlist_count; ++i) {
            if (_wcsicmp(g_playlists[i].path, active_path) == 0) { g_active_playlist = i; break; }
        }
    }
    if (g_active_playlist >= g_playlist_count) g_active_playlist = g_playlist_count - 1;
    if (g_active_playlist >= 0 && g_playlist_list) {
        SendMessageW(g_playlist_list, LB_SETCURSEL, g_active_playlist, 0);
        load_active_playlist();
    } else {
        free_playlist_tracks();
    }
}

static void sanitize_filename_component(const wchar_t *name, wchar_t *out, size_t out_count) {
    size_t j = 0;
    for (size_t i = 0; name && name[i] && j + 1 < out_count; ++i) {
        wchar_t c = name[i];
        if (wcschr(L"<>:\\/*?\"|", c)) c = L'_';
        out[j++] = c;
    }
    while (j > 0 && (out[j - 1] == L' ' || out[j - 1] == L'.')) --j;
    out[j] = L'\0';
    if (!out[0]) wcsncpy(out, L"Playlist", out_count - 1);
}

static BOOL copy_playlist_icon(const wchar_t *source, wchar_t *dest, size_t dest_count) {
    if (!source || !source[0] || !file_exists(source) || !g_playlist_icons_root[0]) {
        if (dest && dest_count) dest[0] = L'\0';
        return TRUE;
    }
    const wchar_t *ext = wcsrchr(source, L'.');
    if (!ext || wcslen(ext) > 10) ext = L".img";
    ULONGLONG stamp = GetTickCount64();
    swprintf(dest, dest_count, L"%ls\\playlist-%llu%ls", g_playlist_icons_root, stamp, ext);
    return CopyFileW(source, dest, FALSE);
}

static int create_new_playlist_named(const wchar_t *name, const wchar_t *icon_source) {
    if (!g_playlists_root[0] || !name || !name[0]) return -1;
    wchar_t safe[128];
    sanitize_filename_component(name, safe, ARRAY_LEN(safe));

    PlaylistInfo temp;
    ZeroMemory(&temp, sizeof(temp));
    wcsncpy(temp.name, name, ARRAY_LEN(temp.name) - 1);
    if (icon_source && icon_source[0] && !copy_playlist_icon(icon_source, temp.icon_path, ARRAY_LEN(temp.icon_path))) {
        return -1;
    }

    for (int n = 1; n < 1000; ++n) {
        if (n == 1) swprintf(temp.path, ARRAY_LEN(temp.path), L"%ls\\%ls.cmbpl", g_playlists_root, safe);
        else swprintf(temp.path, ARRAY_LEN(temp.path), L"%ls\\%ls (%d).cmbpl", g_playlists_root, safe, n);
        if (GetFileAttributesW(temp.path) == INVALID_FILE_ATTRIBUTES) break;
        temp.path[0] = L'\0';
    }
    if (!temp.path[0] || !write_playlist_file(&temp, NULL, 0)) return -1;

    reload_playlists();
    for (int i = 0; i < g_playlist_count; ++i) {
        if (_wcsicmp(g_playlists[i].path, temp.path) == 0 || _wcsicmp(g_playlists[i].name, name) == 0) {
            g_active_playlist = i;
            if (g_playlist_list) SendMessageW(g_playlist_list, LB_SETCURSEL, i, 0);
            load_active_playlist();
            return i;
        }
    }
    return -1;
}

static BOOL update_playlist_details(int index, const wchar_t *name, const wchar_t *icon_source) {
    if (index < 0 || index >= g_playlist_count || !name || !name[0]) return FALSE;
    PlaylistInfo *pl = &g_playlists[index];
    wcsncpy(pl->name, name, ARRAY_LEN(pl->name) - 1);
    pl->name[ARRAY_LEN(pl->name) - 1] = L'\0';
    if (icon_source && icon_source[0]) {
        wchar_t copied[MAX_PATH * 4] = L"";
        if (!copy_playlist_icon(icon_source, copied, ARRAY_LEN(copied))) return FALSE;
        if (pl->icon_path[0] && _wcsicmp(pl->icon_path, copied) != 0) DeleteFileW(pl->icon_path);
        wcsncpy(pl->icon_path, copied, ARRAY_LEN(pl->icon_path) - 1);
        pl->icon_path[ARRAY_LEN(pl->icon_path) - 1] = L'\0';
    }
    load_active_playlist();
    BOOL ok = write_playlist_file(pl, g_playlist_tracks, g_playlist_track_count);
    reload_playlists();
    return ok;
}

static BOOL delete_active_playlist(void) {
    if (g_active_playlist < 0 || g_active_playlist >= g_playlist_count) return FALSE;
    PlaylistInfo *playlist = &g_playlists[g_active_playlist];
    if (playlist->is_builtin) {
        set_status(L"The built-in Liked playlist cannot be deleted.");
        return FALSE;
    }

    wchar_t prompt[320];
    swprintf(prompt, ARRAY_LEN(prompt),
             L"Delete the playlist \"%ls\"?\n\nThe media files will remain in your Library.",
             playlist->name);
    if (MessageBoxW(g_main, prompt, L"Delete playlist",
                    MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) {
        return FALSE;
    }

    wchar_t playlist_path[MAX_PATH * 4];
    wchar_t icon_path[MAX_PATH * 4];
    wcsncpy(playlist_path, playlist->path, ARRAY_LEN(playlist_path) - 1);
    playlist_path[ARRAY_LEN(playlist_path) - 1] = L'\0';
    wcsncpy(icon_path, playlist->icon_path, ARRAY_LEN(icon_path) - 1);
    icon_path[ARRAY_LEN(icon_path) - 1] = L'\0';
    if (!DeleteFileW(playlist_path)) {
        set_status(L"Charter could not delete that playlist file.");
        return FALSE;
    }
    if (icon_path[0]) DeleteFileW(icon_path);

    g_active_playlist = -1;
    free_playlist_tracks();
    reload_playlists();
    return TRUE;
}

static size_t add_paths_to_playlist(int playlist_index, wchar_t **paths, size_t count) {
    if (playlist_index < 0 || playlist_index >= g_playlist_count || !paths) return 0;
    int previous = g_active_playlist;
    g_active_playlist = playlist_index;
    load_active_playlist();
    size_t added = 0;
    for (size_t i = 0; i < count; ++i) {
        const wchar_t *path = paths[i];
        if (!path || !*path) continue;
        if (!playlist_contains_path(path)) {
            wchar_t *copy = dup_wstr(path);
            wchar_t **next = copy ? (wchar_t **)realloc(g_playlist_tracks,
                (g_playlist_track_count + 1) * sizeof(*next)) : NULL;
            if (!next) { free(copy); break; }
            g_playlist_tracks = next;
            g_playlist_tracks[g_playlist_track_count++] = copy;
        }
        ++added;
    }
    BOOL ok = write_playlist_file(&g_playlists[playlist_index],
                                   g_playlist_tracks, g_playlist_track_count);
    if (ok && g_playlists[playlist_index].is_builtin) {
        /* Liked membership and the heart action share one state, including
           entries added through an older version's playlist menu. */
        for (size_t p = 0; p < g_playlist_track_count; ++p) {
            size_t index = track_index_for_path(g_playlist_tracks[p]);
            if (index != (size_t)-1 && !set_track_liked(index, TRUE)) ok = FALSE;
        }
        if (!save_media_flags()) ok = FALSE;
    }
    if (previous != playlist_index) {
        g_active_playlist = previous;
        load_active_playlist();
    }
    return ok ? added : 0;
}

static BOOL remove_path_from_active_playlist(const wchar_t *path) {
    if (g_active_playlist < 0 || g_active_playlist >= g_playlist_count || !path) return FALSE;
    load_active_playlist();
    size_t out = 0;
    BOOL removed = FALSE;
    for (size_t i = 0; i < g_playlist_track_count; ++i) {
        if (_wcsicmp(g_playlist_tracks[i], path) == 0) {
            free(g_playlist_tracks[i]);
            removed = TRUE;
            continue;
        }
        g_playlist_tracks[out++] = g_playlist_tracks[i];
    }
    g_playlist_track_count = out;
    if (removed)
        set_playlist_path_blacklisted(&g_playlists[g_active_playlist], path, FALSE);
    return write_playlist_file(&g_playlists[g_active_playlist],
                                g_playlist_tracks, g_playlist_track_count);
}

static wchar_t **capture_selected_media_paths(HWND list, size_t *count) {
    *count = 0;
    size_t capacity = list ? (size_t)ListView_GetSelectedCount(list) : 0;
    if (!capacity) return NULL;
    wchar_t **paths = (wchar_t **)calloc(capacity, sizeof(*paths));
    if (!paths) return NULL;
    int row = -1;
    while (*count < capacity && (row = ListView_GetNextItem(list, row, LVNI_SELECTED)) >= 0) {
        LVITEMW item = {0}; item.mask = LVIF_PARAM; item.iItem = row;
        if (!ListView_GetItem(list, &item) || (size_t)item.lParam >= g_track_count) continue;
        const wchar_t *path = g_tracks[(size_t)item.lParam].path;
        if (path_in_array(paths, *count, path, 0)) continue;
        paths[*count] = dup_wstr(path);
        if (!paths[*count]) { clear_path_array(&paths, count); return NULL; }
        ++*count;
    }
    return paths;
}

static void show_add_to_playlist_menu(HWND list) {
    size_t selected_count = 0;
    wchar_t **paths = capture_selected_media_paths(list, &selected_count);
    if (!selected_count) {
        clear_path_array(&paths, &selected_count);
        set_status(L"Select one or more media items first.");
        return;
    }
    if (g_playlist_count == 0 && !show_playlist_editor(-1)) {
        set_status(L"No playlist was created.");
        clear_path_array(&paths, &selected_count);
        return;
    }
    HMENU menu = CreatePopupMenu();
    if (!menu) { clear_path_array(&paths, &selected_count); return; }
    for (int i = 0; i < g_playlist_count; ++i) {
        AppendMenuW(menu, MF_STRING, 5000 + i, g_playlists[i].name);
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, 5999, L"New playlist");
    POINT anchor;
    GetCursorPos(&anchor);
    UINT choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON,
                                 anchor.x, anchor.y + S(4), 0, g_main, NULL);
    DestroyMenu(menu);
    int idx = -1;
    if (choice == 5999) {
        if (show_playlist_editor(-1)) idx = g_active_playlist;
    } else if (choice >= 5000 && choice < 5000 + (UINT)g_playlist_count) {
        idx = (int)choice - 5000;
    }
    if (idx >= 0 && idx < g_playlist_count) {
        size_t added = add_paths_to_playlist(idx, paths, selected_count);
        if (added) {
            wchar_t msg[256];
            swprintf(msg, ARRAY_LEN(msg), L"Added %zu item%ls to %ls.",
                     added, added == 1 ? L"" : L"s", g_playlists[idx].name);
            set_status(msg);
        } else set_status(L"Could not save the selected media to this playlist.");
        populate_list_preserving_position();
    }
    clear_path_array(&paths, &selected_count);
}

static BOOL track_matches_filter(const Track *track, const wchar_t *query) {
    return track && (contains_ci(track->title, query) ||
                     contains_ci(track->artist, query) ||
                     contains_ci(track->extension, query));
}

static void insert_track_list_row(size_t track_index, int *visible) {
    if (!visible || track_index >= g_track_count) return;
    Track *track = &g_tracks[track_index];
    LVITEMW item;
    ZeroMemory(&item, sizeof(item));
    item.mask = LVIF_TEXT | LVIF_PARAM | LVIF_IMAGE;
    item.iItem = *visible;
    item.pszText = L"";
    item.lParam = (LPARAM)track_index;
    item.iImage = track->image_index;
    int row = ListView_InsertItem(g_list, &item);
    if (row < 0) return;
    ListView_SetItemText(g_list, row, 1, track->title);
    ListView_SetItemText(g_list, row, 2, track->artist ? track->artist : L"Unknown artist");
    ListView_SetItemText(g_list, row, 3, L"");
    ++*visible;
}

static void populate_list(void) {
    wchar_t query[512] = L"";
    if (g_search) GetWindowTextW(g_search, query, ARRAY_LEN(query));

    g_list_hover_row = -1;
    g_list_populating = TRUE;
    SendMessageW(g_list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(g_list);

    int visible = 0;
    if (g_page == PAGE_PLAYLIST) {
        for (size_t p = 0; p < g_playlist_track_count; ++p) {
            for (size_t i = 0; i < g_track_count; ++i) {
                if (_wcsicmp(g_playlist_tracks[p], g_tracks[i].path) == 0 &&
                    track_matches_filter(&g_tracks[i], query)) {
                    insert_track_list_row(i, &visible);
                    break;
                }
            }
        }
    } else {
        for (int starred_pass = 1; starred_pass >= 0; --starred_pass) {
            for (size_t i = 0; i < g_track_count; ++i) {
                if (!!g_tracks[i].starred != starred_pass) continue;
                if (track_matches_filter(&g_tracks[i], query)) insert_track_list_row(i, &visible);
            }
        }
    }

    g_visible_count = (size_t)visible;
    SendMessageW(g_list, WM_SETREDRAW, TRUE, 0);
    g_list_populating = FALSE;
    update_button_enabled_state();
    RedrawWindow(g_list, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    if (g_main) {
        RECT rc;
        GetClientRect(g_main, &rc);
        InvalidateRect(g_main, &rc, FALSE);
    }
    if (g_queue_view && g_page == PAGE_LIBRARY) populate_queue_view();
}

static void append_queue_view_path(const wchar_t *path, BOOL manual,
                                   size_t capacity, int *visible) {
    if (!path || !visible || (size_t)*visible >= capacity) return;
    size_t index = track_index_for_path(path);
    if (index == (size_t)-1) return;
    Track *track = &g_tracks[index];
    LVITEMW item = {0};
    item.mask = LVIF_TEXT | LVIF_PARAM | LVIF_IMAGE;
    item.iItem = *visible;
    item.pszText = L"";
    item.lParam = (LPARAM)index;
    item.iImage = track->image_index;
    int row = ListView_InsertItem(g_queue_list, &item);
    if (row < 0) return;
    ListView_SetItemText(g_queue_list, row, 1, track->title);
    ListView_SetItemText(g_queue_list, row, 2,
                         track->artist ? track->artist : L"Unknown artist");
    g_queue_view_entries[row].track_index = index;
    g_queue_view_entries[row].manual = manual;
    ++*visible;
}

static void populate_queue_view(void) {
    if (!g_queue_view || g_page != PAGE_LIBRARY || !g_queue_list || !g_list) return;
    if (g_shuffle_mode != SHUFFLE_OFF &&
        g_playback_queue_position >= g_playback_queue_count)
        build_shuffle_queue();

    int context_count = ListView_GetItemCount(g_list);
    size_t capacity = g_manual_queue_count + g_playback_history_count +
                      g_playback_queue_count + (size_t)max(0, context_count) + 1;
    QueueViewEntry *entries = (QueueViewEntry *)calloc(capacity, sizeof(*entries));
    if (!entries) return;
    free(g_queue_view_entries);
    g_queue_view_entries = entries;
    g_queue_view_entry_count = 0;

    int old_top = ListView_GetTopIndex(g_queue_list);
    SendMessageW(g_queue_list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(g_queue_list);
    int visible = 0;
    for (size_t i = 0; i < g_manual_queue_count; ++i)
        append_queue_view_path(g_manual_queue[i], TRUE, capacity, &visible);

    size_t base_index = g_current_track_index;
    if (g_manual_queue_count) {
        size_t last = track_index_for_path(g_manual_queue[g_manual_queue_count - 1]);
        if (last != (size_t)-1) base_index = last;
    } else if (g_playback_history_cursor != (size_t)-1) {
        for (size_t i = g_playback_history_cursor + 1;
             i < g_playback_history_count; ++i) {
            size_t index = track_index_for_path(g_playback_history[i]);
            if (index == (size_t)-1 ||
                current_context_path_is_blacklisted(g_tracks[index].path)) continue;
            append_queue_view_path(g_playback_history[i], FALSE, capacity, &visible);
            base_index = index;
        }
    }

    if (g_shuffle_mode == SHUFFLE_OFF) {
        int base_row = -1;
        for (int row = 0; row < context_count; ++row)
            if (track_index_for_row(row) == base_index) { base_row = row; break; }
        if (base_row < 0) base_row = selected_row();
        int upcoming = context_count - (base_row >= 0 ? 1 : 0);
        for (int step = 1; step <= upcoming; ++step) {
            int row = base_row < 0 ? step - 1 : (base_row + step) % context_count;
            size_t index = track_index_for_row(row);
            if (index == (size_t)-1) continue;
            const wchar_t *path = g_tracks[index].path;
            if (current_context_path_is_blacklisted(path) ||
                auto_queue_path_excluded(path) ||
                path_in_array(g_manual_queue, g_manual_queue_count, path, 0))
                continue;
            append_queue_view_path(path, FALSE, capacity, &visible);
        }
    } else {
        for (size_t i = g_playback_queue_position; i < g_playback_queue_count; ++i) {
            const wchar_t *path = g_playback_queue[i];
            if (auto_queue_path_excluded(path) ||
                current_context_path_is_blacklisted(path) ||
                path_in_array(g_manual_queue, g_manual_queue_count, path, 0))
                continue;
            append_queue_view_path(path, FALSE, capacity, &visible);
        }
    }

    g_queue_view_entry_count = (size_t)visible;
    SendMessageW(g_queue_list, WM_SETREDRAW, TRUE, 0);
    if (old_top > 0 && visible > 0) {
        int target_top = min(old_top, visible - 1);
        ListView_EnsureVisible(g_queue_list, target_top, FALSE);
        int current_top = ListView_GetTopIndex(g_queue_list);
        RECT bounds;
        if (ListView_GetItemRect(g_queue_list, target_top, &bounds, LVIR_BOUNDS))
            ListView_Scroll(g_queue_list, 0,
                (target_top - current_top) * max(1, bounds.bottom - bounds.top));
    }
    InvalidateRect(g_queue_list, NULL, FALSE);
    if (g_main) InvalidateRect(g_main, NULL, FALSE);
}

static void restore_list_top_index(int old_top) {
    int new_count = g_list ? ListView_GetItemCount(g_list) : 0;
    if (new_count <= 0 || old_top <= 0) return;
    int target_top = min(old_top, new_count - 1);
    ListView_EnsureVisible(g_list, target_top, FALSE);
    int current_top = ListView_GetTopIndex(g_list);
    RECT item_rect;
    if (ListView_GetItemRect(g_list, target_top, &item_rect, LVIR_BOUNDS)) {
        int row_height = max(1, item_rect.bottom - item_rect.top);
        ListView_Scroll(g_list, 0, (target_top - current_top) * row_height);
    }
}

/* Action buttons update list data in place. Rebuilding the ListView without
   restoring its viewport made every star/like operation jump back to row zero. */
static void populate_list_preserving_position(void) {
    int old_top = g_list ? ListView_GetTopIndex(g_list) : 0;
    int selected_count = g_list ? ListView_GetSelectedCount(g_list) : 0;
    size_t *selected_indices = selected_count > 0
        ? (size_t *)calloc((size_t)selected_count, sizeof(size_t)) : NULL;
    size_t captured = 0;

    if (selected_indices) {
        int row = -1;
        while (captured < (size_t)selected_count &&
               (row = ListView_GetNextItem(g_list, row, LVNI_SELECTED)) >= 0) {
            LVITEMW item = {0};
            item.mask = LVIF_PARAM;
            item.iItem = row;
            if (ListView_GetItem(g_list, &item))
                selected_indices[captured++] = (size_t)item.lParam;
        }
    }

    populate_list();

    int new_count = ListView_GetItemCount(g_list);
    int first_selected = -1;
    g_list_populating = TRUE;
    SendMessageW(g_list, WM_SETREDRAW, FALSE, 0);
    for (int row = 0; row < new_count && captured; ++row) {
        LVITEMW item = {0};
        item.mask = LVIF_PARAM;
        item.iItem = row;
        if (!ListView_GetItem(g_list, &item)) continue;
        for (size_t i = 0; i < captured; ++i) {
            if ((size_t)item.lParam != selected_indices[i]) continue;
            ListView_SetItemState(g_list, row, LVIS_SELECTED, LVIS_SELECTED);
            if (first_selected < 0) first_selected = row;
            break;
        }
    }
    if (first_selected >= 0)
        ListView_SetItemState(g_list, first_selected, LVIS_FOCUSED, LVIS_FOCUSED);
    SendMessageW(g_list, WM_SETREDRAW, TRUE, 0);
    g_list_populating = FALSE;
    free(selected_indices);

    restore_list_top_index(old_top);
    if (first_selected >= 0) InvalidateRect(g_list, NULL, FALSE);
}

static int selected_row(void) {
    return ListView_GetNextItem(g_list, -1, LVNI_SELECTED);
}

static Track *selected_track(void) {
    int row = selected_row();
    if (row < 0) return NULL;

    LVITEMW item;
    ZeroMemory(&item, sizeof(item));
    item.mask = LVIF_PARAM;
    item.iItem = row;
    if (!ListView_GetItem(g_list, &item)) return NULL;

    size_t idx = (size_t)item.lParam;
    return idx < g_track_count ? &g_tracks[idx] : NULL;
}

static size_t selected_track_index(void) {
    int row = selected_row();
    if (row < 0) return (size_t)-1;
    LVITEMW item;
    ZeroMemory(&item, sizeof(item));
    item.mask = LVIF_PARAM;
    item.iItem = row;
    if (!ListView_GetItem(g_list, &item)) return (size_t)-1;
    size_t idx = (size_t)item.lParam;
    return idx < g_track_count ? idx : (size_t)-1;
}

static size_t *build_move_order(const BOOL *moving, size_t count,
                                size_t target, BOOL insert_after) {
    size_t *order = (size_t *)malloc(count * sizeof(*order));
    if (!order) return NULL;
    size_t out = 0;
    for (size_t i = 0; i < count; ++i) {
        if (moving[i]) continue;
        if (i == target && !insert_after)
            for (size_t j = 0; j < count; ++j)
                if (moving[j]) order[out++] = j;
        order[out++] = i;
        if (i == target && insert_after)
            for (size_t j = 0; j < count; ++j)
                if (moving[j]) order[out++] = j;
    }
    if (out == count) return order;
    free(order);
    return NULL;
}

static void reorder_media_rows(int source_row, int target_row) {
    int rows = ListView_GetItemCount(g_list);
    BOOL playlist = g_page == PAGE_PLAYLIST && g_active_playlist >= 0;
    if ((g_page != PAGE_LIBRARY && !playlist) || source_row < 0 ||
        target_row < 0 || source_row >= rows || target_row >= rows ||
        source_row == target_row) return;
    size_t count = playlist ? g_playlist_track_count : g_track_count;
    if (count < 2) return;

    size_t *positions = (size_t *)malloc((size_t)rows * sizeof(*positions));
    BOOL *moving = (BOOL *)calloc(count, sizeof(*moving));
    if (!positions || !moving) { free(positions); free(moving); return; }
    size_t next_playlist = 0;
    for (int row = 0; row < rows; ++row) {
        LVITEMW item = {0};
        item.mask = LVIF_PARAM;
        item.iItem = row;
        positions[row] = (size_t)-1;
        if (!ListView_GetItem(g_list, &item) || (size_t)item.lParam >= g_track_count)
            continue;
        if (!playlist) {
            positions[row] = (size_t)item.lParam;
        } else {
            const wchar_t *path = g_tracks[(size_t)item.lParam].path;
            for (size_t p = next_playlist; p < count; ++p) {
                if (_wcsicmp(g_playlist_tracks[p], path) != 0) continue;
                positions[row] = p;
                next_playlist = p + 1;
                break;
            }
        }
    }
    size_t source = positions[source_row], target = positions[target_row];
    if (source >= count || target >= count) { free(positions); free(moving); return; }

    BOOL multi = ListView_GetSelectedCount(g_list) > 1 &&
                 (ListView_GetItemState(g_list, source_row, LVIS_SELECTED) & LVIS_SELECTED);
    if (multi) {
        for (int row = 0; row < rows; ++row)
            if (positions[row] < count &&
                (ListView_GetItemState(g_list, row, LVIS_SELECTED) & LVIS_SELECTED))
                moving[positions[row]] = TRUE;
    } else moving[source] = TRUE;
    if (moving[target]) { free(positions); free(moving); return; }

    size_t moved_count = 0;
    for (size_t i = 0; i < count; ++i) if (moving[i]) ++moved_count;
    size_t *order = build_move_order(moving, count, target, source_row < target_row);
    wchar_t **moved_paths = (wchar_t **)malloc(moved_count * sizeof(*moved_paths));
    if (!order || !moved_paths) {
        free(order); free(moved_paths); free(positions); free(moving);
        return;
    }
    size_t path_out = 0;
    for (size_t i = 0; i < count; ++i)
        if (moving[i]) moved_paths[path_out++] = playlist
            ? g_playlist_tracks[i] : g_tracks[i].path;

    int old_top = ListView_GetTopIndex(g_list);
    if (playlist) {
        wchar_t **reordered = (wchar_t **)malloc(count * sizeof(*reordered));
        if (!reordered) goto cleanup;
        for (size_t i = 0; i < count; ++i) reordered[i] = g_playlist_tracks[order[i]];
        memcpy(g_playlist_tracks, reordered, count * sizeof(*reordered));
        free(reordered);
        write_playlist_file(&g_playlists[g_active_playlist], g_playlist_tracks, count);
    } else {
        Track *reordered = (Track *)malloc(count * sizeof(*reordered));
        if (!reordered) goto cleanup;
        for (size_t i = 0; i < count; ++i) reordered[i] = g_tracks[order[i]];
        memcpy(g_tracks, reordered, count * sizeof(*reordered));
        free(reordered);
        save_library_order();
        if (g_playing_path[0]) {
            g_current_track_index = (size_t)-1;
            for (size_t i = 0; i < g_track_count; ++i)
                if (_wcsicmp(g_tracks[i].path, g_playing_path) == 0) {
                    g_current_track_index = i;
                    break;
                }
        }
    }
    populate_list();
    rows = ListView_GetItemCount(g_list);
    g_list_populating = TRUE;
    SendMessageW(g_list, WM_SETREDRAW, FALSE, 0);
    BOOL focused = FALSE;
    for (int row = 0; row < rows; ++row) {
        LVITEMW item = {0};
        item.mask = LVIF_PARAM;
        item.iItem = row;
        if (!ListView_GetItem(g_list, &item) || (size_t)item.lParam >= g_track_count)
            continue;
        const wchar_t *path = g_tracks[(size_t)item.lParam].path;
        for (size_t i = 0; i < moved_count; ++i) {
            if (_wcsicmp(path, moved_paths[i]) != 0) continue;
            UINT state = LVIS_SELECTED | (focused ? 0 : LVIS_FOCUSED);
            ListView_SetItemState(g_list, row, state, state);
            focused = TRUE;
            break;
        }
    }
    SendMessageW(g_list, WM_SETREDRAW, TRUE, 0);
    g_list_populating = FALSE;
    update_button_enabled_state();
    InvalidateRect(g_list, NULL, FALSE);
    restore_list_top_index(old_top);
    set_status(moved_count > 1 ? L"Selected media moved together."
                               : L"Media order updated.");

cleanup:
    free(order);
    free(moved_paths);
    free(positions);
    free(moving);
}

static BOOL set_track_starred(size_t index, BOOL value) {
    if (index >= g_track_count) return FALSE;
    Track *track = &g_tracks[index];
    MediaFlagEntry *entry = ensure_media_flag(track->path);
    if (!entry) return FALSE;
    entry->starred = value;
    track->starred = value;
    return TRUE;
}

static BOOL set_track_liked(size_t index, BOOL value) {
    if (index >= g_track_count) return FALSE;
    Track *track = &g_tracks[index];
    MediaFlagEntry *entry = ensure_media_flag(track->path);
    if (!entry) return FALSE;
    entry->liked = value;
    track->liked = value;
    return TRUE;
}

static BOOL set_playlist_path_blacklisted(PlaylistInfo *playlist,
                                          const wchar_t *path, BOOL value) {
    if (!playlist || !path) return FALSE;
    for (size_t i = 0; i < playlist->blacklist_count; ++i) {
        if (!playlist->blacklisted_paths[i] ||
            _wcsicmp(playlist->blacklisted_paths[i], path) != 0)
            continue;
        if (value) return TRUE;
        free(playlist->blacklisted_paths[i]);
        if (i + 1 < playlist->blacklist_count)
            memmove(&playlist->blacklisted_paths[i],
                    &playlist->blacklisted_paths[i + 1],
                    (playlist->blacklist_count - i - 1) * sizeof(wchar_t *));
        --playlist->blacklist_count;
        return TRUE;
    }
    if (!value) return TRUE;
    wchar_t **next = (wchar_t **)realloc(
        playlist->blacklisted_paths,
        (playlist->blacklist_count + 1) * sizeof(wchar_t *));
    if (!next) return FALSE;
    playlist->blacklisted_paths = next;
    playlist->blacklisted_paths[playlist->blacklist_count] = dup_wstr(path);
    if (!playlist->blacklisted_paths[playlist->blacklist_count]) return FALSE;
    ++playlist->blacklist_count;
    return TRUE;
}

static BOOL toggle_track_blacklisted(size_t index) {
    if (index >= g_track_count) return FALSE;
    Track *track = &g_tracks[index];
    BOOL value;
    BOOL saved;
    if (g_page == PAGE_PLAYLIST && g_active_playlist >= 0 &&
        g_active_playlist < g_playlist_count) {
        PlaylistInfo *playlist = &g_playlists[g_active_playlist];
        value = !playlist_path_is_blacklisted(playlist, track->path);
        if (!set_playlist_path_blacklisted(playlist, track->path, value)) return FALSE;
        saved = write_playlist_file(playlist, g_playlist_tracks,
                                    g_playlist_track_count);
    } else {
        MediaFlagEntry *entry = ensure_media_flag(track->path);
        if (!entry) return FALSE;
        value = !entry->blacklisted;
        entry->blacklisted = value;
        track->blacklisted = value;
        saved = save_media_flags();
    }
    reset_playback_queue(FALSE);
    InvalidateRect(g_list, NULL, FALSE);
    discord_mark_dirty();
    set_status(value
        ? (g_page == PAGE_PLAYLIST
            ? L"Excluded this media from automatic playback in this playlist."
            : L"Excluded this media from automatic Library playback.")
        : (g_page == PAGE_PLAYLIST
            ? L"Restored automatic playback for this media in this playlist."
            : L"Restored automatic Library playback for this media."));
    return saved;
}

static void toggle_selected_star(void) {
    int row = -1;
    BOOL found = FALSE, target = FALSE;
    while ((row = ListView_GetNextItem(g_list, row, LVNI_SELECTED)) >= 0) {
        LVITEMW item = {0}; item.mask = LVIF_PARAM; item.iItem = row;
        if (ListView_GetItem(g_list, &item) && (size_t)item.lParam < g_track_count) {
            found = TRUE;
            if (!g_tracks[(size_t)item.lParam].starred) target = TRUE;
        }
    }
    if (!found) { set_status(L"Select one or more media items first."); return; }
    row = -1;
    while ((row = ListView_GetNextItem(g_list, row, LVNI_SELECTED)) >= 0) {
        LVITEMW item = {0}; item.mask = LVIF_PARAM; item.iItem = row;
        if (ListView_GetItem(g_list, &item)) set_track_starred((size_t)item.lParam, target);
    }
    save_media_flags();
    populate_list_preserving_position();
    set_status(target ? L"Starred selected media; starred items stay at the top."
                      : L"Removed the star from selected media.");
}

static void toggle_selected_heart(void) {
    int row = -1;
    BOOL found = FALSE, target = FALSE;
    while ((row = ListView_GetNextItem(g_list, row, LVNI_SELECTED)) >= 0) {
        LVITEMW item = {0}; item.mask = LVIF_PARAM; item.iItem = row;
        if (ListView_GetItem(g_list, &item) && (size_t)item.lParam < g_track_count) {
            found = TRUE;
            if (!g_tracks[(size_t)item.lParam].liked) target = TRUE;
        }
    }
    if (!found) { set_status(L"Select one or more media items first."); return; }
    row = -1;
    while ((row = ListView_GetNextItem(g_list, row, LVNI_SELECTED)) >= 0) {
        LVITEMW item = {0}; item.mask = LVIF_PARAM; item.iItem = row;
        if (ListView_GetItem(g_list, &item)) set_track_liked((size_t)item.lParam, target);
    }
    save_media_flags();
    sync_liked_playlist();
    if (g_page == PAGE_PLAYLIST && g_active_playlist >= 0 &&
        g_playlists[g_active_playlist].is_builtin) load_active_playlist();
    populate_list_preserving_position();
    set_status(target ? L"Added selected media to Liked." : L"Removed selected media from Liked.");
}

static size_t remove_selected_from_active_playlist(void) {
    if (g_page != PAGE_PLAYLIST || g_active_playlist < 0 ||
        g_active_playlist >= g_playlist_count) return 0;

    size_t selected_count = (size_t)ListView_GetSelectedCount(g_list);
    if (!selected_count) {
        set_status(L"Select one or more media items first.");
        return 0;
    }
    if (g_playlists[g_active_playlist].is_builtin) {
        toggle_selected_heart();
        return selected_count;
    }

    wchar_t *paths[256] = {0};
    size_t count = 0;
    int row = -1;
    while (count < ARRAY_LEN(paths) &&
           (row = ListView_GetNextItem(g_list, row, LVNI_SELECTED)) >= 0) {
        LVITEMW item = {0};
        item.mask = LVIF_PARAM;
        item.iItem = row;
        if (ListView_GetItem(g_list, &item) && (size_t)item.lParam < g_track_count)
            paths[count++] = dup_wstr(g_tracks[(size_t)item.lParam].path);
    }

    size_t removed = 0;
    for (size_t i = 0; i < count; ++i) {
        if (paths[i] && remove_path_from_active_playlist(paths[i])) ++removed;
        free(paths[i]);
    }
    load_active_playlist();
    populate_list();
    if (removed) {
        wchar_t status[192];
        swprintf(status, ARRAY_LEN(status), L"Removed %zu item%ls from this playlist.",
                 removed, removed == 1 ? L"" : L"s");
        set_status(status);
    }
    return removed;
}

static void remove_path_from_all_playlists(const wchar_t *path) {
    int previous = g_active_playlist;
    for (int p = 0; p < g_playlist_count; ++p) {
        g_active_playlist = p;
        load_active_playlist();
        BOOL blacklist_changed = playlist_path_is_blacklisted(&g_playlists[p], path);
        if (blacklist_changed)
            set_playlist_path_blacklisted(&g_playlists[p], path, FALSE);
        size_t out = 0;
        for (size_t i = 0; i < g_playlist_track_count; ++i) {
            if (_wcsicmp(g_playlist_tracks[i], path) == 0) {
                free(g_playlist_tracks[i]);
                continue;
            }
            g_playlist_tracks[out++] = g_playlist_tracks[i];
        }
        if (out != g_playlist_track_count || blacklist_changed) {
            g_playlist_track_count = out;
            write_playlist_file(&g_playlists[p], g_playlist_tracks, g_playlist_track_count);
        }
    }
    g_active_playlist = previous;
    load_active_playlist();
}

static void remove_media_flag(const wchar_t *path) {
    for (size_t i = 0; i < g_media_flag_count; ++i) {
        if (!g_media_flags[i].path || _wcsicmp(g_media_flags[i].path, path) != 0) continue;
        free(g_media_flags[i].path);
        if (i + 1 < g_media_flag_count)
            memmove(&g_media_flags[i], &g_media_flags[i + 1],
                    (g_media_flag_count - i - 1) * sizeof(MediaFlagEntry));
        --g_media_flag_count;
        save_media_flags();
        return;
    }
}

static void delete_selected_media(void) {
    int selected_total = ListView_GetSelectedCount(g_list);
    if (selected_total <= 0) {
        set_status(L"Select one or more media items first.");
        return;
    }
    wchar_t **paths = (wchar_t **)calloc((size_t)selected_total, sizeof(wchar_t *));
    if (!paths) {
        set_status(L"Not enough memory to prepare the selected items for deletion.");
        return;
    }
    size_t count = 0;
    int row = -1;
    while (count < (size_t)selected_total &&
           (row = ListView_GetNextItem(g_list, row, LVNI_SELECTED)) >= 0) {
        LVITEMW item = {0}; item.mask = LVIF_PARAM; item.iItem = row;
        if (ListView_GetItem(g_list, &item) && (size_t)item.lParam < g_track_count) {
            wchar_t *copy = dup_wstr(g_tracks[(size_t)item.lParam].path);
            if (copy) paths[count++] = copy;
        }
    }
    if (!count) {
        free(paths);
        set_status(L"The selected media paths could not be prepared for deletion.");
        return;
    }

    wchar_t prompt[1200];
    if (count == 1) {
        swprintf(prompt, ARRAY_LEN(prompt),
                 L"Permanently delete this media item from the Charter library?\n\n%ls",
                 base_name(paths[0]));
    } else {
        swprintf(prompt, ARRAY_LEN(prompt),
                 L"Permanently delete %zu selected media items?\n\nThis also removes their playlist entries.", count);
    }
    if (MessageBoxW(g_main, prompt, L"Delete media", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) {
        for (size_t i = 0; i < count; ++i) free(paths[i]);
        free(paths);
        return;
    }

    for (size_t i = 0; i < count; ++i) {
        if (paths[i] && g_playing_path[0] && _wcsicmp(paths[i], g_playing_path) == 0) {
            stop_playback();
            break;
        }
    }

    size_t deleted = 0;
    for (size_t i = 0; i < count; ++i) {
        wchar_t *path = paths[i];
        if (!path) continue;
        if (DeleteFileW(path)) {
            wchar_t sidecar[MAX_PATH * 4];
            wcsncpy(sidecar, path, ARRAY_LEN(sidecar) - 1);
            sidecar[ARRAY_LEN(sidecar) - 1] = L'\0';
            wchar_t *dot = wcsrchr(sidecar, L'.');
            if (dot) wcscpy(dot, L".info.json");
            if (file_exists(sidecar)) DeleteFileW(sidecar);
            remove_path_from_all_playlists(path);
            remove_media_flag(path);
            ++deleted;
        }
        free(path);
    }
    free(paths);
    refresh_library();
    wchar_t status[256];
    swprintf(status, ARRAY_LEN(status), L"Deleted %zu of %zu selected media items.", deleted, count);
    set_status(status);
}
