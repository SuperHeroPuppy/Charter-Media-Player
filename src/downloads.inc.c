/* Downloader, portable tools, and format selection. */

static void set_status(const wchar_t *text) {
    if (!text) text = L"";
    if (wcscmp(g_status_text, text) == 0) return;
    wcsncpy(g_status_text, text, ARRAY_LEN(g_status_text) - 1);
    g_status_text[ARRAY_LEN(g_status_text) - 1] = L'\0';
    if (g_main && !g_playing_path[0]) {
        RECT player;
        GetClientRect(g_main, &player);
        player.top = max(0, player.bottom - S(104));
        InvalidateRect(g_main, &player, FALSE);
    }
}

static void invalidate_download_progress(void) {
    if (g_main && g_page == PAGE_DOWNLOADS) {
        RECT card;
        GetClientRect(g_main, &card);
        card.left = S(220) + S(28);
        card.top = S(240);
        card.right -= S(28);
        card.bottom -= S(104) + S(24);
        InvalidateRect(g_main, &card, FALSE);
    }
}

static void set_download_status(const wchar_t *text, int percent) {
    if (!text) text = L"";
    if (percent == g_download_percent && wcscmp(g_download_status, text) == 0)
        return;
    wcsncpy(g_download_status, text, ARRAY_LEN(g_download_status) - 1);
    g_download_status[ARRAY_LEN(g_download_status) - 1] = L'\0';
    g_download_percent = percent;
    invalidate_download_progress();
}

static BOOL file_exists(const wchar_t *path) {
    if (!path || !path[0]) return FALSE;
    DWORD attr = GetFileAttributesW(path);
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

static BOOL is_http_url(const wchar_t *url) {
    return url && (_wcsnicmp(url, L"https://", 8) == 0 || _wcsnicmp(url, L"http://", 7) == 0);
}

enum DownloadUrlScope {
    DOWNLOAD_SCOPE_SINGLE,
    DOWNLOAD_SCOPE_PLAYLIST,
    DOWNLOAD_SCOPE_COLLECTION
};

static BOOL url_contains_ci(const wchar_t *url, const wchar_t *part) {
    if (!url || !part || !part[0]) return FALSE;
    size_t part_len = wcslen(part);
    for (const wchar_t *at = url; *at; ++at)
        if (_wcsnicmp(at, part, part_len) == 0) return TRUE;
    return FALSE;
}

/* Match the authority, not text inside a path or query (for example a redirect URL). */
static BOOL download_url_host(const wchar_t *url, wchar_t *host, size_t capacity) {
    if (!is_http_url(url) || !host || capacity < 2) return FALSE;
    const wchar_t *start = wcsstr(url, L"://") + 3;
    const wchar_t *end = start;
    while (*end && *end != L'/' && *end != L'?' && *end != L'#') ++end;
    const wchar_t *at = start;
    for (const wchar_t *p = start; p < end; ++p)
        if (*p == L'@') at = p + 1;
    const wchar_t *port = at;
    while (port < end && *port != L':') ++port;
    size_t length = (size_t)(port - at);
    if (!length || length >= capacity) return FALSE;
    wmemcpy(host, at, length);
    host[length] = L'\0';
    return TRUE;
}

static BOOL host_matches(const wchar_t *host, const wchar_t *domain) {
    size_t host_len = wcslen(host);
    size_t domain_len = wcslen(domain);
    return (host_len == domain_len && _wcsicmp(host, domain) == 0) ||
           (host_len > domain_len && host[host_len - domain_len - 1] == L'.' &&
            _wcsicmp(host + host_len - domain_len, domain) == 0);
}

static int source_for_url(const wchar_t *url) {
    wchar_t host[256];
    if (!download_url_host(url, host, ARRAY_LEN(host))) return ID_SOURCE_OTHER;
    if (host_matches(host, L"youtube.com") || host_matches(host, L"youtu.be") ||
        host_matches(host, L"youtube-nocookie.com")) return ID_SOURCE_YOUTUBE;
    if (host_matches(host, L"soundcloud.com")) return ID_SOURCE_SOUNDCLOUD;
    if (host_matches(host, L"bandcamp.com")) return ID_SOURCE_BANDCAMP;
    if (host_matches(host, L"vimeo.com")) return ID_SOURCE_VIMEO;
    if (host_matches(host, L"spotify.com") || host_matches(host, L"spotify.link"))
        return ID_SOURCE_SPOTIFY;
    if (_wcsnicmp(host, L"music.amazon.", 13) == 0 ||
        host_matches(host, L"amazonmusic.com")) return ID_SOURCE_AMAZON;
    return ID_SOURCE_OTHER;
}

static const wchar_t *source_label(int source) {
    switch (source) {
        case ID_SOURCE_YOUTUBE: return L"YouTube";
        case ID_SOURCE_SOUNDCLOUD: return L"SoundCloud";
        case ID_SOURCE_BANDCAMP: return L"Bandcamp";
        case ID_SOURCE_VIMEO: return L"Vimeo";
        case ID_SOURCE_SPOTIFY: return L"Spotify match";
        case ID_SOURCE_AMAZON: return L"Amazon match";
        case ID_SOURCE_SEARCH: return L"Search by name";
        default: return L"Other site";
    }
}

static void set_download_source(int source) {
    if (source == g_download_source && g_source && g_download) return;
    g_download_source = source;
    if (g_source) cgapi_set_text(g_source, source_label(source));
    if (g_download) {
        BOOL matching = source == ID_SOURCE_SPOTIFY ||
                        source == ID_SOURCE_AMAZON || source == ID_SOURCE_SEARCH;
        cgapi_set_text(g_download, matching ? L"Find match" : L"Download");
    }
    if (g_url_edit) {
        const wchar_t *hint = L"Paste a supported media link or playlist URL";
        switch (source) {
            case ID_SOURCE_YOUTUBE: hint = L"Paste a YouTube video or playlist URL"; break;
            case ID_SOURCE_SOUNDCLOUD: hint = L"Paste a SoundCloud track or set URL"; break;
            case ID_SOURCE_BANDCAMP: hint = L"Paste a Bandcamp track or album URL"; break;
            case ID_SOURCE_VIMEO: hint = L"Paste a Vimeo video or showcase URL"; break;
            case ID_SOURCE_SPOTIFY: hint = L"Paste a Spotify track URL to find it on YouTube"; break;
            case ID_SOURCE_AMAZON: hint = L"Paste an Amazon Music track URL"; break;
            case ID_SOURCE_SEARCH: hint = L"Enter a song title and artist to search YouTube"; break;
        }
        SendMessageW(g_url_edit, EM_SETCUEBANNER, TRUE, (LPARAM)hint);
        cgapi_redraw(g_url_box, TRUE, TRUE);
    }
}

static void show_source_menu(void) {
    if (!g_source) return;
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, ID_SOURCE_YOUTUBE, L"YouTube");
    AppendMenuW(menu, MF_STRING, ID_SOURCE_SOUNDCLOUD, L"SoundCloud");
    AppendMenuW(menu, MF_STRING, ID_SOURCE_BANDCAMP, L"Bandcamp");
    AppendMenuW(menu, MF_STRING, ID_SOURCE_VIMEO, L"Vimeo");
    AppendMenuW(menu, MF_STRING, ID_SOURCE_OTHER, L"Other supported site");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, ID_SOURCE_SPOTIFY, L"Spotify link - find on YouTube");
    AppendMenuW(menu, MF_STRING, ID_SOURCE_AMAZON, L"Amazon Music link - find on YouTube");
    AppendMenuW(menu, MF_STRING, ID_SOURCE_SEARCH, L"Search YouTube by title and artist");
    CheckMenuRadioItem(menu, ID_SOURCE_YOUTUBE, ID_SOURCE_SEARCH,
                       g_download_source, MF_BYCOMMAND);
    RECT r;
    GetWindowRect(g_source, &r);
    SetForegroundWindow(g_main);
    UINT choice = TrackPopupMenu(menu,
        TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON,
        r.left, r.bottom + S(4), 0, g_main, NULL);
    DestroyMenu(menu);
    if (choice >= ID_SOURCE_YOUTUBE && choice <= ID_SOURCE_SEARCH) {
        if ((int)choice != g_download_source) {
            BOOL search_transition = (g_download_source == ID_SOURCE_SEARCH) !=
                                     (choice == ID_SOURCE_SEARCH);
            set_download_source((int)choice);
            if (search_transition && g_url_edit) SetWindowTextW(g_url_edit, L"");
        }
        if (choice == ID_SOURCE_SEARCH && g_url_edit) {
            SetFocus(g_url_edit);
            SendMessageW(g_url_edit, EM_SETSEL, 0, -1);
        }
    }
}

