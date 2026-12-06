/* UI-owned FIFO with a bounded number of worker processes. Playlist discovery
   streams entries into this queue instead of downloading the list sequentially. */
#define DOWNLOAD_CONCURRENCY 4

typedef struct PlaylistEntryKey {
    wchar_t *url;
    int index;
} PlaylistEntryKey;

struct DownloadBatch {
    size_t references;
    wchar_t *download_base;
    wchar_t *discovery_base;
    wchar_t source[32];
    wchar_t format[64];
    PlaylistEntryKey *entries;
    size_t entry_count, entry_capacity;
};

typedef struct PlaylistDownloadEntry {
    DownloadJob *parent;
    wchar_t url[4096];
    wchar_t title[512];
    int index;
    int total;
    BOOL use_playlist_index;
} PlaylistDownloadEntry;

static DownloadJob **g_download_jobs;
static size_t g_download_job_count, g_download_job_capacity;
static size_t g_download_active_count;
static unsigned g_next_download_id = 1;
static volatile LONG g_download_stopping;
static SRWLOCK g_download_process_lock = SRWLOCK_INIT;
static BOOL g_download_refresh_pending;
static DWORD WINAPI download_thread_proc(LPVOID param);

static const wchar_t *playlist_discovery_args(void) {
    return L"--flat-playlist --simulate --skip-download --yes-playlist --no-progress "
        L"--print \"__CHARTER_ENTRY__\t%(playlist_index,playlist_autonumber|0)s\t%(playlist_count,n_entries|0)s\t%(webpage_url)j\t%(url)j\t%(title)j\"";
}

static void release_download_batch(DownloadBatch *batch) {
    if (!batch || --batch->references) return;
    free(batch->download_base);
    free(batch->discovery_base);
    for (size_t i = 0; i < batch->entry_count; ++i) free(batch->entries[i].url);
    free(batch->entries);
    free(batch);
}

static DownloadBatch *create_download_batch(int source) {
    DownloadBatch *batch = calloc(1, sizeof(*batch));
    if (!batch) return NULL;
    batch->references = 1;
    wchar_t ffmpeg[MAX_PATH * 4 + 64] = L"", js[MAX_PATH * 4 + 96] = L"";
    if (g_ffmpeg_path[0]) swprintf(ffmpeg, ARRAY_LEN(ffmpeg), L"--ffmpeg-location \"%ls\"", g_ffmpeg_path);
    if (g_qjs_path[0]) swprintf(js, ARRAY_LEN(js), L"--no-js-runtimes --js-runtimes \"quickjs:%ls\"", g_qjs_path);
    wchar_t base[16384];
    int length = swprintf(base, ARRAY_LEN(base),
        L"\"%ls\" --newline --no-color --encoding utf-8 --windows-filenames "
        L"--embed-metadata --write-info-json --no-overwrites %ls %ls %ls %ls "
        L"-P \"%ls\" -o \"%%(title)s [%%(id)s].%%(ext)s\"",
        g_ytdlp_path, js, ffmpeg, format_args(), download_progress_args(), g_library_root);
    if (length < 0 || (size_t)length >= ARRAY_LEN(base)) goto failed;
    batch->download_base = dup_wstr(base);
    length = swprintf(base, ARRAY_LEN(base),
        L"\"%ls\" --newline --no-color --encoding utf-8 --ignore-errors %ls %ls",
        g_ytdlp_path, js, playlist_discovery_args());
    if (length < 0 || (size_t)length >= ARRAY_LEN(base)) goto failed;
    batch->discovery_base = dup_wstr(base);
    if (!batch->download_base || !batch->discovery_base) goto failed;
    wcsncpy(batch->source, source_label(source), ARRAY_LEN(batch->source) - 1);
    if (!_wcsicmp(g_download_format, L"MP4") && _wcsicmp(g_video_resolution, L"BEST"))
        swprintf(batch->format, ARRAY_LEN(batch->format), L"MP4 - %lsp", g_video_resolution);
    else wcsncpy(batch->format, g_download_format, ARRAY_LEN(batch->format) - 1);
    return batch;
failed:
    release_download_batch(batch);
    return NULL;
}

