/* Exercise the actual scheduler, workers, process isolation and UI messages. */
#define wWinMain charter_unused_app_entry
#include "../src/main.c"
#include <assert.h>

static size_t maximum_jobs, maximum_running, finished, failed, discovered, skipped;

static void pump(void) {
    MSG message;
    while (PeekMessageW(&message, g_main, 0, 0, PM_REMOVE)) {
        if (message.message == WM_APP_DOWNLOAD_DONE) {
            DownloadJob *job = (DownloadJob *)message.lParam;
            assert(download_job_is_live(job));
            if (job->discovering_playlist) {
                discovered += job->discovered_entries;
                skipped += job->skipped_entries;
            } else {
                ++finished;
                if (message.wParam) ++failed;
                if (job->playlist_item) assert(job->playlist_index > 0 && job->playlist_total == 120);
            }
        }
        wnd_proc(NULL, message.message, message.wParam, message.lParam);
        if (g_download_job_count > maximum_jobs) maximum_jobs = g_download_job_count;
        if (g_download_active_count > maximum_running) maximum_running = g_download_active_count;
        assert(g_download_active_count <= DOWNLOAD_CONCURRENCY);
        assert(g_download_active_count <= g_download_job_count);
        assert((size_t)g_downloading == g_download_job_count);
        for (size_t i = 0; i < g_download_job_count; ++i) {
            DownloadJob *job = g_download_jobs[i];
            if (job->playlist_item) {
                assert(!wcscmp(job->format, L"OGG"));
                assert(wcsstr(job->batch->download_base, L"--audio-format vorbis"));
                if (!job->running) assert(!job->command && !job->thread && job->phase == DOWNLOAD_WAITING);
            }
        }
    }
}

static void drain(void) {
    ULONGLONG deadline = GetTickCount64() + 30000;
    while (g_download_job_count && GetTickCount64() < deadline) { pump(); Sleep(1); }
    pump();
    assert(!g_download_job_count && !g_download_active_count && !g_downloading);
}

static void check_entry_decoding(void) {
    DownloadJob parent = {0};
    parent.discovering_playlist = TRUE;
    wcscpy(parent.url, L"https://www.youtube.com/playlist?list=fixture");
    const char *line = "__CHARTER_ENTRY__\t7\t120\t\"https://www.youtube.com/playlist?list=fixture\"\t\"Queue000007\"\t\"Title \\u65e5\\u672c\"";
    post_utf8_line(&parent, line, (int)strlen(line));
    MSG message;
    assert(PeekMessageW(&message, g_main, WM_APP_PLAYLIST_ENTRY, WM_APP_PLAYLIST_ENTRY, PM_REMOVE));
    PlaylistDownloadEntry *entry = (PlaylistDownloadEntry *)message.lParam;
    assert(!wcscmp(entry->url, L"https://www.youtube.com/watch?v=Queue000007"));
    assert(entry->index == 7 && entry->total == 120 && !entry->use_playlist_index);
    assert(wcsstr(entry->title, L"\x65e5\x672c"));
    free(entry);
    line = "__CHARTER_ENTRY__\t2\t120\t\"NA\"\t\"NA\"\t\"Fallback\"";
    post_utf8_line(&parent, line, (int)strlen(line));
    assert(PeekMessageW(&message, g_main, WM_APP_PLAYLIST_ENTRY, WM_APP_PLAYLIST_ENTRY, PM_REMOVE));
    entry = (PlaylistDownloadEntry *)message.lParam;
    assert(entry->use_playlist_index && entry->index == 2 && !wcscmp(entry->url, parent.url));
    free(entry);
}