static void start_match_request(const wchar_t *input, int source);

static enum DownloadUrlScope classify_download_url(const wchar_t *url) {
    int source = source_for_url(url);
    if (source == ID_SOURCE_YOUTUBE) {
        /* A playlist page is an explicit request for the complete playlist.
           A watch URL can still carry list= or start_radio=; those parameters
           must not expand the selected song into a mix or playlist. */
        if (url_contains_ci(url, L"youtube.com/playlist")) return DOWNLOAD_SCOPE_PLAYLIST;
        if (url_contains_ci(url, L"youtube.com/watch") ||
            url_contains_ci(url, L"youtube.com/shorts/") ||
            url_contains_ci(url, L"youtube.com/live/") ||
            url_contains_ci(url, L"youtube.com/embed/") ||
            url_contains_ci(url, L"youtube-nocookie.com/embed/") ||
            url_contains_ci(url, L"://youtu.be/")) return DOWNLOAD_SCOPE_SINGLE;

        /* Channel, artist, browse, search, and handle pages are unbounded
           collections. Refuse them instead of silently downloading a catalog. */
        return DOWNLOAD_SCOPE_COLLECTION;
    }

    if (source == ID_SOURCE_BANDCAMP) {
        if (url_contains_ci(url, L"/album/")) return DOWNLOAD_SCOPE_PLAYLIST;
        if (!url_contains_ci(url, L"/track/")) return DOWNLOAD_SCOPE_COLLECTION;
    }
    if (source == ID_SOURCE_SOUNDCLOUD) {
        if (url_contains_ci(url, L"/sets/")) return DOWNLOAD_SCOPE_PLAYLIST;
        wchar_t host[256];
        if (download_url_host(url, host, ARRAY_LEN(host)) &&
            host_matches(host, L"soundcloud.com") &&
            !host_matches(host, L"on.soundcloud.com")) {
            const wchar_t *path = wcsstr(url, L"://") + 3;
            path = wcschr(path, L'/');
            if (!path) return DOWNLOAD_SCOPE_COLLECTION;
            const wchar_t *next = wcschr(path + 1, L'/');
            if (!next || !next[1] || next[1] == L'?' || next[1] == L'#')
                return DOWNLOAD_SCOPE_COLLECTION;
        }
    }
    if (url_contains_ci(url, L"/playlist") ||
        url_contains_ci(url, L"/playlists/") ||
        url_contains_ci(url, L"/sets/") ||
        (source == ID_SOURCE_VIMEO &&
         (url_contains_ci(url, L"/album/") || url_contains_ci(url, L"/showcase/"))))
        return DOWNLOAD_SCOPE_PLAYLIST;
    return DOWNLOAD_SCOPE_SINGLE;
}

static BOOL find_tool(const wchar_t *name, wchar_t *out, size_t out_count) {
    if (!name || !out || out_count == 0) return FALSE;
    out[0] = L'\0';

    if (g_tools_root[0]) {
        wchar_t local[MAX_PATH * 4];
        swprintf(local, ARRAY_LEN(local), L"%ls\\%ls", g_tools_root, name);
        if (file_exists(local)) {
            wcsncpy(out, local, out_count - 1);
            out[out_count - 1] = L'\0';
            return TRUE;
        }
    }

    wchar_t local_app[MAX_PATH * 4] = L"";
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", local_app, (DWORD)ARRAY_LEN(local_app));
    if (n > 0 && n < ARRAY_LEN(local_app)) {
        wchar_t link_path[MAX_PATH * 4];
        swprintf(link_path, ARRAY_LEN(link_path), L"%ls\\Microsoft\\WinGet\\Links\\%ls", local_app, name);
        if (file_exists(link_path)) {
            wcsncpy(out, link_path, out_count - 1);
            out[out_count - 1] = L'\0';
            return TRUE;
        }

        wchar_t windows_apps[MAX_PATH * 4];
        swprintf(windows_apps, ARRAY_LEN(windows_apps), L"%ls\\Microsoft\\WindowsApps\\%ls", local_app, name);
        if (file_exists(windows_apps)) {
            wcsncpy(out, windows_apps, out_count - 1);
            out[out_count - 1] = L'\0';
            return TRUE;
        }
    }

    DWORD got = SearchPathW(NULL, name, NULL, (DWORD)out_count, out, NULL);
    return got > 0 && got < out_count && file_exists(out);
}

