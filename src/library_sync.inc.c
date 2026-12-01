/* One-time local transfer. Discovery never advertises the pairing code. */

#define WM_APP_SYNC_STATUS (WM_APP + 87)
#ifndef SYNC_PORT
#define SYNC_PORT 43741
#endif
#ifndef SYNC_DISCOVERY_PORT
#define SYNC_DISCOVERY_PORT 43742
#endif
#define SYNC_MAGIC "CHARTER_SYNC_1\n"
#define SYNC_DISCOVER "CHARTER_DISCOVER_1 "

typedef struct SyncTrack {
    wchar_t *path, *title, *artist, *name;
    ULONGLONG size;
    BOOL video, liked, blacklisted, starred;
} SyncTrack;

static SyncTrack *g_sync_tracks;
static size_t g_sync_count;
static HANDLE g_sync_thread;
static volatile LONG g_sync_cancel;
static volatile LONG g_sync_running;
static wchar_t g_sync_status[256] = L"Bring your Windows library to your phone.";
static wchar_t g_sync_code[7];
static int g_sync_stage;
static SRWLOCK g_sync_socket_lock = SRWLOCK_INIT;
static SOCKET g_sync_client = INVALID_SOCKET;

static void sync_cancel_transfer(void) {
    InterlockedExchange(&g_sync_cancel, 1);
    AcquireSRWLockShared(&g_sync_socket_lock);
    if (g_sync_client != INVALID_SOCKET) shutdown(g_sync_client, SD_BOTH);
    ReleaseSRWLockShared(&g_sync_socket_lock);
}

static void sync_status(int stage, const wchar_t *message) {
    wchar_t *copy = _wcsdup(message);
    if (!copy || !PostMessageW(g_main, WM_APP_SYNC_STATUS, (WPARAM)stage, (LPARAM)copy))
        free(copy);
}

static void sync_free_tracks(void) {
    for (size_t i = 0; i < g_sync_count; ++i) {
        free(g_sync_tracks[i].path);
        free(g_sync_tracks[i].title);
        free(g_sync_tracks[i].artist);
        free(g_sync_tracks[i].name);
    }
    free(g_sync_tracks);
    g_sync_tracks = NULL;
    g_sync_count = 0;
}

static BOOL sync_send(SOCKET socket, const void *data, size_t length) {
    const char *p = (const char *)data;
    while (length && !InterlockedCompareExchange(&g_sync_cancel, 0, 0)) {
        int sent = send(socket, p, (int)min(length, 65536), 0);
        if (sent <= 0) return FALSE;
        p += sent;
        length -= sent;
    }
    return length == 0;
}

static BOOL sync_receive(SOCKET socket, char *out, size_t length) {
    while (length && !InterlockedCompareExchange(&g_sync_cancel, 0, 0)) {
        int got = recv(socket, out, (int)min(length, 64), 0);
        if (got <= 0) return FALSE;
        out += got;
        length -= got;
    }
    return length == 0;
}

static BOOL sync_send_u32(SOCKET socket, uint32_t number) {
    unsigned char bytes[4] = { (unsigned char)(number >> 24),
        (unsigned char)(number >> 16), (unsigned char)(number >> 8),
        (unsigned char)number };
    return sync_send(socket, bytes, sizeof(bytes));
}

static char *sync_utf8(const wchar_t *value) {
    int needed = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
        value ? value : L"", -1, NULL, 0, NULL, NULL);
    if (needed <= 0) return NULL;
    char *out = (char *)malloc((size_t)needed);
    if (out && !WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
            value ? value : L"", -1, out, needed, NULL, NULL)) {
        free(out);
        return NULL;
    }
    return out;
}

static char *sync_json_escape(const wchar_t *value) {
    char *raw = sync_utf8(value);
    if (!raw) return NULL;
    size_t length = strlen(raw), used = 0;
    char *out = (char *)malloc(length * 6 + 1);
    if (!out) { free(raw); return NULL; }
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)raw[i];
        if (c == '"' || c == '\\') { out[used++] = '\\'; out[used++] = (char)c; }
        else if (c < 32) {
            static const char hex[] = "0123456789abcdef";
            out[used++] = '\\'; out[used++] = 'u'; out[used++] = '0';
            out[used++] = '0'; out[used++] = hex[c >> 4]; out[used++] = hex[c & 15];
        } else out[used++] = (char)c;
    }
    out[used] = 0;
    free(raw);
    return out;
}