int wmain(int argc, wchar_t **argv) {
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    assert(argc == 3);
    g_main = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0,
        HWND_MESSAGE, NULL, GetModuleHandleW(NULL), NULL);
    assert(g_main);
    wcsncpy(g_ytdlp_path, argv[1], ARRAY_LEN(g_ytdlp_path) - 1);
    wcsncpy(g_library_root, argv[2], ARRAY_LEN(g_library_root) - 1);
    wchar_t log[4096], mutex[128];
    swprintf(log, ARRAY_LEN(log), L"%ls\\processes.log", argv[2]);
    swprintf(mutex, ARRAY_LEN(mutex), L"Local\\CharterQueueFixture-%lu", GetCurrentProcessId());
    SetEnvironmentVariableW(L"CHARTER_QUEUE_TEST_LOG", log);
    SetEnvironmentVariableW(L"CHARTER_QUEUE_TEST_MUTEX", mutex);
    check_entry_decoding();
    assert(enqueue_download_request(L"https://www.youtube.com/playlist?list=cancel-immediately&count=120", ID_SOURCE_YOUTUBE, TRUE));
    shutdown_download_jobs();
    assert(!g_download_job_count && !g_download_active_count && !g_downloading);
    g_download_stopping = 0; /* A fresh application session for the remaining checks. */
    wcscpy(g_download_format, L"OGG");
    assert(enqueue_download_request(L"https://www.youtube.com/playlist?list=fixture&count=120", ID_SOURCE_YOUTUBE, TRUE));
    wcscpy(g_download_format, L"WAV"); /* Queued songs must keep their original settings. */
    drain();
    assert(discovered == 120 && skipped == 1 && finished == 120 && failed == 1);
    assert(maximum_jobs > 100 && maximum_running == DOWNLOAD_CONCURRENCY);
    FILE *events = _wfopen(log, L"rb");
    assert(events);
    char phase; int index, active = 0, peak = 0; unsigned long long time;
    while (fscanf(events, " %c %d %llu", &phase, &index, &time) == 3) {
        (void)index; (void)time;
        active += phase == 'S' ? 1 : -1;
        if (active > peak) peak = active;
        assert(active >= 0 && active <= DOWNLOAD_CONCURRENCY);
    }
    fclose(events);
    assert(active == 0 && peak >= 2);
    for (int i = 1; i <= 120; ++i) {
        wchar_t path[4096];
        swprintf(path, ARRAY_LEN(path), L"%ls\\result-%03d.txt", argv[2], i);
        FILE *file = _wfopen(path, L"rb");
        if (i == 37) { assert(!file); continue; }
        assert(file);
        char format[16] = {0};
        assert(fread(format, 1, 6, file) == 6 && !memcmp(format, "vorbis", 6));
        fclose(file);
    }
    assert(classify_download_url(L"https://www.youtube.com/watch?v=Queue000001&list=fixture") == DOWNLOAD_SCOPE_SINGLE);
    assert(enqueue_download_request(L"https://www.youtube.com/watch?v=Queue000001&list=fixture", ID_SOURCE_YOUTUBE, FALSE));
    drain();
    assert(finished == 121 && discovered == 120);

    /* Closing with both pending and active downloads must stop every worker. */
    SetEnvironmentVariableW(L"CHARTER_QUEUE_TEST_SLOW", L"1");
    wcscpy(g_download_format, L"OGG");
    assert(enqueue_download_request(L"https://www.youtube.com/playlist?list=closing&count=120", ID_SOURCE_YOUTUBE, TRUE));
    ULONGLONG deadline = GetTickCount64() + 10000;
    HANDLE workers[DOWNLOAD_CONCURRENCY] = {0};
    size_t captured = 0;
    while (GetTickCount64() < deadline) {
        pump();
        captured = 0;
        AcquireSRWLockShared(&g_download_process_lock);
        for (size_t i = 0; i < g_download_job_count; ++i)
            if (g_download_jobs[i]->process && !g_download_jobs[i]->discovering_playlist)
                workers[captured++] = g_download_jobs[i]->process;
        if (captured == DOWNLOAD_CONCURRENCY && g_download_job_count > 100) {
            for (size_t i = 0; i < captured; ++i) {
                HANDLE copy;
                assert(DuplicateHandle(GetCurrentProcess(), workers[i], GetCurrentProcess(), &copy, 0, FALSE, DUPLICATE_SAME_ACCESS));
                workers[i] = copy;
            }
            ReleaseSRWLockShared(&g_download_process_lock);
            break;
        }
        ReleaseSRWLockShared(&g_download_process_lock);
        Sleep(1);
    }
    assert(captured == DOWNLOAD_CONCURRENCY && g_download_job_count > 100);
    ULONGLONG start = GetTickCount64();
    shutdown_download_jobs();
    assert(GetTickCount64() - start < 5000 && !g_download_job_count && !g_download_active_count);
    for (size_t i = 0; i < captured; ++i) {
        assert(WaitForSingleObject(workers[i], 0) == WAIT_OBJECT_0);
        CloseHandle(workers[i]);
    }
    DestroyWindow(g_main);
    puts("Passed: 120 separate songs, four-slot scheduler, measured parallel processes, FIFO refill after failure, preserved format/playlist position, deduplication, single-watch scope and shutdown cleanup.");
    return 0;
}