static DownloadJob *create_download_job(DownloadBatch *batch, const wchar_t *url,
                                        const wchar_t *title, BOOL discovery) {
    if (!batch || !url || wcslen(url) >= ARRAY_LEN(((DownloadJob *)0)->url) || wcschr(url, L'"')) return NULL;
    DownloadJob *job = calloc(1, sizeof(*job));
    if (!job) return NULL;
    job->batch = batch;
    ++batch->references;
    job->id = g_next_download_id++;
    job->discovering_playlist = discovery;
    job->percent = job->eta_seconds = -1;
    job->phase = DOWNLOAD_WAITING;
    wcscpy(job->url, url);
    wcsncpy(job->title, title ? title : (discovery ? L"Reading playlist..." : L""), ARRAY_LEN(job->title) - 1);
    wcscpy(job->source, batch->source);
    wcscpy(job->format, batch->format);
    wcscpy(job->status, L"Queued");
    return job;
}

static void free_download_job(DownloadJob *job) {
    if (!job) return;
    if (job->process) CloseHandle(job->process);
    if (job->process_group) CloseHandle(job->process_group);
    if (job->thread) CloseHandle(job->thread);
    release_download_batch(job->batch);
    free(job->command);
    free(job);
}

static BOOL remember_download_job(DownloadJob *job) {
    if (!job || InterlockedCompareExchange(&g_download_stopping, 0, 0)) return FALSE;
    if (g_download_job_count == g_download_job_capacity) {
        size_t capacity = g_download_job_capacity ? g_download_job_capacity * 2 : 64;
        if (capacity < g_download_job_capacity || capacity > SIZE_MAX / sizeof(*g_download_jobs)) return FALSE;
        DownloadJob **next = realloc(g_download_jobs, capacity * sizeof(*next));
        if (!next) return FALSE;
        g_download_jobs = next;
        g_download_job_capacity = capacity;
    }
    g_download_jobs[g_download_job_count++] = job;
    InterlockedIncrement(&g_downloading);
    return TRUE;
}

static BOOL download_job_is_live(const DownloadJob *job) {
    for (size_t i = 0; i < g_download_job_count; ++i)
        if (g_download_jobs[i] == job) return TRUE;
    return FALSE;
}

static void forget_download_job(DownloadJob *job) {
    for (size_t i = 0; i < g_download_job_count; ++i) {
        if (g_download_jobs[i] != job) continue;
        if (i + 1 < g_download_job_count)
            memmove(g_download_jobs + i, g_download_jobs + i + 1,
                    (g_download_job_count - i - 1) * sizeof(*g_download_jobs));
        --g_download_job_count;
        if (job->running && g_download_active_count) --g_download_active_count;
        InterlockedDecrement(&g_downloading);
        return;
    }
}

static BOOL prepare_download_command(DownloadJob *job) {
    if (job->command) return TRUE;
    if (!job->batch) return FALSE;
    const wchar_t *base = job->discovering_playlist ? job->batch->discovery_base : job->batch->download_base;
    size_t capacity = wcslen(base) + wcslen(job->url) + 100;
    job->command = calloc(capacity, sizeof(*job->command));
    if (!job->command) return FALSE;
    if (job->use_playlist_index)
        swprintf(job->command, capacity, L"%ls --yes-playlist --playlist-items %d \"%ls\"",
                 base, job->playlist_index, job->url);
    else swprintf(job->command, capacity, L"%ls %ls \"%ls\"", base,
                  job->discovering_playlist ? L"" : L"--no-playlist", job->url);
    return TRUE;
}

static void start_queued_downloads(void) {
    if (InterlockedCompareExchange(&g_download_stopping, 0, 0)) return;
    for (size_t i = 0; i < g_download_job_count && g_download_active_count < DOWNLOAD_CONCURRENCY; ++i) {
        DownloadJob *job = g_download_jobs[i];
        if (job->running) continue;
        BOOL duplicate_running = FALSE;
        for (size_t j = 0; j < g_download_job_count; ++j) {
            DownloadJob *other = g_download_jobs[j];
            if (other->running && !other->discovering_playlist && !job->discovering_playlist &&
                !_wcsicmp(job->url, other->url) &&
                (!job->use_playlist_index || job->playlist_index == other->playlist_index)) {
                duplicate_running = TRUE;
                break;
            }
        }
        if (duplicate_running) continue;
        job->running = TRUE;
        ++g_download_active_count;
        job->phase = DOWNLOAD_ITEM;
        wcscpy(job->status, job->discovering_playlist ? L"Reading playlist..." : L"Starting download...");
        if (prepare_download_command(job))
            job->thread = CreateThread(NULL, 0, download_thread_proc, job, 0, NULL);
        if (!job->thread) {
            wcscpy(job->last_error, L"Could not start this download worker.");
            PostMessageW(g_main, WM_APP_DOWNLOAD_DONE, 1, (LPARAM)job);
        }
    }
    invalidate_download_progress();
}

