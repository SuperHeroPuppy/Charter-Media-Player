/* Publish one static I420 frame per Now Playing change. The camera DLL
   supplies the frame clock in each client and reads this mapping only. */
static HANDLE g_camera_mapping;
static CharterCameraFrames *g_camera_frames;

static BOOL camera_registered(void) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, CHARTER_CAMERA_DEVICE_KEY, 0, KEY_QUERY_VALUE,
                      &key) != ERROR_SUCCESS) return FALSE;
    RegCloseKey(key);
    return TRUE;
}

static BOOL locate_camera_library(wchar_t *path, size_t capacity) {
    DWORD count = GetModuleFileNameW(NULL, path, (DWORD)capacity);
    if (!count || count >= capacity) return FALSE;
    wchar_t *name = wcsrchr(path, L'\\');
    if (!name) return FALSE;
    ++name;
    size_t available = capacity - (size_t)(name - path);
    wchar_t version[65];
    DWORD version_bytes = sizeof(version);
    if (RegGetValueW(HKEY_CURRENT_USER, CHARTER_CAMERA_SETTINGS_KEY, L"CameraVersion",
                     RRF_RT_REG_SZ, NULL, version, &version_bytes) == ERROR_SUCCESS &&
        wcslen(version) == 64 && wcsspn(version, L"0123456789abcdefABCDEF") == 64 &&
        swprintf(name, available, L"camera\\%ls\\%ls", version, CHARTER_CAMERA_DLL) >= 0 &&
        file_exists(path))
        return TRUE;
    /* Program-only development builds keep the DLL beside the executable. */
    if (available < ARRAY_LEN(CHARTER_CAMERA_DLL)) return FALSE;
    wcscpy(name, CHARTER_CAMERA_DLL);
    return TRUE;
}

static HRESULT register_camera(BOOL enabled) {
    if (!enabled) {
        LONG device = RegDeleteTreeW(HKEY_CURRENT_USER, CHARTER_CAMERA_DEVICE_KEY);
        LONG cls = RegDeleteTreeW(HKEY_CURRENT_USER, CHARTER_CAMERA_CLASS_KEY);
        if (device != ERROR_SUCCESS && device != ERROR_FILE_NOT_FOUND) return HRESULT_FROM_WIN32(device);
        if (cls != ERROR_SUCCESS && cls != ERROR_FILE_NOT_FOUND) return HRESULT_FROM_WIN32(cls);
        return S_OK;
    }
    wchar_t path[MAX_PATH * 4];
    if (!locate_camera_library(path, ARRAY_LEN(path))) return E_FAIL;
    HMODULE library = LoadLibraryExW(path, NULL,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) return HRESULT_FROM_WIN32(GetLastError());
    union { FARPROC raw; HRESULT (WINAPI *install)(void); } entry;
    entry.raw = GetProcAddress(library, "DllRegisterServer");
    HRESULT result = entry.raw ? entry.install() : HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
    FreeLibrary(library);
    return result;
}

static BOOL start_camera_output(void) {
    if (g_camera_frames) return TRUE;
    g_camera_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE,
        0, sizeof(CharterCameraFrames), CHARTER_CAMERA_MAPPING);
    if (!g_camera_mapping) return FALSE;
    g_camera_frames = (CharterCameraFrames *)MapViewOfFile(
        g_camera_mapping, FILE_MAP_WRITE, 0, 0, sizeof(CharterCameraFrames));
    if (!g_camera_frames) {
        CloseHandle(g_camera_mapping);
        g_camera_mapping = NULL;
        return FALSE;
    }
    InterlockedExchange(&g_camera_frames->active, 0);
    g_camera_dirty = TRUE;
    return TRUE;
}

static void stop_camera_output(void) {
    if (!g_camera_frames) return;
    InterlockedExchange(&g_camera_frames->active, 0);
    UnmapViewOfFile(g_camera_frames);
    CloseHandle(g_camera_mapping);
    g_camera_frames = NULL;
    g_camera_mapping = NULL;
    g_camera_dirty = FALSE;
}

