/* A private local pipe stands in for Discord; never connects to a real client. */
#define wWinMain charter_unused_app_entry
#include "../src/main.c"
#include <assert.h>

static void reply(HANDLE server, const char *payload) {
    uint32_t header[] = {1, (uint32_t)strlen(payload)};
    DWORD written;
    assert(WriteFile(server, header, sizeof(header), &written, NULL) && written == sizeof(header));
    assert(WriteFile(server, payload, header[1], &written, NULL) && written == header[1]);
}

static void receive(HANDLE server, char *payload, DWORD capacity) {
    DWORD available, read;
    uint32_t header[2];
    assert(PeekNamedPipe(server, NULL, 0, NULL, &available, NULL) && available >= sizeof(header));
    assert(ReadFile(server, header, sizeof(header), &read, NULL) && read == sizeof(header));
    assert(header[0] == 1 && header[1] < capacity && available >= sizeof(header) + header[1]);
    assert(ReadFile(server, payload, header[1], &read, NULL) && read == header[1]);
    payload[read] = 0;
}

static void no_request(HANDLE server) {
    DWORD available;
    assert(PeekNamedPipe(server, NULL, 0, NULL, &available, NULL) && available == 0);
}

static void ack(HANDLE server, ULONGLONG nonce, BOOL error) {
    char response[512];
    snprintf(response, sizeof(response),
        "{ \"data\": {\"evt\":\"ERROR\",\"nonce\":\"nested\",\"details\":\"\\u65e5 title\"},"
        " \"nonce\": \"%llu\", \"cmd\": \"SET_ACTIVITY\", \"evt\": %s }",
        (unsigned long long)nonce, error ? "\"ERROR\"" : "null");
    reply(server, response);
}

static void settle(void) {
    ULONGLONG now = GetTickCount64();
    g_discord_changed_at = now - 500;
    if (g_discord_last_update) g_discord_last_update = now - 1100;
}

int wmain(void) {
    wchar_t pipe_name[128];
    swprintf(pipe_name, ARRAY_LEN(pipe_name), L"\\\\.\\pipe\\Charter-presence-test-%lu", GetCurrentProcessId());
    HANDLE server = CreateNamedPipeW(pipe_name, PIPE_ACCESS_DUPLEX,
        PIPE_TYPE_BYTE | PIPE_WAIT, 1, 65536, 65536, 0, NULL);
    assert(server != INVALID_HANDLE_VALUE);
    g_discord_pipe = CreateFileW(pipe_name, GENERIC_READ | GENERIC_WRITE,
        0, NULL, OPEN_EXISTING, 0, NULL);
    assert(g_discord_pipe != INVALID_HANDLE_VALUE);
    assert(ConnectNamedPipe(server, NULL) || GetLastError() == ERROR_PIPE_CONNECTED);
    g_discord_enabled = TRUE;
    g_discord_last_attempt = GetTickCount64();
    g_is_playing = TRUE;
    set_playing_snapshot_values(L"C:\\A.wav", L"Song A", L"Creator A", FALSE);
    discord_mark_dirty();
    discord_tick();
    no_request(server); /* Handshake must finish before sending activity. */
    reply(server, "{\"data\":{\"evt\":\"ERROR\"}, \"evt\": \"READY\", \"cmd\": \"DISPATCH\"}");
    discord_tick();
    no_request(server); /* Rapid changes are coalesced, not streamed to Discord. */
    settle();
    discord_tick();
    char payload[6144];
    receive(server, payload, sizeof(payload));
    assert(strstr(payload, "Song A") && g_discord_pending_nonce && g_discord_dirty);
    ULONGLONG first = g_discord_pending_nonce;

    set_playing_snapshot_values(L"C:\\B.wav", L"Song B", L"Creator B", FALSE);
    discord_mark_dirty();
    set_playing_snapshot_values(L"C:\\C.wav", L"Song C", L"Creator C", FALSE);
    discord_mark_dirty();
    settle();
    discord_tick();
    no_request(server); /* Only one unconfirmed activity can be in flight. */
    ack(server, first, FALSE);
    discord_tick();
    receive(server, payload, sizeof(payload));
    assert(strstr(payload, "Song C") && !strstr(payload, "Song A") && !strstr(payload, "Song B"));
    ULONGLONG third = g_discord_pending_nonce;
    assert(third != first && g_discord_dirty);

    ack(server, third, TRUE);
    discord_tick();
    no_request(server);
    assert(!g_discord_pending_nonce && g_discord_dirty && g_discord_retry_at > GetTickCount64());
    set_playing_snapshot_values(L"C:\\D.wav", L"Song D", L"Creator D", FALSE);
    discord_mark_dirty();
    settle();
    g_discord_retry_at = GetTickCount64() - 1;
    discord_tick();
    receive(server, payload, sizeof(payload));
    assert(strstr(payload, "Song D") && !strstr(payload, "Song C"));
    ULONGLONG fourth = g_discord_pending_nonce;
    ack(server, first, FALSE); /* An obsolete reply cannot confirm the new song. */
    discord_tick();
    assert(g_discord_pending_nonce == fourth && g_discord_dirty);
    no_request(server);
    ack(server, fourth, FALSE);
    discord_tick();
    assert(!g_discord_pending_nonce && !g_discord_dirty);
    no_request(server);

    g_is_playing = FALSE;
    g_is_paused = TRUE;
    discord_mark_dirty();
    settle();
    discord_tick();
    receive(server, payload, sizeof(payload));
    assert(strstr(payload, "Song D") && strstr(payload, "Paused"));
    /* A lost reply reconnects instead of silently considering an old song current. */
    g_discord_last_update = GetTickCount64() - 6000;
    discord_tick();
    assert(g_discord_pipe == INVALID_HANDLE_VALUE && g_discord_dirty && !g_discord_ready);
    g_discord_enabled = FALSE;
    DisconnectNamedPipe(server);
    CloseHandle(server);

    /* Old decoder completions must not stop or advance the newly selected media. */
    g_playback_generation = 42;
    g_is_paused = FALSE;
    g_is_playing = TRUE;
    wnd_proc(NULL, WM_APP_AUDIO_COMPLETE, 1, 41);
    wnd_proc(NULL, WM_APP_AUDIO_COMPLETE, 0, 41);
    assert(g_is_playing && !g_is_paused && !wcscmp(g_playing_title, L"Song D"));
    puts("Passed: real local RPC frames, handshake, latest-song coalescing, matching confirmations, error retry, lost replies, stale decoder events.");
    return 0;
}