static BOOL enqueue_download_request(const wchar_t *url, int source, BOOL discovery) {
    DownloadBatch *batch = create_download_batch(source);
    DownloadJob *job = create_download_job(batch, url, NULL, discovery);
    release_download_batch(batch);
    if (!job || !remember_download_job(job)) {
        free_download_job(job);
        set_download_status(L"Not enough memory to queue this download.", -1);
        return FALSE;
    }
    start_queued_downloads();
    wchar_t status[160];
    swprintf(status, ARRAY_LEN(status), discovery ? L"Reading playlist and queueing its songs..."
        : L"Download #%u queued. %zu running, %zu waiting.", job->id,
        g_download_active_count, g_download_job_count - g_download_active_count);
    set_download_status(status, -1);
    return TRUE;
}

static BOOL usable_playlist_track_url(const wchar_t *url) {
    return is_http_url(url) && !wcschr(url, L'"') && classify_download_url(url) == DOWNLOAD_SCOPE_SINGLE;
}

static void post_playlist_entry(DownloadJob *parent, wchar_t *line) {
    wchar_t *parts[5];
    parts[0] = line + wcslen(L"__CHARTER_ENTRY__\t");
    for (int i = 1; i < 5; ++i) {
        wchar_t *tab = wcschr(parts[i - 1], L'\t');
        if (!tab) return;
        *tab = 0; parts[i] = tab + 1;
    }
    PlaylistDownloadEntry *entry = calloc(1, sizeof(*entry));
    if (!entry) { wcscpy(parent->last_error, L"Not enough memory to read this playlist."); return; }
    entry->parent = parent;
    double index = download_number(parts[0], 0), total = download_number(parts[1], 0);
    entry->index = index < INT_MAX ? (int)index : 0;
    entry->total = total < INT_MAX ? (int)total : 0;
    wchar_t webpage[4096] = L"", url[4096] = L"";
    if (!download_title_from_json(parts[2], webpage, ARRAY_LEN(webpage))) webpage[0] = 0;
    if (!download_title_from_json(parts[3], url, ARRAY_LEN(url))) url[0] = 0;
    if (!download_title_from_json(parts[4], entry->title, ARRAY_LEN(entry->title))) entry->title[0] = 0;
    if (usable_playlist_track_url(webpage)) wcscpy(entry->url, webpage);
    else if (usable_playlist_track_url(url)) wcscpy(entry->url, url);
    else if (source_for_url(parent->url) == ID_SOURCE_YOUTUBE && valid_youtube_id(url))
        swprintf(entry->url, ARRAY_LEN(entry->url), L"https://www.youtube.com/watch?v=%ls", url);
    else if (entry->index > 0) {
        wcscpy(entry->url, parent->url);
        entry->use_playlist_index = TRUE;
    } else {
        free(entry);
        return;
    }
    if (!PostMessageW(g_main, WM_APP_PLAYLIST_ENTRY, 0, (LPARAM)entry)) {
        wcscpy(parent->last_error, L"Could not queue all entries from this playlist.");
        free(entry);
    }
}

static void handle_playlist_entry(PlaylistDownloadEntry *entry) {
    DownloadJob *parent = entry ? entry->parent : NULL;
    if (!parent || !download_job_is_live(parent)) { free(entry); return; }
    DownloadBatch *batch = parent->batch;
    int key_index = entry->use_playlist_index ? entry->index : 0;
    for (size_t i = 0; i < batch->entry_count; ++i) {
        PlaylistEntryKey *key = &batch->entries[i];
        if (key->index == key_index && !_wcsicmp(key->url, entry->url)) {
            ++parent->skipped_entries;
            free(entry);
            return;
        }
    }
    if (batch->entry_count == batch->entry_capacity) {
        size_t capacity = batch->entry_capacity ? batch->entry_capacity * 2 : 64;
        PlaylistEntryKey *keys = capacity > batch->entry_capacity && capacity <= SIZE_MAX / sizeof(*keys)
            ? realloc(batch->entries, capacity * sizeof(*keys)) : NULL;
        if (!keys) { parent->discovery_failed = TRUE; free(entry); return; }
        batch->entries = keys;
        batch->entry_capacity = capacity;
    }
    wchar_t *key_url = dup_wstr(entry->url);
    if (!key_url) { parent->discovery_failed = TRUE; free(entry); return; }
    DownloadJob *job = create_download_job(parent->batch, entry->url, entry->title, FALSE);
    if (job) {
        job->playlist_item = TRUE;
        job->use_playlist_index = entry->use_playlist_index;
        job->playlist_index = entry->index;
        job->playlist_total = entry->total;
    }
    if (job && remember_download_job(job)) {
        batch->entries[batch->entry_count++] = (PlaylistEntryKey){key_url, key_index};
        ++parent->discovered_entries;
    } else { free(key_url); free_download_job(job); parent->discovery_failed = TRUE; }
    free(entry);
    start_queued_downloads();
}

