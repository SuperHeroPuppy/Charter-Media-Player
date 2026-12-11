/* One Now Playing card, rendered to either a preview window or an OBS image. */
#define STREAMER_WIDTH 540
#define STREAMER_HEIGHT 100

static wchar_t g_streamer_image_path[MAX_PATH * 4];
static BOOL g_streamer_image_dirty;
static ULONGLONG g_streamer_next_update;
static BOOL g_camera_dirty;

static void streamer_source_changed(void) {
    if (g_streamer_source) InvalidateRect(g_streamer_source, NULL, FALSE);
    if (g_streamer_enabled) g_streamer_image_dirty = TRUE;
    g_camera_dirty = TRUE;
}

static void paint_streamer_card(HDC dc, RECT client, BOOL show_track) {
    HBRUSH background = CreateSolidBrush(C_BG);
    FillRect(dc, &client, background);
    DeleteObject(background);
    paint_compact_track(dc, client, L"", show_track);
}

#include "camera_output.inc.c"

static BOOL write_streamer_image(BOOL show_track) {
    if (!g_streamer_image_path[0]) {
        if (!g_app_data_root[0] ||
            swprintf(g_streamer_image_path, ARRAY_LEN(g_streamer_image_path),
                      L"%ls\\Streamer Source.bmp", g_app_data_root) < 0) {
            g_streamer_image_path[0] = L'\0';
            return FALSE;
        }
    }
    wchar_t temporary[ARRAY_LEN(g_streamer_image_path) + 4];
    swprintf(temporary, ARRAY_LEN(temporary), L"%ls.tmp", g_streamer_image_path);
    RECT card = {0, 0, S(STREAMER_WIDTH), S(STREAMER_HEIGHT)};
    DWORD stride = ((DWORD)card.right * 3 + 3) & ~3u;
    BITMAPINFO info = {0};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = card.right;
    info.bmiHeader.biHeight = card.bottom;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 24;
    info.bmiHeader.biSizeImage = stride * (DWORD)card.bottom;
    void *pixels = NULL;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bitmap = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, NULL, 0) : NULL;
    BOOL saved = FALSE;
    if (bitmap) {
        HGDIOBJ previous = SelectObject(dc, bitmap);
        paint_streamer_card(dc, card, show_track);
        GdiFlush();
        SelectObject(dc, previous);

        BITMAPFILEHEADER header = {0};
        header.bfType = 0x4d42; /* BM */
        header.bfOffBits = sizeof(header) + sizeof(info.bmiHeader);
        header.bfSize = header.bfOffBits + info.bmiHeader.biSizeImage;
        HANDLE file = CreateFileW(temporary, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                                   FILE_ATTRIBUTE_NORMAL, NULL);
        if (file != INVALID_HANDLE_VALUE) {
            DWORD written;
            saved = WriteFile(file, &header, sizeof(header), &written, NULL) &&
                    written == sizeof(header) &&
                    WriteFile(file, &info.bmiHeader, sizeof(info.bmiHeader), &written, NULL) &&
                    written == sizeof(info.bmiHeader) &&
                    WriteFile(file, pixels, info.bmiHeader.biSizeImage, &written, NULL) &&
                    written == info.bmiHeader.biSizeImage;
            /* OBS's Image source compares modification times in whole seconds.
               Even a stop or restart in the same second must change the time. */
            ULARGE_INTEGER stamp, previous_stamp;
            FILETIME modified;
            GetSystemTimeAsFileTime(&modified);
            stamp.LowPart = modified.dwLowDateTime;
            stamp.HighPart = modified.dwHighDateTime;
            WIN32_FILE_ATTRIBUTE_DATA current;
            if (GetFileAttributesExW(g_streamer_image_path, GetFileExInfoStandard, &current)) {
                previous_stamp.LowPart = current.ftLastWriteTime.dwLowDateTime;
                previous_stamp.HighPart = current.ftLastWriteTime.dwHighDateTime;
                if (stamp.QuadPart / 10000000ULL <= previous_stamp.QuadPart / 10000000ULL)
                    stamp.QuadPart = previous_stamp.QuadPart + 10000000ULL;
            }
            modified.dwLowDateTime = stamp.LowPart;
            modified.dwHighDateTime = stamp.HighPart;
            if (saved) saved = SetFileTime(file, NULL, NULL, &modified);
            CloseHandle(file);
            if (saved) saved = MoveFileExW(temporary, g_streamer_image_path, MOVEFILE_REPLACE_EXISTING);
            if (!saved) DeleteFileW(temporary);
        }
        DeleteObject(bitmap);
    }
    if (dc) DeleteDC(dc);
    return saved;
}

static void streamer_tick(void) {
    camera_output_tick();
    if (!g_streamer_image_dirty || GetTickCount64() < g_streamer_next_update) return;
    g_streamer_image_dirty = !write_streamer_image(g_streamer_enabled);
    g_streamer_next_update = GetTickCount64() + 1000;
}

