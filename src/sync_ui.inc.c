/* Pairing stays in a focused, themed window instead of a system message box. */
#define SYNC_DIALOG_CLASS L"CharterLibrarySyncDialog"
#define ID_SYNC_ACTION 6401

static HWND g_sync_window;
static HFONT g_sync_code_font;

static void sync_update_dialog(void) {
    if (!g_sync_window) return;
    HWND action = GetDlgItem(g_sync_window, ID_SYNC_ACTION);
    cgapi_set_text(action, g_sync_stage == 4 ? L"Try again" :
        g_sync_stage == 3 ? L"Done" : g_sync_stage == 7 ? L"Close" : L"Cancel");
    EnableWindow(action, g_sync_stage != 4 ||
        !InterlockedCompareExchange(&g_sync_running, 0, 0));
    InvalidateRect(g_sync_window, NULL, FALSE);
}

static void sync_handle_status(int stage, wchar_t *message) {
    if (stage == 6 && message) {
        wcsncpy(g_sync_code, message, ARRAY_LEN(g_sync_code) - 1);
        g_sync_code[ARRAY_LEN(g_sync_code) - 1] = 0;
    } else if (stage != 5 && message) {
        g_sync_stage = stage;
        wcsncpy(g_sync_status, message, ARRAY_LEN(g_sync_status) - 1);
        g_sync_status[ARRAY_LEN(g_sync_status) - 1] = 0;
    }
    free(message);
    sync_update_dialog();
    InvalidateRect(g_main, NULL, FALSE);
}

static LRESULT CALLBACK sync_dialog_proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_CREATE: {
            g_sync_window = hwnd;
            BOOL dark = !g_theme_is_light;
            DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
            g_sync_code_font = CreateFontW(-S(68), 0, 0, 0, FW_SEMIBOLD,
                FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH, L"Consolas");
            CreateWindowExW(0, BUTTON_CLASS, L"Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                S(190), S(350), S(160), S(38), hwnd, (HMENU)(INT_PTR)ID_SYNC_ACTION,
                g_instance, NULL);
            return 0;
        }
        case WM_SIZE: {
            RECT client;
            GetClientRect(hwnd, &client);
            MoveWindow(GetDlgItem(hwnd, ID_SYNC_ACTION),
                (client.right - S(160)) / 2, client.bottom - S(58), S(160), S(38), TRUE);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            CGapiPaint frame;
            if (!cgapi_paint_begin(&frame, hwnd)) return 0;
            HDC dc = cgapi_paint_dc(&frame);
            RECT client;
            GetClientRect(hwnd, &client);
            HBRUSH background = CreateSolidBrush(C_BG);
            FillRect(dc, &client, background);
            DeleteObject(background);
            const wchar_t *title = g_sync_stage == 1 ? L"Enter this code on your phone" :
                g_sync_stage == 2 ? L"Copying your library" :
                g_sync_stage == 3 ? L"Your library is ready" :
                g_sync_stage == 4 ? L"Let's try that again" :
                g_sync_stage == 7 ? L"Synchronization cancelled" : L"Waiting for connection";
            RECT heading = {S(24), S(24), client.right - S(24), S(62)};
            cgapi_draw_text(dc, title, heading, g_font_title, C_TEXT,
                            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            RECT hint = {S(34), S(72), client.right - S(34), S(118)};
            cgapi_draw_text(dc, L"Open Charter on your phone, then go to Settings > Library synchronize.",
                hint, g_font_body, C_TEXT_DIM, DT_CENTER | DT_TOP | DT_WORDBREAK);
            RECT card = {S(36), S(130), client.right - S(36), S(246)};
            cgapi_fill_round_rect(dc, card, S(12), C_CARD);
            cgapi_stroke_round_rect(dc, card, S(12), C_BORDER);
            if (g_sync_stage <= 1) {
                wchar_t code[16] = L"...";
                if (wcslen(g_sync_code) == 6)
                    swprintf(code, ARRAY_LEN(code), L"%.3ls %.3ls", g_sync_code, g_sync_code + 3);
                cgapi_draw_text(dc, code, card, g_sync_code_font, C_ACCENT,
                    DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            } else cgapi_draw_text(dc, g_sync_stage == 2 ? L"Copying..." :
                g_sync_stage == 3 ? L"All done" : g_sync_stage == 4 ? L"Connection stopped" : L"Cancelled",
                card, g_font_title, g_sync_stage == 4 ? C_TEXT : C_ACCENT,
                DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            RECT status = {S(30), S(258), client.right - S(30), S(306)};
            cgapi_draw_text(dc, g_sync_status, status, g_font_body, C_TEXT,
                DT_CENTER | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS);
            RECT note = {S(30), S(310), client.right - S(30), S(356)};
            cgapi_draw_text(dc, L"Use the same Wi-Fi. For a cable connection, turn on USB tethering on your phone.",
                note, g_font_small, C_TEXT_DIM, DT_CENTER | DT_TOP | DT_WORDBREAK);
            cgapi_paint_end(&frame);
            return 0;
        }
        case WM_COMMAND:
            if (LOWORD(wParam) == ID_SYNC_ACTION && HIWORD(wParam) == BN_CLICKED) {
                if (g_sync_stage == 4 && !InterlockedCompareExchange(&g_sync_running, 0, 0)) {
                    sync_start_or_stop();
                    sync_update_dialog();
                } else SendMessageW(hwnd, WM_CLOSE, 0, 0);
                return 0;
            }
            if (LOWORD(wParam) == IDCANCEL) { SendMessageW(hwnd, WM_CLOSE, 0, 0); return 0; }
            break;
        case WM_CLOSE:
            if (InterlockedCompareExchange(&g_sync_running, 0, 0))
                sync_cancel_transfer();
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (g_sync_code_font) DeleteObject(g_sync_code_font);
            g_sync_code_font = NULL;
            g_sync_window = NULL;
            EnableWindow(g_main, TRUE);
            SetForegroundWindow(g_main);
            return 0;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

static void sync_show_dialog(void) {
    if (g_sync_window) { SetForegroundWindow(g_sync_window); return; }
    RECT bounds = {0, 0, S(560), S(430)};
    DWORD style = WS_CAPTION | WS_SYSMENU | WS_POPUP | WS_CLIPCHILDREN;
    AdjustWindowRectEx(&bounds, style, FALSE, WS_EX_DLGMODALFRAME);
    HWND dialog = CreateWindowExW(WS_EX_DLGMODALFRAME, SYNC_DIALOG_CLASS,
        L"Connect your phone", style, CW_USEDEFAULT, CW_USEDEFAULT,
        bounds.right - bounds.left, bounds.bottom - bounds.top,
        g_main, NULL, g_instance, NULL);
    if (!dialog) return;
    if (!InterlockedCompareExchange(&g_sync_running, 0, 0)) sync_start_or_stop();
    RECT parent;
    GetWindowRect(g_main, &parent);
    int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
    SetWindowPos(dialog, HWND_TOP, parent.left + (parent.right - parent.left - width) / 2,
        parent.top + (parent.bottom - parent.top - height) / 2,
        0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
    EnableWindow(g_main, FALSE);
    sync_update_dialog();
    SetFocus(GetDlgItem(dialog, ID_SYNC_ACTION));
}
