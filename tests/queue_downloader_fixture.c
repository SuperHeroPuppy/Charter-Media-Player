/* Local process fixture: no network, codecs, real media, or visible windows. */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static const wchar_t *option(int argc, wchar_t **argv, const wchar_t *name) {
    for (int i = 1; i < argc; ++i)
        if (!wcscmp(argv[i], name)) return i + 1 < argc ? argv[i + 1] : L"";
    return NULL;
}

static void record(char phase, int index) {
    wchar_t path[4096], name[128];
    if (!GetEnvironmentVariableW(L"CHARTER_QUEUE_TEST_LOG", path, 4096) ||
        !GetEnvironmentVariableW(L"CHARTER_QUEUE_TEST_MUTEX", name, 128)) ExitProcess(90);
    HANDLE mutex = CreateMutexW(NULL, FALSE, name);
    WaitForSingleObject(mutex, INFINITE);
    HANDLE file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) ExitProcess(91);
    char text[96];
    int size = snprintf(text, sizeof(text), "%c %d %llu\n", phase, index, (unsigned long long)GetTickCount64());
    DWORD written;
    WriteFile(file, text, (DWORD)size, &written, NULL);
    CloseHandle(file);
    ReleaseMutex(mutex);
    CloseHandle(mutex);
}

int wmain(int argc, wchar_t **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 2) return 80;
    const wchar_t *url = argv[argc - 1];
    if (option(argc, argv, L"--flat-playlist")) {
        const wchar_t *count_at = wcsstr(url, L"count=");
        int count = count_at ? _wtoi(count_at + 6) : 120;
        if (!option(argc, argv, L"--simulate")) return 81;
        for (int index = 1; index <= count; ++index)
            printf("__CHARTER_ENTRY__\t%d\t%d\t\"NA\"\t\"https://www.youtube.com/watch?v=Queue%06d\"\t\"Song %03d \\u65e5\\u672c\"\n",
                index, count, index, index);
        printf("__CHARTER_ENTRY__\t1\t%d\t\"NA\"\t\"https://www.youtube.com/watch?v=Queue000001\"\t\"Duplicate\"\n", count);
        return 0;
    }
    const wchar_t *id = wcsstr(url, L"v=Queue");
    int index = id ? _wtoi(id + 7) : 0;
    const wchar_t *selected = option(argc, argv, L"--playlist-items");
    if (selected) index = _wtoi(selected);
    else if (!option(argc, argv, L"--no-playlist")) return 82;
    if (index < 1) return 83;
    record('S', index);
    printf("__CHARTER_ITEM__\t0\t0\t\"Song %03d\"\n", index);
    printf("__CHARTER_TRANSFER__\tdownloading\t512\t1024\t1024\t1\t0\t0\t\"Song %03d\"\n", index);
    wchar_t slow[8];
    BOOL slow_mode = GetEnvironmentVariableW(L"CHARTER_QUEUE_TEST_SLOW", slow, 8) && slow[0] == L'1';
    Sleep(slow_mode ? 30000 : 70);
    if (index == 37) {
        fprintf(stderr, "ERROR: fixture unavailable song\n");
        record('F', index);
        return 1;
    }
    const wchar_t *folder = option(argc, argv, L"-P");
    const wchar_t *format = option(argc, argv, L"--audio-format");
    if (!folder) return 84;
    wchar_t output[4096];
    swprintf(output, 4096, L"%ls\\result-%03d.txt", folder, index);
    FILE *file = _wfopen(output, L"wb");
    if (!file) return 85;
    char bytes[64];
    int length = WideCharToMultiByte(CP_UTF8, 0, format ? format : L"original", -1,
                                    bytes, sizeof(bytes), NULL, NULL);
    if (length <= 0) return 86;
    fwrite(bytes, 1, (size_t)length - 1, file);
    fclose(file);
    printf("__CHARTER_SAVED__\t0\t0\t\"Song %03d\"\n", index);
    record('F', index);
    return 0;
}
