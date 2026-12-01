/* Source codes never upload media. Offline packages are created only on request. */
#define EASYSHARE_CLASS L"CharterEasyShareWindow"
#define DISCORD_OPTIONS_CLASS L"CharterDiscordOptionsWindow"
#define ES_EDIT 6501
#define ES_COPY 6502
#define ES_DOWNLOAD 6503
#define ES_OPEN 6504
#define ES_SAVE 6505
#define ES_CLOSE 6506
#define WM_APP_EASYSHARE_DONE (WM_APP + 71)
#define WM_APP_EASYSHARE_PROGRESS (WM_APP + 72)

static HWND g_es_window, g_discord_options_window;
static wchar_t g_es_source[MAX_PATH*4], g_es_status[512];
static ESMedia g_es_media;
static char g_es_code[ES_CODE_CAP];
static volatile LONG g_es_cancel;
typedef struct EasyShareWork {
    HANDLE thread;
    BOOL importing, ok;
    wchar_t source[4096], destination[4096], output[4096], cover[4096], error[512];
    ESMedia media;
    char code[32];
    ULONGLONG last_progress;
} EasyShareWork;
static EasyShareWork *g_es_work;
static wchar_t g_es_cached_path[MAX_PATH*4], g_es_cached_title[768], g_es_cached_artist[512];
static ULONGLONG g_es_cached_time;
static char g_es_cached_code[ES_CODE_CAP];