static uint64_t sync_id(const wchar_t *path) {
    uint64_t hash = UINT64_C(14695981039346656037);
    for (const wchar_t *p = path; *p; ++p) {
        wchar_t c = towlower(*p);
        hash = (hash ^ (unsigned char)c) * UINT64_C(1099511628211);
        hash = (hash ^ (unsigned char)(c >> 8)) * UINT64_C(1099511628211);
    }
    return hash;
}

static char *sync_metadata(const SyncTrack *track) {
    char *name = sync_json_escape(track->name);
    char *title = sync_json_escape(track->title);
    char *artist = sync_json_escape(track->artist);
    if (!name || !title || !artist) {
        free(name); free(title); free(artist); return NULL;
    }
    size_t capacity = strlen(name) + strlen(title) + strlen(artist) + 256;
    char *json = (char *)malloc(capacity);
    if (json) snprintf(json, capacity,
        "{\"id\":\"%016llx\",\"name\":\"%s\",\"title\":\"%s\","
        "\"artist\":\"%s\",\"size\":%llu,\"video\":%s,\"liked\":%s,"
        "\"blacklisted\":%s,\"starred\":%s}",
        (unsigned long long)sync_id(track->path), name, title, artist,
        (unsigned long long)track->size, track->video ? "true" : "false",
        track->liked ? "true" : "false", track->blacklisted ? "true" : "false",
        track->starred ? "true" : "false");
    free(name); free(title); free(artist);
    return json;
}

static uint32_t sync_crc32(uint32_t crc, const unsigned char *data, size_t size) {
    for (size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & (0u - (crc & 1u)));
    }
    return crc;
}

static BOOL sync_send_file(SOCKET client, const SyncTrack *track) {
    FILE *file = _wfopen(track->path, L"rb");
    if (!file) return FALSE;
    unsigned char buffer[65536];
    ULONGLONG remaining = track->size;
    uint32_t crc = UINT32_C(0xffffffff);
    BOOL good = TRUE;
    while (remaining && good && !InterlockedCompareExchange(&g_sync_cancel, 0, 0)) {
        size_t amount = (size_t)min(remaining, sizeof(buffer));
        if (fread(buffer, 1, amount, file) != amount) { good = FALSE; break; }
        crc = sync_crc32(crc, buffer, amount);
        good = sync_send(client, buffer, amount);
        remaining -= amount;
    }
    fclose(file);
    return good && remaining == 0 && sync_send_u32(client, ~crc);
}

static SOCKET sync_discovery_socket(void) {
    SOCKET discovery = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (discovery == INVALID_SOCKET) return INVALID_SOCKET;
    BOOL exclusive = TRUE;
    setsockopt(discovery, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
               (const char *)&exclusive, sizeof(exclusive));
    struct sockaddr_in address = {0};
    address.sin_family = AF_INET;
    address.sin_port = htons(SYNC_DISCOVERY_PORT);
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(discovery, (struct sockaddr *)&address, sizeof(address)) == SOCKET_ERROR) {
        closesocket(discovery);
        return INVALID_SOCKET;
    }
    return discovery;
}

static void sync_answer_discovery(SOCKET discovery) {
    char request[128];
    struct sockaddr_in sender;
    int sender_size = sizeof(sender);
    int length = recvfrom(discovery, request, sizeof(request) - 1, 0,
                          (struct sockaddr *)&sender, &sender_size);
    size_t prefix = strlen(SYNC_DISCOVER);
    if (length != (int)(prefix + 33) || memcmp(request, SYNC_DISCOVER, prefix)) return;
    request[length] = 0;
    for (size_t i = prefix; i < prefix + 32; ++i)
        if (!((request[i] >= '0' && request[i] <= '9') ||
              (request[i] >= 'a' && request[i] <= 'f'))) return;
    if (request[prefix + 32] != '\n') return;
    request[prefix + 32] = 0;
    wchar_t computer[128] = L"Windows computer";
    DWORD count = ARRAY_LEN(computer);
    GetComputerNameW(computer, &count);
    char *name = sync_utf8(computer);
    char reply[512];
    int size = snprintf(reply, sizeof(reply), "CHARTER_HERE_1 %s %d %s\n",
        request + prefix, SYNC_PORT, name ? name : "Windows computer");
    free(name);
    if (size > 0 && size < (int)sizeof(reply))
        sendto(discovery, reply, size, 0, (struct sockaddr *)&sender, sender_size);
}

