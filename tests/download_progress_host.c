/* Real worker-to-UI progress messages, without app windows or Internet access. */
#define wWinMain charter_unused_app_entry
#include "../src/main.c"
#include <assert.h>

static int apply_messages(void) {
    int count = 0;
    MSG message;
    while (PeekMessageW(&message, g_main, WM_APP_DOWNLOAD_UPDATE, WM_APP_DOWNLOAD_UPDATE, PM_REMOVE)) {
        wnd_proc(NULL, message.message, message.wParam, message.lParam);
        ++count;
    }
    return count;
}

static int deliver(DownloadJob *job, const char *line) {
    job->last_progress_update = 0;
    post_utf8_line(job, line, (int)strlen(line));
    return apply_messages();
}

int wmain(int argc, wchar_t **argv) {
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    if (argc == 2 && (!wcscmp(argv[1], L"--args") || !wcscmp(argv[1], L"--playlist-args"))) {
        const wchar_t *args = !wcscmp(argv[1], L"--playlist-args")
            ? playlist_discovery_args() : download_progress_args();
        char bytes[8192];
        int size = WideCharToMultiByte(CP_UTF8, 0, args, -1, bytes, sizeof(bytes), NULL, NULL);
        assert(size > 0);
        fwrite(bytes, 1, (size_t)size - 1, stdout);
        return 0;
    }
    assert(argc == 2);
    g_main = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0,
        HWND_MESSAGE, NULL, GetModuleHandleW(NULL), NULL);
    assert(g_main);
    DownloadJob a = {0}, b = {0};
    a.id = 1; b.id = 2;
    a.percent = b.percent = -1;
    a.eta_seconds = b.eta_seconds = -1;
    remember_download_job(&a);
    remember_download_job(&b);
    g_downloading = 2;
    assert(deliver(&a, "__CHARTER_ITEM__\t1\t3\t\"Song A \\u65e5\\u672c \\\"quoted\\\"\\tline\\nnext\""));
    assert(!wcscmp(a.title, L"Song A \x65e5\x672c \"quoted\" line next"));
    assert(a.playlist_index == 1 && a.playlist_total == 3 && a.percent == -1);
    assert(deliver(&a, "__CHARTER_TRANSFER__\tdownloading\t5242880\t10485760\t1048576\t5\t1\t3\t\"Song A\""));
    assert(a.percent == 50 && a.downloaded_bytes == 5242880 && a.total_bytes == 10485760);
    assert(a.bytes_per_second == 1048576 && a.eta_seconds == 5 && b.percent == -1);
    wchar_t detail[256];
    download_transfer_details(&a, detail, ARRAY_LEN(detail));
    assert(wcsstr(detail, L"5.0 MB / 10.0 MB") && wcsstr(detail, L"1.0 MB/s") && wcsstr(detail, L"0:05 left"));
    assert(deliver(&b, "__CHARTER_TRANSFER__\tdownloading\t1000000\t4000000\t500000\t6\t0\t0\t\"Song B\""));
    assert(a.percent == 50 && b.percent == 25 && !wcscmp(a.title, L"Song A") && !wcscmp(b.title, L"Song B"));

    assert(deliver(&a, "__CHARTER_TRANSFER__\tfinished\t10485760\t10485760\t0\t0\t1\t3\t\"Song A\""));
    assert(a.percent == 100 && a.phase == DOWNLOAD_PROCESSING);
    download_transfer_details(&a, detail, ARRAY_LEN(detail));
    assert(wcsstr(detail, L"Processing"));
    assert(deliver(&a, "__CHARTER_PROCESSING__\t1\t3\t\"Song A\""));
    assert(a.phase == DOWNLOAD_PROCESSING);
    assert(deliver(&a, "__CHARTER_SAVED__\t1\t3\t\"Song A\""));
    assert(a.phase == DOWNLOAD_SAVED && a.percent == 100);
    assert(deliver(&a, "__CHARTER_ITEM__\t2\t3\t\"Song C\""));
    assert(a.playlist_index == 2 && a.percent == -1 && !a.downloaded_bytes && a.eta_seconds == -1);
    assert(b.percent == 25);

    assert(deliver(&a, "__CHARTER_TRANSFER__\tdownloading\t8192\tNA\tNA\tNA\t2\t3\t\"Song C\""));
    assert(a.percent == -1 && a.downloaded_bytes == 8192 && !a.total_bytes && a.eta_seconds == -1);
    download_transfer_details(&a, detail, ARRAY_LEN(detail));
    assert(wcsstr(detail, L"8.0 KB") && !wcsstr(detail, L"left"));
    assert(deliver(&a, "__CHARTER_TRANSFER__\tdownloading\t1\t2\tNaN\tinf\t999999999999999999999\tNA\t\"broken\\q\""));
    assert(a.percent == 50 && a.bytes_per_second == 0 && a.eta_seconds == -1 && a.playlist_index == 0);
    assert(!wcscmp(a.title, L"Song C"));
    assert(!deliver(&a, "__CHARTER_ITEM__\t1"));
    const char *progress = "__CHARTER_TRANSFER__\tdownloading\t1\t2\t1\t1\t2\t3\t\"Song C\"";
    a.last_progress_update = GetTickCount64();
    post_utf8_line(&a, progress, (int)strlen(progress));
    assert(!apply_messages());

    FILE *records = _wfopen(argv[1], L"rb");
    assert(records);
    char line[16384];
    int transfers = 0, saved = 0;
    while (fgets(line, sizeof(line), records)) {
        if (strstr(line, "__CHARTER_TRANSFER__")) ++transfers;
        if (strstr(line, "__CHARTER_SAVED__")) ++saved;
        deliver(&a, line);
    }
    fclose(records);
    assert(transfers && saved && a.phase == DOWNLOAD_SAVED && a.percent == 100);
    assert(wcsstr(a.title, L"Fixture \x65e5\x672c") && a.playlist_index == 3 && a.playlist_total == 3);
    assert(a.downloaded_bytes == a.total_bytes && a.total_bytes == 960044);
    assert(b.percent == 25 && !wcscmp(b.title, L"Song B"));
    forget_download_job(&a); forget_download_job(&b);
    DestroyWindow(g_main);
    puts("Passed: concurrent per-song progress, Unicode titles, bytes/speed/ETA, playlist resets, processing vs completion, unknown totals, throttling, and real yt-dlp output.");
    return 0;
}
