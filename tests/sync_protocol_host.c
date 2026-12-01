/* Exercise the production transfer worker without opening the application UI. */
#include "../src/charter_internal.h"
#define SYNC_PORT 43751
#define SYNC_DISCOVERY_PORT 43752
static BOOL file_exists(const wchar_t *path) {
    DWORD attributes = GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}
#include "../src/library_sync.inc.c"

static const wchar_t *code_path;
static int result_stage;

static LRESULT CALLBACK test_window(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_APP_SYNC_STATUS) {
        wchar_t *text = (wchar_t *)lParam;
        if (wParam == 6) {
            FILE *file = _wfopen(code_path, L"wb");
            if (file) {
                for (int i = 0; i < 6; ++i) fputc((char)text[i], file);
                fclose(file);
            }
        } else if (wParam == 3 || wParam == 4 || wParam == 7) result_stage = (int)wParam;
        else if (wParam == 5) PostQuitMessage(0);
        free(text);
        return 0;
    }
    if (message == WM_TIMER) { KillTimer(window, wParam); sync_cancel_transfer(); return 0; }
    return DefWindowProcW(window, message, wParam, lParam);
}

int wmain(int argc, wchar_t **argv) {
    if (argc != 4) return 2;
    code_path = argv[2];
    g_instance = GetModuleHandleW(NULL);
    WNDCLASSW window_class = {0};
    window_class.lpfnWndProc = test_window;
    window_class.hInstance = g_instance;
    window_class.lpszClassName = L"CharterSyncProtocolTest";
    if (!RegisterClassW(&window_class)) return 3;
    g_main = CreateWindowExW(0, window_class.lpszClassName, L"", 0,
        0, 0, 0, 0, HWND_MESSAGE, NULL, g_instance, NULL);
    if (!g_main) return 4;
    WIN32_FILE_ATTRIBUTE_DATA attributes;
    if (!GetFileAttributesExW(argv[1], GetFileExInfoStandard, &attributes)) return 5;
    g_sync_count = 1;
    g_sync_tracks = calloc(1, sizeof(SyncTrack));
    g_sync_tracks[0] = (SyncTrack){
        .path = _wcsdup(argv[1]), .title = _wcsdup(L"Pairing test"),
        .artist = _wcsdup(L"Charter"), .name = _wcsdup(L"sample.m4a"),
        .size = ((ULONGLONG)attributes.nFileSizeHigh << 32) | attributes.nFileSizeLow,
        .liked = TRUE, .starred = TRUE
    };
    InterlockedExchange(&g_sync_running, 1);
    g_sync_thread = CreateThread(NULL, 0, sync_worker, NULL, 0, NULL);
    if (!g_sync_thread) return 6;
    BOOL cancel = wcscmp(argv[3], L"cancel") == 0;
    SetTimer(g_main, 1, cancel ? 1000 : 10000, NULL);
    MSG message;
    while (GetMessageW(&message, NULL, 0, 0) > 0) DispatchMessageW(&message);
    WaitForSingleObject(g_sync_thread, 2000);
    CloseHandle(g_sync_thread);
    sync_free_tracks();
    DestroyWindow(g_main);
    int expected = cancel ? 7 : wcscmp(argv[3], L"wrong") == 0 ? 4 : 3;
    return result_stage == expected ? 0 : 7;
}