static DWORD WINAPI sync_worker(LPVOID unused) {
    (void)unused;
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data)) {
        sync_status(4, L"Windows couldn't start the connection. Please try again."); goto done;
    }
    SOCKET server = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (server == INVALID_SOCKET) {
        sync_status(4, L"Charter couldn't start the connection. Please try again."); goto network_done;
    }
    BOOL exclusive = TRUE;
    setsockopt(server, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
               (const char *)&exclusive, sizeof(exclusive));
    struct sockaddr_in address = {0};
    address.sin_family = AF_INET;
    address.sin_port = htons(SYNC_PORT);
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(server, (struct sockaddr *)&address, sizeof(address)) == SOCKET_ERROR ||
        listen(server, 1) == SOCKET_ERROR) {
        sync_status(4, L"Another connection is already open. Close it and try again.");
        closesocket(server); goto network_done;
    }
    wchar_t message[256];
    unsigned int code = 0;
    if (BCryptGenRandom(NULL, (PUCHAR)&code, sizeof(code), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) {
        sync_status(4, L"Charter couldn't create a pairing code. Please try again.");
        closesocket(server); goto network_done;
    }
    code = 100000 + code % 900000;
    swprintf(message, ARRAY_LEN(message), L"%06u", code);
    sync_status(6, message);
    sync_status(0, L"Open Library synchronize in Charter on your phone.");
    SOCKET discovery = sync_discovery_socket();
    SOCKET client = INVALID_SOCKET;
    BOOL completed = FALSE, pairing_failed = FALSE;
    while (!InterlockedCompareExchange(&g_sync_cancel, 0, 0)) {
        fd_set reads; FD_ZERO(&reads); FD_SET(server, &reads);
        if (discovery != INVALID_SOCKET) FD_SET(discovery, &reads);
        struct timeval timeout = {0, 250000};
        int ready = select(0, &reads, NULL, NULL, &timeout);
        if (ready > 0 && discovery != INVALID_SOCKET && FD_ISSET(discovery, &reads))
            sync_answer_discovery(discovery);
        if (ready > 0 && FD_ISSET(server, &reads)) { client = accept(server, NULL, NULL); break; }
        if (ready < 0) break;
    }
    if (discovery != INVALID_SOCKET) closesocket(discovery);
    closesocket(server);
    if (client == INVALID_SOCKET) goto network_done;
    AcquireSRWLockExclusive(&g_sync_socket_lock);
    g_sync_client = client;
    ReleaseSRWLockExclusive(&g_sync_socket_lock);
    DWORD timeout = 1000;
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout, sizeof(timeout));
    setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, (const char *)&timeout, sizeof(timeout));
    if (!sync_send(client, SYNC_MAGIC, strlen(SYNC_MAGIC))) goto client_done;
    sync_status(1, L"Your phone is connected. Enter this code on your phone to begin.");
    char answer[7] = {0};
    BOOL paired = FALSE;
    size_t received = 0;
    ULONGLONG deadline = GetTickCount64() + 120000;
    while (received < 6 && GetTickCount64() < deadline &&
           !InterlockedCompareExchange(&g_sync_cancel, 0, 0)) {
        int got = recv(client, answer + received, (int)(6 - received), 0);
        if (got > 0) { received += (size_t)got; continue; }
        if (got == 0) break;
        if (got < 0 && WSAGetLastError() != WSAETIMEDOUT) break;
    }
    paired = received == 6;
    char expected[7]; snprintf(expected, sizeof(expected), "%06u", code);
    if (!paired || memcmp(answer, expected, 6) != 0) {
        sync_send(client, "NO", 2);
        sync_status(4, L"That code didn't match, or pairing timed out. Try again for a new code.");
        pairing_failed = TRUE;
        goto client_done;
    }
    timeout = 30000;
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout, sizeof(timeout));
    setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, (const char *)&timeout, sizeof(timeout));
    if (!sync_send(client, "OK", 2) || !sync_send_u32(client, (uint32_t)g_sync_count))
        goto client_done;
    for (size_t i = 0; i < g_sync_count && !InterlockedCompareExchange(&g_sync_cancel, 0, 0); ++i) {
        SyncTrack *track = &g_sync_tracks[i];
        swprintf(message, ARRAY_LEN(message), L"Copying %zu of %zu: %.110ls",
            i + 1, g_sync_count, track->title);
        sync_status(2, message);
        char *metadata = sync_metadata(track);
        if (!metadata) break;
        size_t length = strlen(metadata);
        BOOL sent = length <= 65536 && sync_send_u32(client, (uint32_t)length) &&
                    sync_send(client, metadata, length) && sync_send_file(client, track);
        free(metadata);
        char ack;
        if (!sent || !sync_receive(client, &ack, 1) || ack != 'K') break;
        if (i + 1 == g_sync_count) {
            swprintf(message, ARRAY_LEN(message), L"Library synchronize complete: %zu files sent.", g_sync_count);
            sync_status(3, message);
            completed = TRUE;
        }
    }
    if (g_sync_count == 0) {
        sync_status(3, L"Library synchronize complete: no files to send.");
        completed = TRUE;
    }