static BOOL find_file_recursive(const wchar_t *root, const wchar_t *filename,
                                wchar_t *out, size_t out_count, int depth) {
    if (!root || !filename || !out || out_count == 0 || depth > 8) return FALSE;

    wchar_t pattern[MAX_PATH * 4];
    swprintf(pattern, ARRAY_LEN(pattern), L"%ls\\*", root);

    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return FALSE;

    BOOL found = FALSE;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;

        wchar_t path[MAX_PATH * 4];
        swprintf(path, ARRAY_LEN(path), L"%ls\\%ls", root, fd.cFileName);

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (find_file_recursive(path, filename, out, out_count, depth + 1)) {
                found = TRUE;
                break;
            }
        } else if (_wcsicmp(fd.cFileName, filename) == 0) {
            wcsncpy(out, path, out_count - 1);
            out[out_count - 1] = L'\0';
            found = TRUE;
            break;
        }
    } while (FindNextFileW(h, &fd));

    FindClose(h);
    return found;
}

static void refresh_tool_paths(void) {
    find_tool(L"yt-dlp.exe", g_ytdlp_path, ARRAY_LEN(g_ytdlp_path));
    find_tool(L"qjs.exe", g_qjs_path, ARRAY_LEN(g_qjs_path));
    if (!find_tool(L"ffmpeg.exe", g_ffmpeg_path, ARRAY_LEN(g_ffmpeg_path))) {
        g_ffmpeg_path[0] = L'\0';
        if (g_tools_root[0]) {
            find_file_recursive(g_tools_root, L"ffmpeg.exe", g_ffmpeg_path,
                                ARRAY_LEN(g_ffmpeg_path), 0);
        }
    }
}

static int format_menu_id(void) {
    if (_wcsicmp(g_download_format, L"MP3") == 0) return ID_FMT_MP3;
    if (_wcsicmp(g_download_format, L"OGG") == 0) return ID_FMT_OGG;
    if (_wcsicmp(g_download_format, L"M4A") == 0) return ID_FMT_M4A;
    if (_wcsicmp(g_download_format, L"OPUS") == 0) return ID_FMT_OPUS;
    if (_wcsicmp(g_download_format, L"FLAC") == 0) return ID_FMT_FLAC;
    if (_wcsicmp(g_download_format, L"WAV") == 0) return ID_FMT_WAV;
    if (_wcsicmp(g_download_format, L"MP4") == 0) return ID_FMT_MP4;
    return ID_FMT_ORIGINAL;
}

static BOOL format_needs_ffmpeg(void) {
    /* FFmpeg is also Charter's fallback decoder for an original-format download. */
    return TRUE;
}

static const wchar_t *format_args(void) {
    static wchar_t video_args[1024];
    if (_wcsicmp(g_download_format, L"MP3") == 0)
        return L"-x --audio-format mp3 --audio-quality 0 --embed-thumbnail";
    /* yt-dlp names the codec "vorbis" and writes it in an .ogg container. */
    if (_wcsicmp(g_download_format, L"OGG") == 0)
        return L"-x --audio-format vorbis --audio-quality 0 --embed-thumbnail";
    if (_wcsicmp(g_download_format, L"M4A") == 0)
        return L"-x --audio-format m4a --audio-quality 0 --embed-thumbnail";
    if (_wcsicmp(g_download_format, L"OPUS") == 0)
        return L"-x --audio-format opus --audio-quality 0 --embed-thumbnail";
    if (_wcsicmp(g_download_format, L"FLAC") == 0)
        return L"-x --audio-format flac --audio-quality 0 --embed-thumbnail";
    if (_wcsicmp(g_download_format, L"WAV") == 0)
        return L"-x --audio-format wav --audio-quality 0";
    if (_wcsicmp(g_download_format, L"MP4") == 0) {
        if (_wcsicmp(g_video_resolution, L"BEST") == 0) {
            wcscpy(video_args,
                L"-f \"bv*[vcodec^=avc1]+ba[acodec^=mp4a]/b[ext=mp4]/best\" "
                L"--merge-output-format mp4 --recode-video mp4 --embed-thumbnail");
        } else {
            swprintf(video_args, ARRAY_LEN(video_args),
                L"-f \"bv*[height<=%ls][vcodec^=avc1]+ba[acodec^=mp4a]/"
                L"b[height<=%ls][ext=mp4]/best[height<=%ls]\" "
                L"--merge-output-format mp4 --recode-video mp4 --embed-thumbnail",
                g_video_resolution, g_video_resolution, g_video_resolution);
        }
        return video_args;
    }
    return L"-f bestaudio/best";
}

static void post_download_update(int percent, const wchar_t *text) {
    DownloadUpdate *update = (DownloadUpdate *)calloc(1, sizeof(DownloadUpdate));
    if (!update) return;
    update->percent = percent;
    update->job = NULL;
    wcsncpy(update->text, text ? text : L"", ARRAY_LEN(update->text) - 1);
    update->text[ARRAY_LEN(update->text) - 1] = L'\0';
    if (!PostMessageW(g_main, WM_APP_DOWNLOAD_UPDATE, 0, (LPARAM)update)) {
        free(update);
    }
}

static void post_job_update(void *job, int percent, const wchar_t *text) {
    DownloadUpdate *update = (DownloadUpdate *)calloc(1, sizeof(DownloadUpdate));
    if (!update) return;
    update->job = job;
    update->percent = percent;
    wcsncpy(update->text, text ? text : L"", ARRAY_LEN(update->text) - 1);
    if (!PostMessageW(g_main, WM_APP_DOWNLOAD_UPDATE, 0, (LPARAM)update)) free(update);
}

static int parse_progress_percent(const wchar_t *line) {
    if (!line) return -1;
    const wchar_t *pct = wcschr(line, L'%');
    while (pct) {
        const wchar_t *start = pct;
        while (start > line) {
            wchar_t c = start[-1];
            if (iswdigit(c) || c == L'.' || c == L' ') start--;
            else break;
        }
        while (*start == L' ') start++;
        wchar_t *end = NULL;
        double value = wcstod(start, &end);
        if (end && end <= pct && value >= 0.0 && value <= 100.0) {
            return (int)(value + 0.5);
        }
        pct = wcschr(pct + 1, L'%');
    }
    return -1;
}