static BOOL easyshare_utf8(const wchar_t *input, char *output, size_t capacity) {
    if (!input) input = L"";
    return WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,input,-1,output,(int)capacity,NULL,NULL) > 0;
}
static void easyshare_wide(const char *input, wchar_t *output, size_t capacity) {
    if (!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,input,-1,output,(int)capacity)) {
        output[0] = 0;
        int needed = MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,input,-1,NULL,0);
        if (needed <= 0 || needed > ES_CODE_CAP+512) return;
        wchar_t *complete = malloc((size_t)needed*sizeof(wchar_t));
        if (!complete) return;
        if (MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,input,-1,complete,needed)) {
            wcsncpy(output,complete,capacity-1); output[capacity-1] = 0;
            size_t length = wcslen(output);
            if (length && output[length-1] >= 0xD800 && output[length-1] <= 0xDBFF) output[length-1] = 0;
        }
        free(complete);
    }
}
static ULONGLONG easyshare_file_stamp(const wchar_t *path, ULONGLONG *size) {
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(path,GetFileExInfoStandard,&data)) return 0;
    if (size) *size = ((ULONGLONG)data.nFileSizeHigh<<32) | data.nFileSizeLow;
    return ((ULONGLONG)data.ftLastWriteTime.dwHighDateTime<<32) | data.ftLastWriteTime.dwLowDateTime;
}
static BOOL easyshare_index_path(const wchar_t *media_path, wchar_t path[MAX_PATH*4]) {
    wchar_t folder[MAX_PATH*4];
    if (!g_app_data_root[0]) return FALSE;
    swprintf(folder,ARRAY_LEN(folder),L"%ls\\EasyShare",g_app_data_root);
    if (!create_directory_if_needed(folder)) return FALSE;
    uint64_t hash = UINT64_C(14695981039346656037);
    for (const wchar_t *p = media_path; *p; p++) { hash ^= (uint16_t)towlower(*p); hash *= UINT64_C(1099511628211); }
    swprintf(path,MAX_PATH*4,L"%ls\\%016llx.ini",folder,(unsigned long long)hash);
    return TRUE;
}
static BOOL easyshare_saved_code(const wchar_t *path, char code[32]) {
    wchar_t index[MAX_PATH*4], saved_path[MAX_PATH*4], value[64];
    if (!easyshare_index_path(path,index)) return FALSE;
    GetPrivateProfileStringW(L"media",L"path",L"",saved_path,ARRAY_LEN(saved_path),index);
    if (_wcsicmp(path,saved_path)) return FALSE;
    ULONGLONG size = 0, stamp = easyshare_file_stamp(path,&size);
    GetPrivateProfileStringW(L"media",L"stamp",L"",value,ARRAY_LEN(value),index);
    if (!stamp || _wcstoui64(value,NULL,10) != stamp) return FALSE;
    GetPrivateProfileStringW(L"media",L"size",L"",value,ARRAY_LEN(value),index);
    if (_wcstoui64(value,NULL,10) != size) return FALSE;
    GetPrivateProfileStringW(L"media",L"code",L"",value,ARRAY_LEN(value),index);
    char narrow[64];
    return easyshare_utf8(value,narrow,sizeof(narrow)) && es_file_code(narrow,code);
}
static void easyshare_remember_code(const wchar_t *path, const char *code) {
    wchar_t index[MAX_PATH*4], value[64];
    ULONGLONG size = 0, stamp = easyshare_file_stamp(path,&size);
    if (!stamp || !easyshare_index_path(path,index)) return;
    WritePrivateProfileStringW(L"media",L"path",path,index);
    swprintf(value,ARRAY_LEN(value),L"%llu",stamp); WritePrivateProfileStringW(L"media",L"stamp",value,index);
    swprintf(value,ARRAY_LEN(value),L"%llu",size); WritePrivateProfileStringW(L"media",L"size",value,index);
    easyshare_wide(code,value,ARRAY_LEN(value)); WritePrivateProfileStringW(L"media",L"code",value,index);
    g_es_cached_path[0] = 0;
}
static void easyshare_source_url(const wchar_t *path, char *output, size_t capacity) {
    wchar_t sidecar[MAX_PATH*4];
    wcsncpy(sidecar,path,ARRAY_LEN(sidecar)-1); sidecar[ARRAY_LEN(sidecar)-1] = 0;
    wchar_t *dot = wcsrchr(sidecar,L'.'); if (!dot) return;
    wcscpy(dot,L".info.json");
    HANDLE file = CreateFileW(sidecar,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD size = GetFileSize(file,NULL), read = 0;
    char *json = size > 0 && size < 4*1024*1024 ? malloc((size_t)size+1) : NULL;
    if (json && ReadFile(file,json,size,&read,NULL) && read == size) {
        json[size] = 0;
        const char *key = strstr(json,"\"webpage_url\"");
        if (key) {
            const char *p = key+13;
            while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
            if (*p++ == ':') {
                while (*p == ' ' || *p == '\t') p++;
                if (*p++ == '"') {
                    size_t used = 0;
                    while (*p && *p != '"' && used+1 < capacity) {
                        if (*p == '\\' && (p[1] == '/' || p[1] == '\\' || p[1] == '"')) p++;
                        output[used++] = *p++;
                    }
                    output[used] = 0;
                    if (*p != '"') output[0] = 0;
                }
            }
        }
    }
    free(json); CloseHandle(file);
}
static BOOL easyshare_snapshot(const wchar_t *path, const wchar_t *title, const wchar_t *artist, ESMedia *media) {
    memset(media,0,sizeof(*media));
    es_metadata_load(path,media);
    if (!media->url[0]) easyshare_source_url(path,media->url,sizeof(media->url));
    const wchar_t *extension = wcsrchr(path,L'.');
    if (!extension || !easyshare_utf8(extension+1,media->extension,sizeof(media->extension)) ||
        !easyshare_utf8(title,media->title,sizeof(media->title)) ||
        !easyshare_utf8(artist,media->artist,sizeof(media->artist))) return FALSE;
    for (char *p = media->extension; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 'a'-'A';
    return TRUE;
}
static BOOL easyshare_presence_button(char *output, size_t capacity) {
    ULONGLONG stamp = easyshare_file_stamp(g_playing_path,NULL);
    if (_wcsicmp(g_es_cached_path,g_playing_path) || g_es_cached_time != stamp ||
        wcscmp(g_es_cached_title,g_playing_title) || wcscmp(g_es_cached_artist,g_playing_artist)) {
        ESMedia media;
        g_es_cached_code[0] = 0;
        if (easyshare_snapshot(g_playing_path,g_playing_title,g_playing_artist,&media)) {
            if (!es_code_encode(&media,g_es_cached_code,sizeof(g_es_cached_code)))
                easyshare_saved_code(g_playing_path,g_es_cached_code);
        }
        wcsncpy(g_es_cached_path,g_playing_path,ARRAY_LEN(g_es_cached_path)-1);
        wcsncpy(g_es_cached_title,g_playing_title,ARRAY_LEN(g_es_cached_title)-1);
        wcsncpy(g_es_cached_artist,g_playing_artist,ARRAY_LEN(g_es_cached_artist)-1);
        g_es_cached_time = stamp;
    }
    if (!g_es_cached_code[0]) return FALSE;
    const char *base = "https://github.com/SuperHeroPuppy/Charter-Media-Player/blob/main/docs/EASYSHARE.md#code=";
    if (strlen(base)+strlen(g_es_cached_code) > 512 &&
        !easyshare_saved_code(g_playing_path,g_es_cached_code)) return FALSE;
    int count = snprintf(output,capacity,"\"buttons\":[{\"label\":\"%s\",\"url\":\"%s%s\"}],",
        !strncmp(g_es_cached_code,"ESF1-",5) ? "EasyShare (share file)" : "Get with EasyShare",base,g_es_cached_code);
    return count > 0 && (size_t)count < capacity;
}

static HWND easyshare_button(HWND parent, int id, const wchar_t *text) {
    return CreateWindowExW(0,BUTTON_CLASS,text,WS_CHILD|WS_VISIBLE|WS_TABSTOP,
        0,0,0,0,parent,(HMENU)(INT_PTR)id,g_instance,NULL);
}
static void easyshare_read_edit(void) {
    wchar_t text[ES_CODE_CAP+512]; char input[ES_CODE_CAP+512];
    GetWindowTextW(GetDlgItem(g_es_window,ES_EDIT),text,ARRAY_LEN(text));
    if (!easyshare_utf8(text,input,sizeof(input))) input[0] = 0;
    size_t used = 0;
    for (size_t i = 0; input[i]; i++)
        if (input[i] != ' ' && input[i] != '\t' && input[i] != '\r' && input[i] != '\n') input[used++] = input[i];
    input[used] = 0;
    ESMedia media;
    char package_code[32];
    BOOL online = es_code_decode(input,&media), package = es_file_code(input,package_code);
    wcsncpy(g_es_status,!*input ? L"Paste an EasyShare code or link, or open a share file." :
        online ? L"Ready to download. This code includes the title, creator, and format." :
        package ? L"This code needs its .cshare file. Send or receive that file separately." :
        L"That code is incomplete or invalid. Check the copy and try again.",ARRAY_LEN(g_es_status)-1);
    if (online) g_es_media = media;
    const char *token = (online || package) ? strstr(input,"#code=") : NULL;
    strncpy(g_es_code,token ? token+6 : input,sizeof(g_es_code)-1); g_es_code[sizeof(g_es_code)-1] = 0;
    EnableWindow(GetDlgItem(g_es_window,ES_COPY),(online || package) && !g_es_work);
    EnableWindow(GetDlgItem(g_es_window,ES_DOWNLOAD),(online || package) && !g_es_work);
    BOOL same_source = g_es_source[0] != 0;
    if (same_source && online) {
        ESMedia original;
        size_t index = track_index_for_path(g_es_source);
        same_source = index < g_track_count && easyshare_snapshot(g_es_source,g_tracks[index].title,g_tracks[index].artist,&original) &&
            !strcmp(original.url,media.url) && !strcmp(original.title,media.title) && !strcmp(original.artist,media.artist);
    }
    EnableWindow(GetDlgItem(g_es_window,ES_SAVE),same_source && !g_es_work);
    SetWindowTextW(GetDlgItem(g_es_window,ES_DOWNLOAD),package ? L"Choose share file" : L"Download media");
    InvalidateRect(g_es_window,NULL,FALSE);
}
static BOOL easyshare_progress(uint64_t completed, uint64_t total, void *context) {
    EasyShareWork *work = context;
    if (InterlockedCompareExchange(&g_es_cancel,0,0)) return FALSE;
    ULONGLONG now = GetTickCount64();
    if (now-work->last_progress >= 100 || completed == total) {
        work->last_progress = now;
        PostMessageW(g_main,WM_APP_EASYSHARE_PROGRESS,total ? (WPARAM)((double)completed/total*100) : 0,0);
    }
    return TRUE;
}
static DWORD WINAPI easyshare_worker(void *data) {
    EasyShareWork *work = data;
    work->ok = work->importing
        ? es_package_import(work->source,work->destination,work->code,&work->media,work->output,
            ARRAY_LEN(work->output),easyshare_progress,work,work->error,ARRAY_LEN(work->error))
        : es_package_write(work->source,work->cover,&work->media,work->destination,work->code,
            easyshare_progress,work,work->error,ARRAY_LEN(work->error));
    PostMessageW(g_main,WM_APP_EASYSHARE_DONE,0,0);
    return 0;
}
static void easyshare_begin_file(BOOL importing, BOOL expected) {
    if (g_es_work || (!importing && !g_es_source[0])) return;
    wchar_t selected[4096] = L"";
    if (!importing) wcscpy(selected,L"Shared media.cshare");
    OPENFILENAMEW dialog = {0}; dialog.lStructSize = sizeof(dialog); dialog.hwndOwner = g_es_window;
    dialog.lpstrFilter = L"EasyShare media file (*.cshare)\0*.cshare\0\0";
    dialog.lpstrFile = selected; dialog.nMaxFile = ARRAY_LEN(selected); dialog.lpstrDefExt = L"cshare";
    dialog.Flags = OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|
        (importing ? OFN_FILEMUSTEXIST : OFN_OVERWRITEPROMPT);
    if (!(importing ? GetOpenFileNameW(&dialog) : GetSaveFileNameW(&dialog))) return;
    EasyShareWork *work = calloc(1,sizeof(*work)); if (!work) return;
    work->importing = importing; work->media = g_es_media;
    if (importing) {
        wcscpy(work->source,selected); wcscpy(work->destination,g_library_root);
        if (expected) es_file_code(g_es_code,work->code);
    } else {
        wcscpy(work->source,g_es_source); wcscpy(work->destination,selected);
        /* The code box may currently preview a received song. Export the selected source. */
        size_t index = track_index_for_path(g_es_source);
        if (index >= g_track_count || !easyshare_snapshot(g_es_source,g_tracks[index].title,g_tracks[index].artist,&work->media)) { free(work); return; }
        work->media.cover_extension[0] = 0;
        const wchar_t *extensions[] = {L"png",L"jpg",L"jpeg",L"webp"};
        for (size_t i = 0; i < ARRAY_LEN(extensions); i++) {
            swprintf(work->cover,ARRAY_LEN(work->cover),L"%ls.easyshare-cover.%ls",g_es_source,extensions[i]);
            if (!file_exists(work->cover)) {
                wcscpy(work->cover,g_es_source); wchar_t *dot = wcsrchr(work->cover,L'.');
                if (dot) swprintf(dot,16,L".%ls",extensions[i]);
            }
            if (file_exists(work->cover)) {
                easyshare_utf8(extensions[i],work->media.cover_extension,sizeof(work->media.cover_extension)); break;
            }
            work->cover[0] = 0;
        }
    }
    InterlockedExchange(&g_es_cancel,0); g_es_work = work;
    work->thread = CreateThread(NULL,0,easyshare_worker,work,0,NULL);
    if (!work->thread) { g_es_work = NULL; free(work); return; }
    for (int id = ES_EDIT; id <= ES_SAVE; id++) EnableWindow(GetDlgItem(g_es_window,id),FALSE);
    wcscpy(g_es_status,importing ? L"Checking and importing the share file..." : L"Creating your share file...");
    InvalidateRect(g_es_window,NULL,FALSE);
}
static void easyshare_finish(void) {
    EasyShareWork *work = g_es_work; if (!work) return;
    WaitForSingleObject(work->thread,INFINITE); CloseHandle(work->thread); g_es_work = NULL;
    if (work->ok) {
        if (!work->importing) easyshare_remember_code(work->source,work->code);
        else refresh_library();
        discord_mark_dirty();
    }
    if (g_es_window) {
        for (int id = ES_EDIT; id <= ES_SAVE; id++) EnableWindow(GetDlgItem(g_es_window,id),TRUE);
        EnableWindow(GetDlgItem(g_es_window,ES_SAVE),g_es_source[0] != 0);
        if (work->ok && !work->importing) {
            wchar_t code[32]; easyshare_wide(work->code,code,ARRAY_LEN(code));
            SetWindowTextW(GetDlgItem(g_es_window,ES_EDIT),code);
        } else easyshare_read_edit();
        wcsncpy(g_es_status,work->ok ? (work->importing ? L"Imported offline. Your media is now in the library." :
            L"Share file saved. Send the .cshare file together with this code.") :
            InterlockedCompareExchange(&g_es_cancel,0,0) ? L"Cancelled. No incomplete file was imported." : work->error,
            ARRAY_LEN(g_es_status)-1);
        InvalidateRect(g_es_window,NULL,FALSE);
    }
    free(work);
}
static void easyshare_copy(void) {
    wchar_t text[ES_CODE_CAP]; easyshare_wide(g_es_code,text,ARRAY_LEN(text));
    SIZE_T bytes = (wcslen(text)+1)*sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE,bytes);
    if (!memory) return;
    void *buffer = GlobalLock(memory);
    if (!buffer) { GlobalFree(memory); return; }
    memcpy(buffer,text,bytes); GlobalUnlock(memory);
    if (!OpenClipboard(g_es_window)) { GlobalFree(memory); return; }
    EmptyClipboard(); if (!SetClipboardData(CF_UNICODETEXT,memory)) GlobalFree(memory);
    CloseClipboard(); wcscpy(g_es_status,L"Code copied. Paste it into a message to share it.");
    InvalidateRect(g_es_window,NULL,FALSE);
}
static void easyshare_download(void) {
    char package[32];
    if (es_file_code(g_es_code,package)) { easyshare_begin_file(TRUE,TRUE); return; }
    ESMedia media; if (!es_code_decode(g_es_code,&media)) return;
    wchar_t url[4096]; easyshare_wide(media.url,url,ARRAY_LEN(url));
    const wchar_t *format = !_stricmp(media.extension,"mp3") ? L"MP3" :
        !_stricmp(media.extension,"m4a") ? L"M4A" : !_stricmp(media.extension,"ogg") ? L"OGG" :
        !_stricmp(media.extension,"opus") ? L"OPUS" : !_stricmp(media.extension,"flac") ? L"FLAC" :
        !_stricmp(media.extension,"wav") ? L"WAV" : !_stricmp(media.extension,"mp4") ? L"MP4" : L"ORIGINAL";
    g_download_source = ID_SOURCE_YOUTUBE; wcscpy(g_download_format,format);
    SetWindowTextW(g_url_edit,url); SetWindowTextW(g_format,format);
    SetWindowTextW(g_source,L"YouTube");
    g_easyshare_download_metadata = media;
    g_easyshare_download_pending = TRUE;
    start_download();
    wcscpy(g_es_status,L"Added to Downloads. Internet access is required for a download code.");
    InvalidateRect(g_es_window,NULL,FALSE);
}
static void easyshare_download_finished(DownloadJob *job) {
    if (!job || !job->easyshare || !job->easyshare_output[0]) return;
    wchar_t path[4096], root[4096];
    if (!GetFullPathNameW(job->easyshare_output,ARRAY_LEN(path),path,NULL) ||
        !GetFullPathNameW(g_library_root,ARRAY_LEN(root),root,NULL)) return;
    size_t length = wcslen(root);
    if (_wcsnicmp(root,path,length) || path[length] != L'\\' || !file_exists(path)) return;
    if (es_metadata_store(path,&job->easyshare_metadata)) {
        MediaDetailsCacheEntry *cached = find_media_details_cache(path);
        if (cached) cached->loaded = FALSE;
        g_es_cached_path[0] = 0;
        discord_mark_dirty();
    }
}
static void easyshare_draw_text(HDC dc, const wchar_t *text, int top, int bottom, HFONT font, COLORREF color) {
    RECT area = {S(24),S(top),S(676),S(bottom)};
    cgapi_draw_text(dc,text,area,font,color,DT_LEFT|DT_TOP|DT_WORDBREAK|DT_END_ELLIPSIS);
}
static LRESULT CALLBACK easyshare_dialog_proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_CREATE: {
            g_es_window = hwnd;
            BOOL dark = !g_theme_is_light; DwmSetWindowAttribute(hwnd,20,&dark,sizeof(dark));
            HWND edit = CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|
                ES_MULTILINE|ES_AUTOVSCROLL|WS_VSCROLL,S(24),S(202),S(652),S(82),hwnd,(HMENU)(INT_PTR)ES_EDIT,g_instance,NULL);
            SendMessageW(edit,WM_SETFONT,(WPARAM)g_font_body,TRUE); SendMessageW(edit,EM_SETLIMITTEXT,ES_CODE_CAP+500,0);
            easyshare_button(hwnd,ES_COPY,L"Copy code"); easyshare_button(hwnd,ES_DOWNLOAD,L"Download media");
            easyshare_button(hwnd,ES_OPEN,L"Open share file..."); easyshare_button(hwnd,ES_SAVE,L"Save share file...");
            easyshare_button(hwnd,ES_CLOSE,L"Close");
            MoveWindow(GetDlgItem(hwnd,ES_COPY),S(24),S(298),S(148),S(36),FALSE);
            MoveWindow(GetDlgItem(hwnd,ES_DOWNLOAD),S(180),S(298),S(214),S(36),FALSE);
            MoveWindow(GetDlgItem(hwnd,ES_OPEN),S(24),S(348),S(214),S(36),FALSE);
            MoveWindow(GetDlgItem(hwnd,ES_SAVE),S(246),S(348),S(214),S(36),FALSE);
            MoveWindow(GetDlgItem(hwnd,ES_CLOSE),S(548),S(348),S(128),S(36),FALSE);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            CGapiPaint frame; if (!cgapi_paint_begin(&frame,hwnd)) return 0;
            HDC dc = cgapi_paint_dc(&frame); RECT client; GetClientRect(hwnd,&client);
            HBRUSH background = CreateSolidBrush(C_BG); FillRect(dc,&client,background); DeleteObject(background);
            easyshare_draw_text(dc,L"EasyShare",22,54,g_font_title,C_TEXT);
            easyshare_draw_text(dc,L"Share a download code, or send a share file that works offline.",62,94,g_font_body,C_TEXT_DIM);
            wchar_t title[513], artist[257]; easyshare_wide(g_es_media.title,title,ARRAY_LEN(title));
            easyshare_wide(g_es_media.artist,artist,ARRAY_LEN(artist));
            easyshare_draw_text(dc,*title ? title : L"Receive media from a friend",106,136,g_font_section,C_TEXT);
            easyshare_draw_text(dc,*artist ? artist : L"Paste their code or choose their .cshare file below.",142,170,g_font_body,C_TEXT_DIM);
            easyshare_draw_text(dc,L"EasyShare code or link",178,198,g_font_small,C_TEXT_DIM);
            easyshare_draw_text(dc,g_es_status,406,474,g_font_body,C_TEXT);
            cgapi_paint_end(&frame); return 0;
        }
        case WM_CTLCOLOREDIT: case WM_CTLCOLORSTATIC:
            SetBkColor((HDC)wParam,C_SURFACE); SetTextColor((HDC)wParam,C_TEXT); return (LRESULT)g_search_brush;
        case WM_COMMAND:
            if (LOWORD(wParam) == ES_EDIT && HIWORD(wParam) == EN_CHANGE && !g_es_work) easyshare_read_edit();
            else if (LOWORD(wParam) == ES_COPY) easyshare_copy();
            else if (LOWORD(wParam) == ES_DOWNLOAD) easyshare_download();
            else if (LOWORD(wParam) == ES_OPEN) easyshare_begin_file(TRUE,FALSE);
            else if (LOWORD(wParam) == ES_SAVE) easyshare_begin_file(FALSE,FALSE);
            else if (LOWORD(wParam) == ES_CLOSE) SendMessageW(hwnd,WM_CLOSE,0,0);
            return 0;
        case WM_CLOSE: InterlockedExchange(&g_es_cancel,1); DestroyWindow(hwnd); return 0;
        case WM_DESTROY: g_es_window = NULL; EnableWindow(g_main,TRUE); SetForegroundWindow(g_main); return 0;
    }
    return DefWindowProcW(hwnd,message,wParam,lParam);
}
static void easyshare_show(const Track *track) {
    if (g_es_window) { SetForegroundWindow(g_es_window); return; }
    if (g_es_work) { set_status(L"EasyShare is finishing a file operation. Try again in a moment."); return; }
    g_es_source[0] = 0; g_es_code[0] = 0; memset(&g_es_media,0,sizeof(g_es_media));
    if (track && easyshare_snapshot(track->path,track->title,track->artist,&g_es_media)) {
        wcsncpy(g_es_source,track->path,ARRAY_LEN(g_es_source)-1);
        if (!es_code_encode(&g_es_media,g_es_code,sizeof(g_es_code))) easyshare_saved_code(track->path,g_es_code);
    }
    RECT bounds = {0,0,S(700),S(492)}; DWORD style = WS_CAPTION|WS_SYSMENU|WS_POPUP|WS_CLIPCHILDREN;
    AdjustWindowRectEx(&bounds,style,FALSE,WS_EX_DLGMODALFRAME);
    HWND window = CreateWindowExW(WS_EX_DLGMODALFRAME,EASYSHARE_CLASS,L"EasyShare",style,
        CW_USEDEFAULT,CW_USEDEFAULT,bounds.right-bounds.left,bounds.bottom-bounds.top,g_main,NULL,g_instance,NULL);
    if (!window) return;
    wchar_t code[ES_CODE_CAP]; easyshare_wide(g_es_code,code,ARRAY_LEN(code)); SetWindowTextW(GetDlgItem(window,ES_EDIT),code);
    EnableWindow(GetDlgItem(window,ES_SAVE),g_es_source[0] != 0);
    easyshare_read_edit();
    if (g_es_source[0] && !g_es_code[0]) wcscpy(g_es_status,L"This imported media needs a share file. Choose Save share file, then send that file and its code.");
    RECT parent; GetWindowRect(g_main,&parent);
    SetWindowPos(window,HWND_TOP,parent.left+(parent.right-parent.left-(bounds.right-bounds.left))/2,
        parent.top+(parent.bottom-parent.top-(bounds.bottom-bounds.top))/2,0,0,SWP_NOSIZE|SWP_SHOWWINDOW);
    EnableWindow(g_main,FALSE); SetFocus(GetDlgItem(window,ES_EDIT));
}
static void easyshare_stop_for_exit(void) {
    if (!g_es_work) return;
    InterlockedExchange(&g_es_cancel,1); CancelSynchronousIo(g_es_work->thread);
    WaitForSingleObject(g_es_work->thread,INFINITE); CloseHandle(g_es_work->thread);
    free(g_es_work); g_es_work = NULL;
}