static void camera_write_i420(const BYTE *bitmap) {
    CharterCameraFrames *frame = g_camera_frames;
    /* Announce an odd sequence during the write, including when a new
       producer takes over a mapping still held by an open camera client. */
    LONG writing = (frame->sequence | 1);
    InterlockedExchange(&frame->sequence, writing);
    BYTE *luma = frame->pixels;
    BYTE *chroma_u = frame->pixels + CAMERA_PIXELS;
    BYTE *chroma_v = chroma_u + CAMERA_PIXELS / 4;
    for (int y = 0; y < CAMERA_HEIGHT; y += 2) {
        for (int x = 0; x < CAMERA_WIDTH; x += 2) {
            int r = 0, g = 0, b = 0;
            for (int row = 0; row < 2; ++row) {
                int offset = (y + row) * CAMERA_WIDTH + x;
                for (int col = 0; col < 2; ++col) {
                    const BYTE *pixel = bitmap + (offset + col) * 4;
                    int blue = pixel[0], green = pixel[1], red = pixel[2];
                    luma[offset + col] = (BYTE)((66 * red + 129 * green + 25 * blue + 128) / 256 + 16);
                    r += red; g += green; b += blue;
                }
            }
            int chroma_offset = (y / 2) * (CAMERA_WIDTH / 2) + x / 2;
            chroma_u[chroma_offset] = (BYTE)((-38 * r - 74 * g + 112 * b + 131584) / 1024);
            chroma_v[chroma_offset] = (BYTE)((112 * r - 94 * g - 18 * b + 131584) / 1024);
        }
    }
    frame->heartbeat = GetTickCount();
    InterlockedExchange(&frame->sequence, (LONG)((DWORD)writing + 1));
    InterlockedExchange(&frame->active, 1);
}

static void camera_output_tick(void) {
    if (!g_camera_frames) return;
    if (!g_camera_dirty) {
        g_camera_frames->heartbeat = GetTickCount();
        return;
    }
    BITMAPINFO info = {0};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = CAMERA_WIDTH;
    info.bmiHeader.biHeight = -CAMERA_HEIGHT;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void *pixels = NULL;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bitmap = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, NULL, 0) : NULL;
    if (bitmap) {
        HGDIOBJ previous = SelectObject(dc, bitmap);
        RECT frame = {0, 0, CAMERA_WIDTH, CAMERA_HEIGHT};
        FillRect(dc, &frame, (HBRUSH)GetStockObject(BLACK_BRUSH));
        int card_height = MulDiv(STREAMER_HEIGHT, CAMERA_WIDTH, STREAMER_WIDTH);
        SetMapMode(dc, MM_ANISOTROPIC);
        SetWindowExtEx(dc, S(STREAMER_WIDTH), S(STREAMER_HEIGHT), NULL);
        SetViewportExtEx(dc, CAMERA_WIDTH, card_height, NULL);
        SetViewportOrgEx(dc, 0, (CAMERA_HEIGHT - card_height) / 2, NULL);
        RECT card = {0, 0, S(STREAMER_WIDTH), S(STREAMER_HEIGHT)};
        paint_streamer_card(dc, card, TRUE);
        GdiFlush();
        camera_write_i420((const BYTE *)pixels);
        g_camera_dirty = FALSE;
        SelectObject(dc, previous);
        DeleteObject(bitmap);
    }
    if (dc) DeleteDC(dc);
}

static void toggle_camera_output(void) {
    BOOL enabled = camera_registered();
    HRESULT result = S_OK;
    if (enabled) {
        stop_camera_output();
        result = register_camera(FALSE);
    } else if (!start_camera_output()) {
        result = E_FAIL;
    } else {
        result = register_camera(TRUE);
        if (SUCCEEDED(result)) camera_output_tick();
        else stop_camera_output();
    }
    if (FAILED(result)) {
        wchar_t message[160];
        swprintf(message, ARRAY_LEN(message), L"Charter could not %ls the virtual camera (0x%08lx).",
                 enabled ? L"disable" : L"enable", (unsigned long)result);
        MessageBoxW(g_main, message, STREAMER_TITLE, MB_OK | MB_ICONERROR);
    } else if (!enabled) {
        MessageBoxW(g_main, L"Select Charter Streamer Camera in Discord's camera settings.",
                    STREAMER_TITLE, MB_OK | MB_ICONINFORMATION);
    }
}