typedef struct DownloadJob {
    wchar_t *command;
    HANDLE process;
    HANDLE thread;
    unsigned id;
    wchar_t url[4096];
    wchar_t source[32];
    wchar_t format[64];
    wchar_t status[256];
    wchar_t title[512];
    enum DownloadProgressKind phase;
    ULONGLONG downloaded_bytes;
    ULONGLONG total_bytes;
    double bytes_per_second;
    int eta_seconds;
    int playlist_index;
    int playlist_total;
    int percent;
    ULONGLONG last_progress_update;
    wchar_t last_error[1024];
} DownloadJob;

/* Stable, tab-separated numeric fields followed by a JSON-escaped title.
   Prints do not simulate, suppress transfer progress, or change playlist scope. */
static const wchar_t *download_progress_args(void) {
    return L"--no-simulate --progress --progress-delta 0.1 "
        L"--print \"before_dl:__CHARTER_ITEM__\t%(playlist_index,playlist_autonumber|0)s\t%(playlist_count,n_entries|0)s\t%(title)j\" "
        L"--progress-template \"download:__CHARTER_TRANSFER__\t%(progress.status)s\t%(progress.downloaded_bytes|0)s\t%(progress.total_bytes,progress.total_bytes_estimate|0)s\t%(progress.speed|0)s\t%(progress.eta|-1)s\t%(info.playlist_index,info.playlist_autonumber|0)s\t%(info.playlist_count,info.n_entries|0)s\t%(info.title)j\" "
        L"--progress-template \"postprocess:__CHARTER_PROCESSING__\t%(info.playlist_index,info.playlist_autonumber|0)s\t%(info.playlist_count,info.n_entries|0)s\t%(info.title)j\" "
        L"--print \"after_move:__CHARTER_SAVED__\t%(playlist_index,playlist_autonumber|0)s\t%(playlist_count,n_entries|0)s\t%(title)j\"";
}

static BOOL download_title_from_json(const wchar_t *json, wchar_t *out, size_t capacity) {
    if (!json || *json++ != L'"' || !capacity) return FALSE;
    size_t used = 0;
    while (*json && *json != L'"') {
        wchar_t c = *json++;
        if (c == L'\\') {
            c = *json++;
            if (!c) return FALSE;
            if (c == L'u') {
                unsigned value = 0;
                for (int i = 0; i < 4; ++i) {
                    wchar_t digit = *json;
                    if (!digit) return FALSE;
                    unsigned n = digit >= L'0' && digit <= L'9' ? (unsigned)(digit - L'0') :
                        digit >= L'a' && digit <= L'f' ? (unsigned)(digit - L'a' + 10) :
                        digit >= L'A' && digit <= L'F' ? (unsigned)(digit - L'A' + 10) : 16;
                    if (n > 15) return FALSE;
                    value = value * 16 + n;
                    ++json;
                }
                c = (wchar_t)value;
            } else if (c == L'n' || c == L'r' || c == L't' || c == L'b' || c == L'f') c = L' ';
            else if (c != L'"' && c != L'\\' && c != L'/') return FALSE;
        }
        if (c < L' ') c = L' ';
        if (used + 1 < capacity) out[used++] = c;
    }
    if (*json != L'"' || json[1]) return FALSE;
    out[used] = 0;
    return TRUE;
}

static double download_number(const wchar_t *field, double fallback) {
    if (!field || !*field) return fallback;
    wchar_t *end;
    double number = wcstod(field, &end);
    return end != field && !*end && number >= 0 && number < 1e18 ? number : fallback;
}

static BOOL parse_download_progress(wchar_t *line, DownloadUpdate *update) {
    const wchar_t *prefix = NULL;
    int fields = 3;
    if (!wcsncmp(line, L"__CHARTER_ITEM__\t", 17)) {
        prefix = L"__CHARTER_ITEM__\t"; update->kind = DOWNLOAD_ITEM;
    } else if (!wcsncmp(line, L"__CHARTER_TRANSFER__\t", 21)) {
        prefix = L"__CHARTER_TRANSFER__\t"; update->kind = DOWNLOAD_TRANSFER; fields = 8;
    } else if (!wcsncmp(line, L"__CHARTER_PROCESSING__\t", 23)) {
        prefix = L"__CHARTER_PROCESSING__\t"; update->kind = DOWNLOAD_PROCESSING;
    } else if (!wcsncmp(line, L"__CHARTER_SAVED__\t", 18)) {
        prefix = L"__CHARTER_SAVED__\t"; update->kind = DOWNLOAD_SAVED;
    } else return FALSE;
    wchar_t *parts[8];
    parts[0] = line + wcslen(prefix);
    for (int i = 1; i < fields; ++i) {
        wchar_t *tab = wcschr(parts[i - 1], L'\t');
        if (!tab) return FALSE;
        *tab = 0; parts[i] = tab + 1;
    }
    int metadata = fields - 3;
    double index = download_number(parts[metadata], 0);
    double total = download_number(parts[metadata + 1], 0);
    update->playlist_index = index < INT_MAX ? (int)index : 0;
    update->playlist_total = total < INT_MAX ? (int)total : 0;
    /* yt-dlp also reports playlist-level postprocessors after the last song.
       They must not replace that song with the playlist's title or reset it. */
    if (update->kind == DOWNLOAD_PROCESSING && update->playlist_total > 0 &&
        update->playlist_index == 0) return FALSE;
    /* An oversized title may be truncated by the pipe buffer. Numeric progress
       remains useful and the previously received title is retained. */
    if (!download_title_from_json(parts[fields - 1], update->title, ARRAY_LEN(update->title)))
        update->title[0] = 0;
    update->percent = -1;
    update->eta_seconds = -1;
    const wchar_t *status = L"Preparing song...";
    if (update->kind == DOWNLOAD_TRANSFER) {
        update->downloaded_bytes = (ULONGLONG)download_number(parts[1], 0);
        update->total_bytes = (ULONGLONG)download_number(parts[2], 0);
        update->bytes_per_second = download_number(parts[3], 0);
        double eta = download_number(parts[4], -1);
        update->eta_seconds = eta < INT_MAX ? (int)eta : -1;
        if (update->total_bytes)
            update->percent = (int)min(100.0, (double)update->downloaded_bytes * 100.0 / update->total_bytes);
        if (!wcscmp(parts[0], L"finished")) {
            update->percent = 100;
            update->kind = DOWNLOAD_PROCESSING;
        }
        status = update->kind == DOWNLOAD_PROCESSING ? L"Processing media..." : L"Downloading...";
    } else if (update->kind == DOWNLOAD_PROCESSING) status = L"Processing media...";
    else if (update->kind == DOWNLOAD_SAVED) {
        status = L"Saved to library";
        update->percent = 100;
    }
    wcsncpy(update->text, status, ARRAY_LEN(update->text) - 1);
    return TRUE;
}