static void discord_options_labels(void) {
    SetWindowTextW(GetDlgItem(g_discord_options_window,ID_DISCORD_HIDE_BLACKLIST),
        g_discord_hide_blacklisted ? L"Hide blacklisted: On" : L"Hide blacklisted: Off");
    SetWindowTextW(GetDlgItem(g_discord_options_window,ID_DISCORD_EASYSHARE),
        g_discord_easyshare ? L"EasyShare button: On" : L"EasyShare button: Off");
}
static LRESULT CALLBACK discord_options_proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_CREATE: {
            g_discord_options_window = hwnd;
            BOOL dark = !g_theme_is_light; DwmSetWindowAttribute(hwnd,20,&dark,sizeof(dark));
            easyshare_button(hwnd,ID_DISCORD_HIDE_BLACKLIST,L""); easyshare_button(hwnd,ID_DISCORD_EASYSHARE,L"");
            easyshare_button(hwnd,ES_CLOSE,L"Done");
            MoveWindow(GetDlgItem(hwnd,ID_DISCORD_HIDE_BLACKLIST),S(24),S(60),S(260),S(36),FALSE);
            MoveWindow(GetDlgItem(hwnd,ID_DISCORD_EASYSHARE),S(24),S(164),S(260),S(36),FALSE);
            MoveWindow(GetDlgItem(hwnd,ES_CLOSE),S(24),S(320),S(128),S(36),FALSE);
            discord_options_labels(); return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            CGapiPaint frame; if (!cgapi_paint_begin(&frame,hwnd)) return 0;
            HDC dc = cgapi_paint_dc(&frame); RECT client; GetClientRect(hwnd,&client);
            HBRUSH bg = CreateSolidBrush(C_BG); FillRect(dc,&client,bg); DeleteObject(bg);
            RECT r = {S(24),S(20),S(552),S(50)};
            cgapi_draw_text(dc,L"Discord sharing options",r,g_font_title,C_TEXT,DT_LEFT|DT_SINGLELINE);
            r.top = S(106); r.bottom = S(156);
            cgapi_draw_text(dc,L"Hide the entire Discord activity while playing media blacklisted in your Library or any playlist.",r,
                g_font_body,C_TEXT_DIM,DT_LEFT|DT_WORDBREAK);
            r.top = S(210); r.bottom = S(300);
            cgapi_draw_text(dc,L"Show an EasyShare link for the current media. Friends can copy the link and paste it into Charter. Imported media needs a share file created and sent separately. Hidden media never exposes a code.",r,
                g_font_body,C_TEXT_DIM,DT_LEFT|DT_WORDBREAK);
            cgapi_paint_end(&frame); return 0;
        }
        case WM_COMMAND:
            if (LOWORD(wParam) == ID_DISCORD_HIDE_BLACKLIST) g_discord_hide_blacklisted = !g_discord_hide_blacklisted;
            else if (LOWORD(wParam) == ID_DISCORD_EASYSHARE) g_discord_easyshare = !g_discord_easyshare;
            else if (LOWORD(wParam) == ES_CLOSE) { DestroyWindow(hwnd); return 0; }
            else return 0;
            save_discord_config(); discord_mark_dirty(); discord_options_labels(); InvalidateRect(hwnd,NULL,FALSE); return 0;
        case WM_CLOSE: DestroyWindow(hwnd); return 0;
        case WM_DESTROY: g_discord_options_window = NULL; EnableWindow(g_main,TRUE); SetForegroundWindow(g_main); return 0;
    }
    return DefWindowProcW(hwnd,message,wParam,lParam);
}
static void discord_show_options(void) {
    if (g_discord_options_window) { SetForegroundWindow(g_discord_options_window); return; }
    RECT bounds = {0,0,S(576),S(380)}; DWORD style = WS_CAPTION|WS_SYSMENU|WS_POPUP|WS_CLIPCHILDREN;
    AdjustWindowRectEx(&bounds,style,FALSE,WS_EX_DLGMODALFRAME);
    HWND window = CreateWindowExW(WS_EX_DLGMODALFRAME,DISCORD_OPTIONS_CLASS,L"Discord options",style,
        CW_USEDEFAULT,CW_USEDEFAULT,bounds.right-bounds.left,bounds.bottom-bounds.top,g_main,NULL,g_instance,NULL);
    if (!window) return;
    RECT parent; GetWindowRect(g_main,&parent);
    SetWindowPos(window,HWND_TOP,parent.left+(parent.right-parent.left-(bounds.right-bounds.left))/2,
        parent.top+(parent.bottom-parent.top-(bounds.bottom-bounds.top))/2,0,0,SWP_NOSIZE|SWP_SHOWWINDOW);
    EnableWindow(g_main,FALSE); SetFocus(GetDlgItem(window,ID_DISCORD_HIDE_BLACKLIST));
}