client_done:
    if (!completed && !pairing_failed && !InterlockedCompareExchange(&g_sync_cancel, 0, 0))
        sync_status(4, L"Transfer stopped early. Check the phone and retry.");
    AcquireSRWLockExclusive(&g_sync_socket_lock);
    g_sync_client = INVALID_SOCKET;
    closesocket(client);
    ReleaseSRWLockExclusive(&g_sync_socket_lock);
network_done:
    WSACleanup();
done:
    if (InterlockedCompareExchange(&g_sync_cancel, 0, 0))
        sync_status(7, L"Synchronization cancelled. Your original library is unchanged.");
    InterlockedExchange(&g_sync_running, 0);
    sync_status(5, L"");
    return 0;
}

static void sync_start_or_stop(void) {
    if (InterlockedCompareExchange(&g_sync_running, 0, 0)) {
        sync_cancel_transfer();
        wcscpy(g_sync_status, L"Stopping Library synchronize...");
        InvalidateRect(g_main, NULL, FALSE);
        return;
    }
    if (g_sync_thread) {
        WaitForSingleObject(g_sync_thread, INFINITE);
        CloseHandle(g_sync_thread); g_sync_thread = NULL;
    }
    sync_free_tracks();
    g_sync_tracks = (SyncTrack *)calloc(g_track_count ? g_track_count : 1, sizeof(SyncTrack));
    if (!g_sync_tracks) { sync_status(4, L"Charter couldn't prepare your library. Please try again."); return; }
    for (size_t i = 0; i < g_track_count; ++i) {
        Track *t = &g_tracks[i];
        if (!t->path || !file_exists(t->path)) continue;
        SyncTrack *copy = &g_sync_tracks[g_sync_count];
        const wchar_t *slash = wcsrchr(t->path, L'\\');
        copy->path = _wcsdup(t->path);
        copy->name = _wcsdup(slash ? slash + 1 : t->path);
        copy->title = _wcsdup(t->title ? t->title : copy->name);
        copy->artist = _wcsdup(t->artist ? t->artist : L"");
        if (!copy->path || !copy->name || !copy->title || !copy->artist) {
            free(copy->path); free(copy->name); free(copy->title); free(copy->artist);
            ZeroMemory(copy, sizeof(*copy));
            sync_free_tracks();
            sync_status(4, L"Charter couldn't prepare your library. Please try again.");
            return;
        }
        WIN32_FILE_ATTRIBUTE_DATA attributes;
        if (!GetFileAttributesExW(t->path, GetFileExInfoStandard, &attributes)) {
            free(copy->path); free(copy->name); free(copy->title); free(copy->artist);
            ZeroMemory(copy, sizeof(*copy));
            continue;
        }
        copy->size = ((ULONGLONG)attributes.nFileSizeHigh << 32) |
                     attributes.nFileSizeLow;
        copy->video = t->is_video;
        copy->liked = t->liked;
        copy->starred = t->starred;
        copy->blacklisted = t->blacklisted;
        ++g_sync_count;
    }
    InterlockedExchange(&g_sync_cancel, 0);
    g_sync_code[0] = 0;
    g_sync_stage = 0;
    wcscpy(g_sync_status, L"Getting ready to connect...");
    InterlockedExchange(&g_sync_running, 1);
    g_sync_thread = CreateThread(NULL, 0, sync_worker, NULL, 0, NULL);
    if (!g_sync_thread) {
        InterlockedExchange(&g_sync_running, 0);
        sync_free_tracks();
        sync_status(4, L"Charter couldn't start the connection. Please try again.");
    }
}

static void sync_stop_for_exit(void) {
    sync_cancel_transfer();
    if (g_sync_thread) {
        WaitForSingleObject(g_sync_thread, 3000);
        CloseHandle(g_sync_thread); g_sync_thread = NULL;
    }
    if (!InterlockedCompareExchange(&g_sync_running, 0, 0)) sync_free_tracks();
}