static void apply_download_progress(DownloadJob *job, const DownloadUpdate *update) {
    wcsncpy(job->status, update->text, ARRAY_LEN(job->status) - 1);
    job->status[ARRAY_LEN(job->status) - 1] = 0;
    if (update->kind != DOWNLOAD_LOG) {
        if (update->title[0]) {
            wcsncpy(job->title, update->title, ARRAY_LEN(job->title) - 1);
            job->title[ARRAY_LEN(job->title) - 1] = 0;
        }
        job->playlist_index = update->playlist_index;
        job->playlist_total = update->playlist_total;
        if (update->kind == DOWNLOAD_ITEM || update->kind == DOWNLOAD_TRANSFER ||
            update->downloaded_bytes || update->total_bytes) {
            job->downloaded_bytes = update->downloaded_bytes;
            job->total_bytes = update->total_bytes;
            job->bytes_per_second = update->bytes_per_second;
            job->eta_seconds = update->eta_seconds;
            job->percent = update->percent;
        } else if (update->percent >= 0) job->percent = update->percent;
        job->phase = update->kind;
    } else if (update->percent >= 0) job->percent = update->percent;
}

static void download_transfer_details(const DownloadJob *job, wchar_t *out, size_t capacity) {
    if (!capacity) return;
    wchar_t downloaded[64], total[64], speed[64], eta[64] = L"";
    human_size(job->downloaded_bytes, downloaded, ARRAY_LEN(downloaded));
    human_size(job->total_bytes, total, ARRAY_LEN(total));
    human_size((ULONGLONG)job->bytes_per_second, speed, ARRAY_LEN(speed));
    if (job->phase == DOWNLOAD_ITEM || job->phase == DOWNLOAD_LOG) {
        wcsncpy(out, L"Waiting for song information...", capacity - 1); out[capacity - 1] = 0;
    } else if (job->phase == DOWNLOAD_PROCESSING) {
        wcsncpy(out, L"Processing and saving media...", capacity - 1); out[capacity - 1] = 0;
    } else if (job->phase == DOWNLOAD_SAVED) {
        wcsncpy(out, L"Saved. Finishing this download...", capacity - 1); out[capacity - 1] = 0;
    } else {
        if (job->eta_seconds >= 0) {
            int seconds = job->eta_seconds;
            if (seconds >= 3600) swprintf(eta, ARRAY_LEN(eta), L"  |  %d:%02d:%02d left", seconds / 3600, seconds / 60 % 60, seconds % 60);
            else swprintf(eta, ARRAY_LEN(eta), L"  |  %d:%02d left", seconds / 60, seconds % 60);
        }
        wchar_t amount[144];
        if (job->total_bytes) swprintf(amount, ARRAY_LEN(amount), L"%ls / %ls", downloaded, total);
        else wcscpy(amount, downloaded);
        if (job->bytes_per_second > 0) swprintf(out, capacity, L"%ls  |  %ls/s%ls", amount, speed, eta);
        else swprintf(out, capacity, L"%ls  |  Calculating speed...%ls", amount, eta);
    }
}

static void post_utf8_line(DownloadJob *job, const char *line, int len) {
    if (!line || len <= 0) return;
    while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) len--;
    if (len <= 0) return;

    int needed = MultiByteToWideChar(CP_UTF8, 0, line, len, NULL, 0);
    if (needed <= 0) return;
    wchar_t *wide = (wchar_t *)calloc((size_t)needed + 1, sizeof(wchar_t));
    if (!wide) return;
    MultiByteToWideChar(CP_UTF8, 0, line, len, wide, needed);
    wide[needed] = L'\0';

    if (job && !wcsncmp(wide, L"__CHARTER_", 10)) {
        DownloadUpdate *update = (DownloadUpdate *)calloc(1, sizeof(*update));
        if (update && parse_download_progress(wide, update)) {
            ULONGLONG now = GetTickCount64();
            BOOL throttled = update->kind == DOWNLOAD_TRANSFER &&
                now - job->last_progress_update < 100;
            if (!throttled) {
                update->job = job;
                if (update->kind == DOWNLOAD_TRANSFER) job->last_progress_update = now;
                if (PostMessageW(g_main, WM_APP_DOWNLOAD_UPDATE, 0, (LPARAM)update)) update = NULL;
            }
        }
        free(update);
        free(wide);
        return;
    }

    int percent = parse_progress_percent(wide);
    BOOL error = wcsstr(wide, L"ERROR:") || wcsstr(wide, L"Error:") ||
                 wcsstr(wide, L"error:");
    if (error) {
        if (job) {
            wcsncpy(job->last_error, wide, ARRAY_LEN(job->last_error) - 1);
            job->last_error[ARRAY_LEN(job->last_error) - 1] = L'\0';
        }
    }
    if (job && !error && percent >= 0 && percent < 100) {
        ULONGLONG now = GetTickCount64();
        if (now - job->last_progress_update < 100) { free(wide); return; }
        job->last_progress_update = now;
    }
    post_job_update(job, percent, wide);
    free(wide);
}

static DownloadJob *g_download_jobs[32];
static size_t g_download_job_count;
static unsigned g_next_download_id = 1;

static void remember_download_job(DownloadJob *job) {
    if (job && g_download_job_count < ARRAY_LEN(g_download_jobs))
        g_download_jobs[g_download_job_count++] = job;
}

static void forget_download_job(DownloadJob *job) {
    for (size_t i = 0; i < g_download_job_count; ++i) {
        if (g_download_jobs[i] != job) continue;
        if (i + 1 < g_download_job_count)
            memmove(&g_download_jobs[i], &g_download_jobs[i + 1],
                    (g_download_job_count - i - 1) * sizeof(g_download_jobs[0]));
        --g_download_job_count;
        return;
    }
}