static void complete_download_job(DWORD exit_code, DownloadJob *job) {
    if (!download_job_is_live(job)) return;
    if (job->thread) WaitForSingleObject(job->thread, INFINITE);
    BOOL discovery = job->discovering_playlist;
    BOOL discovery_failed = job->discovery_failed || job->last_error[0] || exit_code != 0;
    size_t discovered = job->discovered_entries, skipped = job->skipped_entries;
    unsigned id = job->id;
    wchar_t error[1024];
    wcscpy(error, job->last_error);
    forget_download_job(job);
    free_download_job(job);
    start_queued_downloads();
    wchar_t status[512];
    if (discovery) {
        if (discovered || skipped)
            swprintf(status, ARRAY_LEN(status), discovery_failed
                ? L"Playlist read with some unavailable entries. %zu songs queued; other downloads will continue."
                : L"Playlist expanded into %zu song downloads. %zu running, %zu waiting.",
                discovered, g_download_active_count, g_download_job_count - g_download_active_count);
        else wcscpy(status, L"Could not find downloadable songs in this playlist. Check that it is accessible.");
        set_download_status(status, -1);
    } else if (exit_code == 0) {
        swprintf(status, ARRAY_LEN(status), L"Download #%u finished. %zu running, %zu waiting.",
                 id, g_download_active_count, g_download_job_count - g_download_active_count);
        set_download_status(status, 100);
        /* Several workers can finish together; batch the resulting library scan. */
        if (g_library_ready && !g_download_refresh_pending) {
            g_download_refresh_pending = SetTimer(g_main, DOWNLOAD_REFRESH_TIMER, 750, NULL) != 0;
            if (!g_download_refresh_pending) refresh_library();
        }
    } else set_download_status(error[0] ? error : L"This song could not be downloaded. Other queued songs will continue.", -1);
    update_button_enabled_state();
    invalidate_download_progress();
}

static void cancel_all_downloads(void) {
    InterlockedExchange(&g_download_stopping, 1);
    AcquireSRWLockShared(&g_download_process_lock);
    for (size_t i = 0; i < g_download_job_count; ++i) {
        DownloadJob *job = g_download_jobs[i];
        if (job->process_group) TerminateJobObject(job->process_group, 2);
        else if (job->process) TerminateProcess(job->process, 2);
        if (job->thread) CancelSynchronousIo(job->thread);
    }
    ReleaseSRWLockShared(&g_download_process_lock);
}

static void shutdown_download_jobs(void) {
    cancel_all_downloads();
    KillTimer(g_main, DOWNLOAD_REFRESH_TIMER);
    g_download_refresh_pending = FALSE;
    for (size_t i = 0; i < g_download_job_count; ++i) {
        DownloadJob *job = g_download_jobs[i];
        if (job->thread) WaitForSingleObject(job->thread, INFINITE);
        free_download_job(job);
    }
    free(g_download_jobs);
    g_download_jobs = NULL;
    g_download_job_count = g_download_job_capacity = g_download_active_count = 0;
    InterlockedExchange(&g_downloading, 0);
    /* Workers can have posted just before shutdown stopped message dispatch. */
    MSG message;
    while (PeekMessageW(&message, g_main, WM_APP_PLAYLIST_ENTRY, WM_APP_PLAYLIST_ENTRY, PM_REMOVE)) free((void *)message.lParam);
    while (PeekMessageW(&message, g_main, WM_APP_DOWNLOAD_UPDATE, WM_APP_DOWNLOAD_UPDATE, PM_REMOVE)) free((void *)message.lParam);
    while (PeekMessageW(&message, g_main, WM_APP_DOWNLOAD_DONE, WM_APP_DOWNLOAD_DONE, PM_REMOVE)) {}
}