static BOOL start_streamer_source(void) {
    if ((!g_streamer_enabled || !file_exists(g_streamer_image_path)) &&
        !write_streamer_image(TRUE)) {
        MessageBoxW(g_main, L"Charter could not create the Streamer Source image.",
                    APP_TITLE, MB_OK | MB_ICONERROR);
        return FALSE;
    }
    if (!g_streamer_enabled) {
        g_streamer_enabled = TRUE;
        g_streamer_image_dirty = FALSE;
        g_streamer_next_update = GetTickCount64() + 1000;
        mark_player_preferences_dirty();
    }
    return TRUE;
}

static void stop_streamer_source(void) {
    if (g_streamer_source) DestroyWindow(g_streamer_source);
    if (g_streamer_enabled) {
        g_streamer_enabled = FALSE;
        mark_player_preferences_dirty();
    }
    /* Replace the last track with the idle card so existing OBS scenes can
       keep referencing the same file when the source starts again. */
    if (g_streamer_image_path[0])
        g_streamer_image_dirty = !write_streamer_image(FALSE);
}

static LRESULT CALLBACK streamer_source_proc(HWND hwnd, UINT message,
                                             WPARAM wParam, LPARAM lParam) {
    RECT client;
    switch (message) {
        case WM_CREATE:
            apply_windows_11_window_style(hwnd);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            CGapiPaint frame;
            if (cgapi_paint_begin(&frame, hwnd)) {
                GetClientRect(hwnd, &client);
                paint_streamer_card(cgapi_paint_dc(&frame), client, TRUE);
                cgapi_paint_end(&frame);
            }
            return 0;
        }
        case WM_PRINTCLIENT:
            GetClientRect(hwnd, &client);
            paint_streamer_card((HDC)wParam, client, TRUE);
            return 0;
        case WM_DESTROY:
            g_streamer_source = NULL;
            return 0;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

static void show_streamer_source(void) {
    if (!start_streamer_source()) return;
    if (!g_streamer_source) {
        DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
        DWORD ex_style = WS_EX_APPWINDOW;
        RECT bounds = {0, 0, S(STREAMER_WIDTH), S(STREAMER_HEIGHT)};
        AdjustWindowRectExForDpi(&bounds, style, FALSE, ex_style, g_dpi);
        /* Keep the preview independently selectable when Charter is in the tray. */
        g_streamer_source = CreateWindowExW(ex_style, STREAMER_CLASS, STREAMER_TITLE,
            style, CW_USEDEFAULT, CW_USEDEFAULT, bounds.right - bounds.left,
            bounds.bottom - bounds.top, NULL, NULL, g_instance, NULL);
        if (!g_streamer_source) {
            MessageBoxW(g_main, L"Charter could not open the Streamer Source preview.",
                        APP_TITLE, MB_OK | MB_ICONERROR);
            return;
        }
    }
    ShowWindow(g_streamer_source, IsIconic(g_streamer_source) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(g_streamer_source);
}

static BOOL copy_streamer_image_path(void) {
    size_t bytes = (wcslen(g_streamer_image_path) + 1) * sizeof(wchar_t);
    HGLOBAL text = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!text) return FALSE;
    void *destination = GlobalLock(text);
    BOOL copied = FALSE;
    if (destination) {
        memcpy(destination, g_streamer_image_path, bytes);
        GlobalUnlock(text);
        if (OpenClipboard(g_main)) {
            copied = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, text);
            CloseClipboard();
        }
    }
    if (!copied) GlobalFree(text);
    return copied;
}

static HMENU create_streamer_menu(void) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return NULL;
    AppendMenuW(menu, MF_STRING, ID_STREAMER_PREVIEW, L"Open preview for window sharing");
    BOOL has_camera = camera_registered();
    AppendMenuW(menu, MF_STRING, ID_STREAMER_CAMERA,
                has_camera ? L"Disable virtual camera" : L"Enable virtual camera");
    AppendMenuW(menu, MF_STRING, ID_STREAMER_COPY_PATH, L"Copy OBS Image path");
    AppendMenuW(menu, MF_STRING | (g_streamer_enabled || has_camera ? 0 : MF_GRAYED),
                ID_STREAMER_STOP, L"Stop Streamer Source");
    return menu;
}

static void handle_streamer_menu(UINT choice) {
    if (choice == ID_STREAMER_PREVIEW) {
        show_streamer_source();
    } else if (choice == ID_STREAMER_CAMERA) {
        toggle_camera_output();
    } else if (choice == ID_STREAMER_COPY_PATH) {
        if (!start_streamer_source()) return;
        BOOL copied = copy_streamer_image_path();
        MessageBoxW(g_main, copied
            ? L"Path copied. Add an Image source in OBS and paste the path into Image File."
            : L"Charter could not copy the image path. Try again.",
            STREAMER_TITLE, MB_OK | (copied ? MB_ICONINFORMATION : MB_ICONWARNING));
    } else if (choice == ID_STREAMER_STOP) {
        stop_streamer_source();
        if (camera_registered()) toggle_camera_output();
    }
}