static DWORD WINAPI download_thread_proc(LPVOID param) {
    DownloadJob *job = (DownloadJob *)param;
    if (!job || !job->command) {
        PostMessageW(g_main, WM_APP_DOWNLOAD_DONE, 1, (LPARAM)job);
        return 0;
    }

    SECURITY_ATTRIBUTES sa;
    ZeroMemory(&sa, sizeof(sa));
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE read_pipe = NULL;
    HANDLE write_pipe = NULL;
    if (!CreatePipe(&read_pipe, &write_pipe, &sa, 0)) {
        post_job_update(job, -1, L"Could not create the downloader output pipe.");
        PostMessageW(g_main, WM_APP_DOWNLOAD_DONE, 1, (LPARAM)job);
        return 0;
    }
    SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = write_pipe;
    si.hStdError = write_pipe;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

    BOOL ok = CreateProcessW(NULL, job->command, NULL, NULL, TRUE,
                             CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    CloseHandle(write_pipe);

    if (!ok) {
        wchar_t message[256];
        swprintf(message, ARRAY_LEN(message), L"Could not start yt-dlp. Windows error %lu.", GetLastError());
        post_job_update(job, -1, message);
        CloseHandle(read_pipe);
        PostMessageW(g_main, WM_APP_DOWNLOAD_DONE, 1, (LPARAM)job);
        return 0;
    }

    CloseHandle(pi.hThread);
    job->process = pi.hProcess;

    char buffer[2048];
    char line[8192];
    int line_len = 0;
    DWORD bytes_read = 0;

    while (ReadFile(read_pipe, buffer, sizeof(buffer), &bytes_read, NULL) && bytes_read > 0) {
        for (DWORD i = 0; i < bytes_read; ++i) {
            char c = buffer[i];
            if (c == '\n') {
                if (line_len > 0) post_utf8_line(job, line, line_len);
                line_len = 0;
            } else if (line_len < (int)sizeof(line) - 1) {
                line[line_len++] = c;
            }
        }
    }
    if (line_len > 0) post_utf8_line(job, line, line_len);

    CloseHandle(read_pipe);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);

    PostMessageW(g_main, WM_APP_DOWNLOAD_DONE, (WPARAM)exit_code, (LPARAM)job);
    return 0;
}

static void cancel_all_downloads(void) {
    for (size_t i = 0; i < g_download_job_count; ++i)
        if (g_download_jobs[i] && g_download_jobs[i]->process)
            TerminateProcess(g_download_jobs[i]->process, 2);
}

static void shutdown_download_jobs(void) {
    cancel_all_downloads();
    for (size_t i = 0; i < g_download_job_count; ++i) {
        DownloadJob *job = g_download_jobs[i];
        if (!job) continue;
        if (job->thread) WaitForSingleObject(job->thread, 3000);
        if (job->process) CloseHandle(job->process);
        if (job->thread) CloseHandle(job->thread);
        free(job->command);
        free(job);
    }
    g_download_job_count = 0;
    InterlockedExchange(&g_downloading, 0);
}

static void start_download(void) {
    if (g_download_job_count >= ARRAY_LEN(g_download_jobs)) {
        set_download_status(L"The download queue is full. Wait for an active download to finish.", -1);
        return;
    }
    wchar_t url[4096];
    GetWindowTextW(g_url_edit, url, ARRAY_LEN(url));
    if (!url[0]) {
        set_download_status(L"Paste a link or enter a song title and artist first.", -1);
        SetFocus(g_url_edit);
        return;
    }
    if (g_download_source == ID_SOURCE_SEARCH && !is_http_url(url)) {
        if (wcslen(url) < 3) {
            set_download_status(L"Enter a longer song title and artist to search.", -1);
            return;
        }
        refresh_tool_paths();
        if (!g_ytdlp_path[0] || !g_qjs_path[0]) {
            InterlockedExchange(&g_pending_download, 1);
            InterlockedExchange(&g_pending_need_ffmpeg, 1);
            start_install_tools();
            return;
        }
        start_match_request(url, ID_SOURCE_SEARCH);
        return;
    }
    if (!is_http_url(url)) {
        set_download_status(L"That does not look like an HTTP or HTTPS link.", -1);
        return;
    }
    if (wcschr(url, L'\"')) {
        set_download_status(L"That link contains an invalid quote character.", -1);
        return;
    }
    wchar_t host[256];
    if (!download_url_host(url, host, ARRAY_LEN(host))) {
        set_download_status(L"That link does not have a valid website address.", -1);
        return;
    }
    int source = source_for_url(url);
    if (source != g_download_source) set_download_source(source);
    if (source == ID_SOURCE_AMAZON) {
        /* Amazon Music's public page is an app shell without the selected track
           title. Let the user provide the name rather than guessing from an ASIN. */
        set_download_source(ID_SOURCE_SEARCH);
        SetWindowTextW(g_url_edit, L"");
        set_download_status(L"Enter this Amazon track's title and artist, then find its YouTube match.", -1);
        SetFocus(g_url_edit);
        return;
    }
    if (source == ID_SOURCE_SPOTIFY) {
        if (!host_matches(host, L"spotify.link") &&
            !url_contains_ci(url, L"/track/")) {
            set_download_status(L"Paste a single Spotify track link. Albums and playlists are not matched automatically.", -1);
            return;
        }
        refresh_tool_paths();
        if (!g_ytdlp_path[0] || !g_qjs_path[0]) {
            InterlockedExchange(&g_pending_download, 1);
            InterlockedExchange(&g_pending_need_ffmpeg, 1);
            start_install_tools();
            return;
        }
        start_match_request(url, source);
        return;
    }
    enum DownloadUrlScope url_scope = classify_download_url(url);
    if (url_scope == DOWNLOAD_SCOPE_COLLECTION) {
        set_download_status(L"That looks like an artist or channel page. Paste a track or an explicit playlist link instead.", -1);
        return;
    }

    refresh_tool_paths();
    BOOL need_ffmpeg = format_needs_ffmpeg();
    if (!g_ytdlp_path[0] || !g_qjs_path[0] || (need_ffmpeg && !g_ffmpeg_path[0])) {
        InterlockedExchange(&g_pending_download, 1);
        InterlockedExchange(&g_pending_need_ffmpeg, need_ffmpeg ? 1 : 0);
        start_install_tools();
        return;
    }

    wchar_t ffmpeg_arg[MAX_PATH * 4 + 64] = L"";
    if (g_ffmpeg_path[0]) {
        swprintf(ffmpeg_arg, ARRAY_LEN(ffmpeg_arg), L"--ffmpeg-location \"%ls\"", g_ffmpeg_path);
    }

    wchar_t js_arg[MAX_PATH * 4 + 96] = L"";
    if (g_qjs_path[0]) {
        swprintf(js_arg, ARRAY_LEN(js_arg),
                 L"--no-js-runtimes --js-runtimes \"quickjs:%ls\"", g_qjs_path);
    }

    const wchar_t *fmt = format_args();
    size_t command_cap = 16384;
    wchar_t *command = (wchar_t *)calloc(command_cap, sizeof(wchar_t));
    if (!command) {
        set_download_status(L"Not enough memory to start the download.", -1);
        return;
    }

    const wchar_t *playlist_arg = url_scope == DOWNLOAD_SCOPE_PLAYLIST
        ? L"--yes-playlist" : L"--no-playlist";
    swprintf(command, command_cap,
             L"\"%ls\" --newline --no-color --encoding utf-8 --windows-filenames "
             L"--ignore-errors --embed-metadata --write-info-json --no-overwrites "
             L"%ls %ls %ls %ls %ls -P \"%ls\" "
             L"-o \"%%(title)s [%%(id)s].%%(ext)s\" \"%ls\"",
             g_ytdlp_path, playlist_arg, js_arg, ffmpeg_arg, fmt, download_progress_args(), g_library_root, url);

    DownloadJob *job = (DownloadJob *)calloc(1, sizeof(DownloadJob));
    if (!job) {
        free(command);
        set_download_status(L"Not enough memory to start the download.", -1);
        return;
    }
    job->command = command;
    job->id = g_next_download_id++;
    wcsncpy(job->url, url, ARRAY_LEN(job->url) - 1);
    wcsncpy(job->source, source_label(source), ARRAY_LEN(job->source) - 1);
    if (_wcsicmp(g_download_format, L"MP4") == 0 &&
        _wcsicmp(g_video_resolution, L"BEST") != 0) {
        swprintf(job->format, ARRAY_LEN(job->format), L"MP4 · %lsp", g_video_resolution);
    } else {
        wcsncpy(job->format, g_download_format, ARRAY_LEN(job->format) - 1);
    }
    if (url_scope == DOWNLOAD_SCOPE_PLAYLIST)
        wcsncat(job->format, L" playlist",
                ARRAY_LEN(job->format) - wcslen(job->format) - 1);
    wcscpy(job->status, L"Starting download...");
    job->percent = -1;
    job->eta_seconds = -1;

    InterlockedIncrement(&g_downloading);
    g_download_percent = 0;
    wchar_t queued[128];
    swprintf(queued, ARRAY_LEN(queued), L"Download #%u added. %ld active download%ls.",
             job->id, InterlockedCompareExchange(&g_downloading, 0, 0),
             InterlockedCompareExchange(&g_downloading, 0, 0) == 1 ? L"" : L"s");
    set_download_status(queued, 0);

    remember_download_job(job);
    job->thread = CreateThread(NULL, 0, download_thread_proc, job, 0, NULL);
    if (!job->thread) {
        forget_download_job(job);
        InterlockedDecrement(&g_downloading);
        free(job->command);
        free(job);
        set_download_status(L"Could not create the downloader worker thread.", -1);
    } else {
        SetWindowTextW(g_url_edit, L"");
        SetFocus(g_url_edit);
    }
}

static DWORD run_process_wait(wchar_t *command) {
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);

    if (!CreateProcessW(NULL, command, NULL, NULL, FALSE, CREATE_NO_WINDOW,
                        NULL, NULL, &si, &pi)) {
        return GetLastError() ? GetLastError() : 1;
    }

    CloseHandle(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hProcess);
    return exit_code;
}

static BOOL download_portable_file(const wchar_t *url, const wchar_t *dest,
                                   const wchar_t *status) {
    if (status) post_download_update(-1, status);

    wchar_t temp[MAX_PATH * 4];
    swprintf(temp, ARRAY_LEN(temp), L"%ls.download", dest);
    DeleteFileW(temp);

    HRESULT hr = URLDownloadToFileW(NULL, url, temp, 0, NULL);
    if (FAILED(hr) || !file_exists(temp)) {
        DeleteFileW(temp);
        return FALSE;
    }

    DeleteFileW(dest);
    if (!MoveFileExW(temp, dest, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
        DeleteFileW(temp);
        return FALSE;
    }
    return TRUE;
}

static BOOL prepare_ytdlp_portable(void) {
    wchar_t dest[MAX_PATH * 4];
    swprintf(dest, ARRAY_LEN(dest), L"%ls\\yt-dlp.exe", g_tools_root);
    if (file_exists(dest)) return TRUE;

    return download_portable_file(
        L"https://github.com/yt-dlp/yt-dlp-nightly-builds/releases/latest/download/yt-dlp.exe",
        dest,
        L"Preparing the downloader for first use...");
}

static BOOL prepare_qjs_portable(void) {
    wchar_t dest[MAX_PATH * 4];
    swprintf(dest, ARRAY_LEN(dest), L"%ls\\qjs.exe", g_tools_root);
    if (file_exists(dest)) return TRUE;

    return download_portable_file(
        L"https://github.com/quickjs-ng/quickjs/releases/latest/download/qjs-windows-x86_64.exe",
        dest,
        L"Adding the lightweight YouTube compatibility engine...");
}

static BOOL prepare_ffmpeg_portable(void) {
    refresh_tool_paths();
    if (g_ffmpeg_path[0]) return TRUE;

    wchar_t archive[MAX_PATH * 4];
    wchar_t extract_dir[MAX_PATH * 4];
    swprintf(archive, ARRAY_LEN(archive), L"%ls\\ffmpeg-essentials.zip", g_tools_root);
    swprintf(extract_dir, ARRAY_LEN(extract_dir), L"%ls\\ffmpeg", g_tools_root);

    if (!file_exists(archive)) {
        if (!download_portable_file(
                L"https://www.gyan.dev/ffmpeg/builds/ffmpeg-release-essentials.zip",
                archive,
                L"Preparing universal media conversion support for first use...")) {
            return FALSE;
        }
    }

    create_directory_if_needed(extract_dir);

    wchar_t tar_path[MAX_PATH * 4] = L"";
    if (!find_tool(L"tar.exe", tar_path, ARRAY_LEN(tar_path))) {
        post_download_update(-1, L"Windows archive support could not be found.");
        return FALSE;
    }

    post_download_update(-1, L"Finishing one-time media converter setup...");
    wchar_t command[MAX_PATH * 12];
    swprintf(command, ARRAY_LEN(command),
             L"\"%ls\" -xf \"%ls\" -C \"%ls\"",
             tar_path, archive, extract_dir);
    DWORD result = run_process_wait(command);
    if (result != 0) return FALSE;

    DeleteFileW(archive);
    refresh_tool_paths();
    return g_ffmpeg_path[0] != L'\0';
}

static DWORD WINAPI tools_thread_proc(LPVOID param) {
    (void)param;

    BOOL failed = FALSE;
    BOOL need_ffmpeg = InterlockedCompareExchange(&g_pending_need_ffmpeg, 0, 0) != 0;

    if (!prepare_ytdlp_portable()) failed = TRUE;
    if (!failed && !prepare_qjs_portable()) failed = TRUE;
    if (!failed && need_ffmpeg && !prepare_ffmpeg_portable()) failed = TRUE;

    refresh_tool_paths();
    PostMessageW(g_main, WM_APP_TOOLS_DONE, (WPARAM)(failed ? 1 : 0), 0);
    return 0;
}

static void start_install_tools(void) {
    if (InterlockedCompareExchange(&g_installing_tools, 0, 0)) return;
    if (InterlockedCompareExchange(&g_downloading, 0, 0)) return;

    InterlockedExchange(&g_installing_tools, 1);
    set_download_status(L"Preparing downloader components automatically...", -1);
    g_tools_thread = CreateThread(NULL, 0, tools_thread_proc, NULL, 0, NULL);
    if (!g_tools_thread) {
        InterlockedExchange(&g_installing_tools, 0);
        set_download_status(L"Could not start automatic downloader setup.", -1);
    }
}

static void show_format_menu(void) {
    if (!g_format) return;

    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    AppendMenuW(menu, MF_STRING, ID_FMT_MP3, L"MP3");
    AppendMenuW(menu, MF_STRING, ID_FMT_OGG, L"OGG (Vorbis)");
    AppendMenuW(menu, MF_STRING, ID_FMT_M4A, L"M4A");
    AppendMenuW(menu, MF_STRING, ID_FMT_OPUS, L"OPUS");
    AppendMenuW(menu, MF_STRING, ID_FMT_FLAC, L"FLAC");
    AppendMenuW(menu, MF_STRING, ID_FMT_WAV, L"WAV");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, ID_FMT_MP4, L"MP4 video");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, ID_FMT_ORIGINAL, L"Original audio");

    CheckMenuRadioItem(menu, ID_FMT_MP3, ID_FMT_OGG, format_menu_id(), MF_BYCOMMAND);

    RECT r;
    GetWindowRect(g_format, &r);
    SetForegroundWindow(g_main);
    UINT choice = TrackPopupMenu(menu,
                                 TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON,
                                 r.left, r.bottom + S(4), 0, g_main, NULL);
    DestroyMenu(menu);

    const wchar_t *chosen = NULL;
    switch (choice) {
        case ID_FMT_MP3: chosen = L"MP3"; break;
        case ID_FMT_OGG: chosen = L"OGG"; break;
        case ID_FMT_M4A: chosen = L"M4A"; break;
        case ID_FMT_OPUS: chosen = L"OPUS"; break;
        case ID_FMT_FLAC: chosen = L"FLAC"; break;
        case ID_FMT_WAV: chosen = L"WAV"; break;
        case ID_FMT_MP4: chosen = L"MP4"; break;
        case ID_FMT_ORIGINAL: chosen = L"ORIGINAL"; break;
    }
    if (chosen) {
        wcsncpy(g_download_format, chosen, ARRAY_LEN(g_download_format) - 1);
        g_download_format[ARRAY_LEN(g_download_format) - 1] = L'\0';
        SetWindowTextW(g_format, _wcsicmp(chosen, L"ORIGINAL") == 0 ? L"Original" : chosen);
        InvalidateRect(g_format, NULL, FALSE);
        update_page_visibility();
        layout_ui(g_main);
    }
}

static int resolution_menu_id(void) {
    if (_wcsicmp(g_video_resolution, L"2160") == 0) return ID_RES_2160;
    if (_wcsicmp(g_video_resolution, L"1440") == 0) return ID_RES_1440;
    if (_wcsicmp(g_video_resolution, L"1080") == 0) return ID_RES_1080;
    if (_wcsicmp(g_video_resolution, L"720") == 0) return ID_RES_720;
    if (_wcsicmp(g_video_resolution, L"480") == 0) return ID_RES_480;
    if (_wcsicmp(g_video_resolution, L"360") == 0) return ID_RES_360;
    return ID_RES_BEST;
}

static void show_resolution_menu(void) {
    if (!g_resolution) return;
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, ID_RES_BEST, L"Best available");
    AppendMenuW(menu, MF_STRING, ID_RES_2160, L"Up to 2160p (4K)");
    AppendMenuW(menu, MF_STRING, ID_RES_1440, L"Up to 1440p");
    AppendMenuW(menu, MF_STRING, ID_RES_1080, L"Up to 1080p");
    AppendMenuW(menu, MF_STRING, ID_RES_720, L"Up to 720p");
    AppendMenuW(menu, MF_STRING, ID_RES_480, L"Up to 480p");
    AppendMenuW(menu, MF_STRING, ID_RES_360, L"Up to 360p");
    CheckMenuRadioItem(menu, ID_RES_BEST, ID_RES_360, resolution_menu_id(), MF_BYCOMMAND);
    RECT r;
    GetWindowRect(g_resolution, &r);
    UINT choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON,
                                 r.left, r.bottom + S(4), 0, g_main, NULL);
    DestroyMenu(menu);
    const wchar_t *value = NULL;
    switch (choice) {
        case ID_RES_BEST: value = L"BEST"; break;
        case ID_RES_2160: value = L"2160"; break;
        case ID_RES_1440: value = L"1440"; break;
        case ID_RES_1080: value = L"1080"; break;
        case ID_RES_720: value = L"720"; break;
        case ID_RES_480: value = L"480"; break;
        case ID_RES_360: value = L"360"; break;
    }
    if (value) {
        wcsncpy(g_video_resolution, value, ARRAY_LEN(g_video_resolution) - 1);
        g_video_resolution[ARRAY_LEN(g_video_resolution) - 1] = L'\0';
        wchar_t label[32];
        if (_wcsicmp(value, L"BEST") == 0) wcscpy(label, L"Best quality");
        else swprintf(label, ARRAY_LEN(label), L"%lsp", value);
        SetWindowTextW(g_resolution, label);
        InvalidateRect(g_resolution, NULL, FALSE);
    }
}
