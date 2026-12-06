/* Audio engine, Discord presence transport, and playback controls. */

typedef struct WaveBufferSlot {
    WAVEHDR header;
    BYTE *data;
    DWORD bytes;
    BOOL prepared;
} WaveBufferSlot;

typedef struct PlaybackThreadArgs {
    wchar_t *path;
    LONGLONG start_position;
    BOOL video_audio;
    LONG video_generation;
    LONG generation;
} PlaybackThreadArgs;

static BOOL g_discord_ready;
static ULONGLONG g_discord_pending_nonce;
static ULONGLONG g_discord_sent_revision;
static ULONGLONG g_discord_retry_at;
static const wchar_t *discord_presence_status(void);

static void free_audio_outputs(void) {
    g_audio_output_count = 0;
}

static void enumerate_audio_outputs(void) {
    free_audio_outputs();
    if (g_output) SendMessageW(g_output, CB_RESETCONTENT, 0, 0);

    ZeroMemory(&g_audio_outputs[0], sizeof(g_audio_outputs[0]));
    wcsncpy(g_audio_outputs[0].name, L"System default", ARRAY_LEN(g_audio_outputs[0].name) - 1);
    g_audio_outputs[0].device_id = WAVE_MAPPER;
    g_audio_output_count = 1;
    if (g_output) SendMessageW(g_output, CB_ADDSTRING, 0, (LPARAM)g_audio_outputs[0].name);

    UINT count = waveOutGetNumDevs();
    for (UINT i = 0; i < count && g_audio_output_count < (int)ARRAY_LEN(g_audio_outputs); ++i) {
        WAVEOUTCAPSW caps;
        ZeroMemory(&caps, sizeof(caps));
        if (waveOutGetDevCapsW(i, &caps, sizeof(caps)) != MMSYSERR_NOERROR) continue;
        AudioOutput *out = &g_audio_outputs[g_audio_output_count];
        ZeroMemory(out, sizeof(*out));
        wcsncpy(out->name, caps.szPname, ARRAY_LEN(out->name) - 1);
        out->device_id = i;
        if (g_output) SendMessageW(g_output, CB_ADDSTRING, 0, (LPARAM)out->name);
        ++g_audio_output_count;
    }
    g_audio_output_index = 0;
    for (int i = 0; i < g_audio_output_count; ++i) {
        if (_wcsicmp(g_audio_outputs[i].name, g_audio_output_preference) == 0) {
            g_audio_output_index = i;
            break;
        }
    }
    if (g_output) SendMessageW(g_output, CB_SETCURSEL, g_audio_output_index, 0);
}

static void apply_player_volume(void) {
    DWORD channel = (DWORD)MulDiv(max(0, min(100, g_volume_percent)), 0xFFFF, 100);
    DWORD packed = channel | (channel << 16);
    EnterCriticalSection(&g_audio_lock);
    if (g_waveout) waveOutSetVolume(g_waveout, packed);
    LeaveCriticalSection(&g_audio_lock);
    if (g_video_player) IMFPMediaPlayer_SetVolume(
        g_video_player,
        g_video_uses_custom_audio
            ? 0.0f
            : (float)max(0, min(100, g_volume_percent)) / 100.0f);
    if (g_child_window) PostMessageW(g_child_window, WM_APP_CHILD_VOLUME,
                                     (WPARAM)g_volume_percent, 0);
}

static void set_player_volume_percent(int value) {
    g_volume_percent = max(0, min(100, value));
    if (g_volume_percent > 0) g_volume_before_mute = g_volume_percent;
    if (g_volume) slider_set_value(g_volume, g_volume_percent);
    if (g_standalone_role == STANDALONE_NONE) mark_player_preferences_dirty();
    apply_player_volume();
    if (g_main) InvalidateRect(g_main, NULL, FALSE);
}

static LONGLONG player_duration_100ns(void) {
    if (g_video_player) {
        PROPVARIANT value;
        PropVariantInit(&value);
        if (SUCCEEDED(IMFPMediaPlayer_GetDuration(g_video_player, &MFP_POSITIONTYPE_100NS, &value))) {
            LONGLONG result = value.vt == VT_I8 ? value.hVal.QuadPart :
                              value.vt == VT_UI8 ? (LONGLONG)value.uhVal.QuadPart : 0;
            PropVariantClear(&value);
            if (result > 0) InterlockedExchange64(&g_player_duration, result);
        } else {
            PropVariantClear(&value);
        }
    }
    return InterlockedCompareExchange64(&g_player_duration, 0, 0);
}

static LONGLONG player_position_100ns(void) {
    if (g_video_player) {
        PROPVARIANT value;
        PropVariantInit(&value);
        if (SUCCEEDED(IMFPMediaPlayer_GetPosition(g_video_player, &MFP_POSITIONTYPE_100NS, &value))) {
            LONGLONG result = value.vt == VT_I8 ? value.hVal.QuadPart :
                              value.vt == VT_UI8 ? (LONGLONG)value.uhVal.QuadPart : 0;
            PropVariantClear(&value);
            if (result >= 0) InterlockedExchange64(&g_player_position, result);
        } else {
            PropVariantClear(&value);
        }
    }
    return InterlockedCompareExchange64(&g_player_position, 0, 0);
}

static void discord_close_pipe(void) {
    if (g_discord_pipe != INVALID_HANDLE_VALUE) {
        CloseHandle(g_discord_pipe);
        g_discord_pipe = INVALID_HANDLE_VALUE;
    }
    g_discord_last_update = 0;
    g_discord_ready = FALSE;
    g_discord_pending_nonce = 0;
    g_discord_retry_at = 0;
}

static BOOL discord_write_all(const void *data, DWORD size) {
    const BYTE *cursor = (const BYTE *)data;
    while (size > 0) {
        DWORD written = 0;
        if (!WriteFile(g_discord_pipe, cursor, size, &written, NULL) || written == 0) return FALSE;
        cursor += written;
        size -= written;
    }
    return TRUE;
}

static BOOL discord_write_frame(uint32_t opcode, const char *payload, uint32_t payload_size) {
    if (g_discord_pipe == INVALID_HANDLE_VALUE) return FALSE;
    uint32_t header[2] = { opcode, payload_size };
    return discord_write_all(header, sizeof(header)) &&
           (payload_size == 0 || discord_write_all(payload, payload_size));
}

static BOOL discord_read_all(void *data, DWORD size) {
    BYTE *cursor = (BYTE *)data;
    while (size > 0) {
        DWORD got = 0;
        if (!ReadFile(g_discord_pipe, cursor, size, &got, NULL) || got == 0) return FALSE;
        cursor += got;
        size -= got;
    }
    return TRUE;
}

/* Only read top-level RPC fields; activity titles may contain the same keys.
   Skip escaped strings without depending on whitespace or field order. */
static BOOL discord_rpc_string(const char *json, const char *key, char *out, size_t capacity) {
    if (!json || !out || !capacity) return FALSE;
    out[0] = 0;
    int depth = 0;
    for (const char *at = json; *at;) {
        if (*at == '{' || *at == '[') { ++depth; ++at; continue; }
        if (*at == '}' || *at == ']') { --depth; ++at; continue; }
        if (*at++ != '"') continue;
        const char *start = at;
        while (*at && *at != '"') {
            if (*at == '\\' && at[1]) ++at;
            ++at;
        }
        if (!*at) return FALSE;
        size_t length = (size_t)(at - start);
        ++at;
        if (depth != 1 || length != strlen(key) || memcmp(start, key, length)) continue;
        while (*at && isspace((unsigned char)*at)) ++at;
        if (*at != ':') continue;
        ++at;
        while (*at && isspace((unsigned char)*at)) ++at;
        if (*at != '"') return FALSE;
        ++at;
        size_t used = 0;
        while (*at && *at != '"') {
            if (*at == '\\' || used + 1 >= capacity) return FALSE;
            out[used++] = *at++;
        }
        out[used] = 0;
        return *at == '"';
    }
    return FALSE;
}

static void discord_handle_response(const char *payload, ULONGLONG now) {
    char command[32], event[32], nonce[32], expected[32];
    if (!discord_rpc_string(payload, "cmd", command, sizeof(command))) return;
    BOOL has_event = discord_rpc_string(payload, "evt", event, sizeof(event));
    if (!strcmp(command, "DISPATCH") && has_event && !strcmp(event, "READY")) {
        g_discord_ready = TRUE;
        discord_mark_dirty();
        discord_set_status(L"Connected to Discord");
        return;
    }
    if (strcmp(command, "SET_ACTIVITY") || !g_discord_pending_nonce ||
        !discord_rpc_string(payload, "nonce", nonce, sizeof(nonce))) return;
    snprintf(expected, sizeof(expected), "%llu", (unsigned long long)g_discord_pending_nonce);
    if (strcmp(nonce, expected)) return;
    g_discord_pending_nonce = 0;
    if (has_event && !strcmp(event, "ERROR")) {
        /* Writing to the pipe is not confirmation that Discord applied it. */
        discord_mark_dirty();
        g_discord_retry_at = now + 2000;
        discord_set_status(L"Discord delayed the update; retrying current playback...");
    } else if (g_discord_sent_revision == g_discord_revision) {
        InterlockedExchange(&g_discord_dirty, 0);
        g_discord_retry_at = 0;
        discord_set_status(discord_presence_status());
    } else {
        InterlockedExchange(&g_discord_dirty, 1);
        discord_set_status(L"Updating Discord with current playback...");
    }
}

static BOOL discord_drain_pipe(void) {
    if (g_discord_pipe == INVALID_HANDLE_VALUE) return FALSE;
    for (int frame_count = 0; frame_count < 12; ++frame_count) {
        uint32_t header[2] = {0, 0};
        DWORD peeked = 0, available = 0;
        if (!PeekNamedPipe(g_discord_pipe, header, sizeof(header), &peeked, &available, NULL))
            return FALSE;
        if (available < sizeof(header) || peeked < sizeof(header)) return TRUE;
        uint32_t payload_size = header[1];
        if (payload_size > 64 * 1024) return FALSE;
        if (available < sizeof(header) + payload_size) return TRUE;

        if (!discord_read_all(header, sizeof(header))) return FALSE;
        char *payload = (char *)calloc(1, (size_t)payload_size + 1);
        if (!payload) return FALSE;
        BOOL ok = payload_size == 0 || discord_read_all(payload, payload_size);
        if (ok && header[0] == 3) ok = discord_write_frame(4, payload, payload_size);
        if (ok && header[0] == 2) ok = FALSE;
        if (ok && header[0] == 1) discord_handle_response(payload, GetTickCount64());
        free(payload);
        if (!ok) return FALSE;
    }
    return TRUE;
}

static size_t discord_json_escape(const wchar_t *source, size_t source_limit,
                                  char *output, size_t output_size) {
    if (!output || output_size == 0) return 0;
    output[0] = '\0';
    if (!source) return 0;
    size_t source_len = wcslen(source);
    if (source_len > source_limit) source_len = source_limit;
    if (source_len > 1024) source_len = 1024;

    char utf8[4096];
    int utf8_len = WideCharToMultiByte(CP_UTF8, 0, source, (int)source_len,
                                       utf8, (int)sizeof(utf8), NULL, NULL);
    if (utf8_len <= 0) return 0;

    size_t used = 0;
    for (int i = 0; i < utf8_len && used + 1 < output_size; ++i) {
        unsigned char c = (unsigned char)utf8[i];
        const char *escape = NULL;
        if (c == '"') escape = "\\\"";
        else if (c == '\\') escape = "\\\\";
        else if (c == '\b') escape = "\\b";
        else if (c == '\f') escape = "\\f";
        else if (c == '\n') escape = "\\n";
        else if (c == '\r') escape = "\\r";
        else if (c == '\t') escape = "\\t";
        if (escape) {
            size_t count = strlen(escape);
            if (used + count >= output_size) break;
            memcpy(output + used, escape, count);
            used += count;
        } else if (c < 0x20) {
            if (used + 6 >= output_size) break;
            int count = snprintf(output + used, output_size - used, "\\u%04x", c);
            if (count <= 0) break;
            used += (size_t)count;
        } else {
            output[used++] = (char)c;
        }
    }
    output[used] = '\0';
    return used;
}

static BOOL discord_send_clear(void) {
    char payload[384];
    unsigned long long nonce = ++g_discord_nonce;
    int count = snprintf(payload, sizeof(payload),
        "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":%lu,\"activity\":null},\"nonce\":\"%llu\"}",
        GetCurrentProcessId(), nonce);
    return count > 0 && (size_t)count < sizeof(payload) &&
           discord_write_frame(1, payload, (uint32_t)count);
}

static void discord_disconnect(BOOL clear_presence) {
    if (g_discord_pipe != INVALID_HANDLE_VALUE && clear_presence) discord_send_clear();
    discord_close_pipe();
}

static BOOL discord_connect(void) {
    g_discord_last_attempt = GetTickCount64();
    for (int i = 0; i < 10; ++i) {
        wchar_t pipe_name[64];
        swprintf(pipe_name, ARRAY_LEN(pipe_name), L"\\\\?\\pipe\\discord-ipc-%d", i);
        HANDLE pipe = CreateFileW(pipe_name, GENERIC_READ | GENERIC_WRITE, 0, NULL,
                                  OPEN_EXISTING, 0, NULL);
        if (pipe == INVALID_HANDLE_VALUE) continue;
        g_discord_pipe = pipe;

        char app_id[64];
        int app_id_len = WideCharToMultiByte(CP_UTF8, 0, g_discord_app_id, -1,
                                             app_id, (int)sizeof(app_id), NULL, NULL);
        if (app_id_len <= 1) {
            discord_close_pipe();
            return FALSE;
        }
        char handshake[160];
        int count = snprintf(handshake, sizeof(handshake),
                             "{\"v\":1,\"client_id\":\"%s\"}", app_id);
        if (count > 0 && (size_t)count < sizeof(handshake) &&
            discord_write_frame(0, handshake, (uint32_t)count)) {
            discord_set_status(L"Connecting to Discord...");
            discord_mark_dirty();
            return TRUE;
        }
        discord_close_pipe();
    }
    discord_set_status(L"Discord is not running; Charter will keep trying.");
    return FALSE;
}

static BOOL discord_media_is_hidden(void) {
    if (!g_discord_hide_blacklisted || !g_playing_path[0] ||
        (!g_is_playing && !g_is_paused)) return FALSE;
    MediaFlagEntry *flags = find_media_flag(g_playing_path);
    if (flags && flags->blacklisted) return TRUE;
    /* Privacy remains in force when the user navigates away from a playlist. */
    for (int i = 0; i < g_playlist_count; i++)
        if (playlist_path_is_blacklisted(&g_playlists[i], g_playing_path)) return TRUE;
    return FALSE;
}

static int discord_build_presence(char *payload, size_t capacity) {
    unsigned long long nonce = ++g_discord_nonce;
    if (discord_media_is_hidden())
        return snprintf(payload, capacity,
            "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":%lu,\"activity\":{"
            "\"type\":2,\"details\":\"Listening to blacklisted song\",\"state\":\"%s\","
            "\"instance\":false}},\"nonce\":\"%llu\"}",
            GetCurrentProcessId(), g_is_paused ? "Paused" : "Charter Media Player", nonce);
    wchar_t state_w[256];
    const wchar_t *details_w = L"Browsing the library";
    wcscpy(state_w, L"Charter Media Player");
    BOOL active_track = g_playing_path[0] && (g_is_playing || g_is_paused);
    if (active_track) {
        details_w = g_playing_title[0] ? g_playing_title : L"Untitled media";
        swprintf(state_w, ARRAY_LEN(state_w),
                 g_is_paused ? L"Paused \x2022 %.180ls" : L"%.180ls",
                 g_playing_artist[0] ? g_playing_artist : L"Unknown artist");
    }

    char details[1024], state[1536];
    discord_json_escape(details_w, 128, details, sizeof(details));
    discord_json_escape(state_w, 128, state, sizeof(state));

    char assets[1536] = "";
    char artwork_url[128];
    if (active_track &&
        discord_youtube_art_url(g_playing_path, artwork_url, sizeof(artwork_url))) {
        snprintf(assets, sizeof(assets),
                 "\"assets\":{\"large_image\":\"%s\",\"large_text\":\"%s\"},",
                 artwork_url, details);
    }

    char timestamps[256] = "";
    if (active_track && g_is_playing) {
        LONGLONG duration = player_duration_100ns();
        LONGLONG position = player_position_100ns();
        if (duration > 0) {
            long long now = (long long)time(NULL);
            long long start = now - max(0LL, position / 10000000LL);
            long long end = start + duration / 10000000LL;
            snprintf(timestamps, sizeof(timestamps),
                     "\"timestamps\":{\"start\":%lld,\"end\":%lld},", start, end);
        }
    }

    return snprintf(payload, capacity,
        "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":%lu,\"activity\":{"
        "\"type\":%d,\"details\":\"%s\",\"state\":\"%s\",%s%s\"instance\":false}},\"nonce\":\"%llu\"}",
        GetCurrentProcessId(), active_track && g_playing_is_video ? 3 : 2,
        details, state, assets, timestamps, nonce);
}

static BOOL discord_send_presence(void) {
    char payload[6144];
    int count = discord_build_presence(payload, sizeof(payload));
    if (count <= 0 || (size_t)count >= sizeof(payload)) return FALSE;
    if (!discord_write_frame(1, payload, (uint32_t)count)) return FALSE;
    g_discord_last_update = GetTickCount64();
    g_discord_pending_nonce = g_discord_nonce;
    g_discord_sent_revision = g_discord_revision;
    discord_set_status(L"Updating Discord with current playback...");
    return TRUE;
}

static const wchar_t *discord_presence_status(void) {
    return discord_media_is_hidden() ? L"Connected - showing generic blacklisted activity" :
        g_playing_path[0] && (g_is_playing || g_is_paused) ? L"Connected - sharing current playback" :
        L"Connected - sharing library activity";
}

static void discord_tick(void) {
    if (!g_discord_enabled) return;
    if (!discord_app_id_valid(g_discord_app_id)) {
        discord_disconnect(FALSE);
        discord_set_status(L"Enter a valid numeric Discord Application ID.");
        return;
    }

    ULONGLONG now = GetTickCount64();
    if (g_discord_pipe == INVALID_HANDLE_VALUE) {
        if (g_discord_last_attempt && now - g_discord_last_attempt < 10000) return;
        if (!discord_connect()) return;
    } else if (!discord_drain_pipe()) {
        discord_close_pipe();
        discord_set_status(L"Discord disconnected; Charter will reconnect.");
        g_discord_last_attempt = now;
        return;
    }

    now = GetTickCount64();
    if ((!g_discord_ready && now - g_discord_last_attempt >= 5000) ||
        (g_discord_pending_nonce && now - g_discord_last_update >= 5000)) {
        discord_close_pipe();
        discord_mark_dirty();
        g_discord_last_attempt = now > 9000 ? now - 9000 : 0;
        discord_set_status(L"Discord did not confirm the update; reconnecting...");
        return;
    }
    if (!g_discord_ready || g_discord_pending_nonce || now < g_discord_retry_at) return;
    if (g_discord_last_update && now - g_discord_last_update < 1000) return;
    /* Coalesce rapid Previous/Next presses into the latest playback snapshot. */
    if (InterlockedCompareExchange(&g_discord_dirty, 0, 0) &&
        now - g_discord_changed_at < 400) return;
    if (InterlockedCompareExchange(&g_discord_dirty, 0, 0) ||
        !g_discord_last_update || now - g_discord_last_update >= 15000) {
        if (!discord_send_presence()) {
            discord_close_pipe();
            discord_set_status(L"Could not update Discord; Charter will retry.");
            g_discord_last_attempt = now;
        }
    }
}

static void release_wave_slot(HWAVEOUT wave, WaveBufferSlot *slot) {
    if (!slot) return;
    if (slot->prepared) {
        waveOutUnprepareHeader(wave, &slot->header, sizeof(slot->header));
        slot->prepared = FALSE;
    }
    free(slot->data);
    slot->data = NULL;
    slot->bytes = 0;
    ZeroMemory(&slot->header, sizeof(slot->header));
}

static BOOL wave_slot_done(const WaveBufferSlot *slot) {
    return !slot->prepared || (slot->header.dwFlags & WHDR_DONE) != 0;
}

static BOOL is_native_audio_extension(const wchar_t *path) {
    const wchar_t *dot = wcsrchr(path, L'.');
    if (!dot) return FALSE;
    static const wchar_t *native[] = {
        L".mp3", L".wav", L".wma", L".m4a", L".aac", L".flac"
    };
    for (size_t i = 0; i < ARRAY_LEN(native); ++i) {
        if (_wcsicmp(dot, native[i]) == 0) return TRUE;
    }
    return FALSE;
}

static BOOL is_m4a_audio_extension(const wchar_t *path) {
    const wchar_t *dot = path ? wcsrchr(path, L'.') : NULL;
    return dot && _wcsicmp(dot, L".m4a") == 0;
}

static BOOL make_compatible_audio_copy(const wchar_t *source, wchar_t *dest, size_t dest_count) {
    refresh_tool_paths();
    if (!g_ffmpeg_path[0]) return FALSE;
    wchar_t temp_root[MAX_PATH * 2] = L"";
    DWORD got = GetTempPathW((DWORD)ARRAY_LEN(temp_root), temp_root);
    if (!got || got >= ARRAY_LEN(temp_root)) return FALSE;
    swprintf(dest, dest_count, L"%lsCharterMedia-%lu-%lu.wav", temp_root,
             GetCurrentProcessId(), GetCurrentThreadId());
    DeleteFileW(dest);

    wchar_t command[MAX_PATH * 14];
    swprintf(command, ARRAY_LEN(command),
             L"\"%ls\" -nostdin -loglevel error -y -i \"%ls\" -vn "
             L"-ac 2 -ar 48000 -c:a pcm_s16le -f wav \"%ls\"",
             g_ffmpeg_path, source, dest);
    return run_process_wait(command) == 0 && file_exists(dest);
}

/* Screen recordings can contain several audio tracks, including silent ones.
   MF's first audio stream is not necessarily the audible/default MP4 track. */
static DWORD choose_audible_video_stream(const wchar_t *path) {
    IMFSourceReader *reader = NULL;
    if (FAILED(MFCreateSourceReaderFromURL(path, NULL, &reader)) || !reader)
        return MF_SOURCE_READER_FIRST_AUDIO_STREAM;

    DWORD audio_streams[32];
    size_t audio_count = 0;
    for (DWORD stream = 0; stream < 32; ++stream) {
        IMFMediaType *native = NULL;
        if (FAILED(IMFSourceReader_GetNativeMediaType(reader, stream, 0, &native)))
            break;
        GUID major = GUID_NULL;
        BOOL audio = SUCCEEDED(IMFMediaType_GetGUID(native, &MF_MT_MAJOR_TYPE, &major)) &&
                     IsEqualGUID(&major, &MFMediaType_Audio);
        IMFMediaType_Release(native);
        if (audio) audio_streams[audio_count++] = stream;
    }
    DWORD chosen = audio_count ? audio_streams[0] : MF_SOURCE_READER_FIRST_AUDIO_STREAM;
    if (audio_count > 1) {
        int best_peak = -1;
        for (size_t i = 0; i < audio_count; ++i) {
            DWORD stream = audio_streams[i];
            IMFSourceReader_SetStreamSelection(reader, MF_SOURCE_READER_ALL_STREAMS, FALSE);
            if (FAILED(IMFSourceReader_SetStreamSelection(reader, stream, TRUE))) continue;
            IMFMediaType *pcm = NULL;
            if (FAILED(MFCreateMediaType(&pcm)) || !pcm) continue;
            IMFMediaType_SetGUID(pcm, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
            IMFMediaType_SetGUID(pcm, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
            HRESULT hr = IMFSourceReader_SetCurrentMediaType(reader, stream, NULL, pcm);
            IMFMediaType_Release(pcm);
            if (FAILED(hr)) continue;
            IMFMediaType *actual = NULL;
            UINT32 bits = 0;
            if (SUCCEEDED(IMFSourceReader_GetCurrentMediaType(reader, stream, &actual))) {
                IMFMediaType_GetUINT32(actual, &MF_MT_AUDIO_BITS_PER_SAMPLE, &bits);
                IMFMediaType_Release(actual);
            }
            PROPVARIANT zero;
            PropVariantInit(&zero);
            zero.vt = VT_I8;
            zero.hVal.QuadPart = 0;
            IMFSourceReader_SetCurrentPosition(reader, &GUID_NULL, &zero);
            PropVariantClear(&zero);

            int peak = 0;
            for (int sample_number = 0; sample_number < 128; ++sample_number) {
                DWORD flags = 0;
                IMFSample *sample = NULL;
                hr = IMFSourceReader_ReadSample(reader, stream, 0, NULL,
                                                &flags, NULL, &sample);
                if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) {
                    if (sample) IMFSample_Release(sample);
                    break;
                }
                if (!sample) continue;
                IMFMediaBuffer *buffer = NULL;
                if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(sample, &buffer))) {
                    BYTE *data = NULL;
                    DWORD capacity = 0, length = 0;
                    if (SUCCEEDED(IMFMediaBuffer_Lock(buffer, &data, &capacity, &length))) {
                        if (bits == 16) {
                            for (DWORD n = 0; n + 1 < length; n += 2) {
                                int value = (short)(data[n] | (data[n + 1] << 8));
                                if (value < 0) value = -value;
                                if (value > peak) peak = value;
                            }
                        } else if (bits == 8) {
                            for (DWORD n = 0; n < length; ++n) {
                                int value = abs((int)data[n] - 128) * 256;
                                if (value > peak) peak = value;
                            }
                        }
                        IMFMediaBuffer_Unlock(buffer);
                    }
                    IMFMediaBuffer_Release(buffer);
                }
                IMFSample_Release(sample);
                if (peak >= 256) break;
            }
            if (peak > best_peak) { best_peak = peak; chosen = stream; }
            if (peak >= 256) break;
        }
    }
    IMFSourceReader_Release(reader);
    return chosen;
}

static HRESULT create_pcm_reader(const wchar_t *path, DWORD audio_stream,
                                 IMFSourceReader **reader_out,
                                 IMFMediaType **requested_out, IMFMediaType **actual_out,
                                 WAVEFORMATEX **wfx_out, UINT32 *wfx_size_out) {
    IMFSourceReader *reader = NULL;
    IMFMediaType *requested = NULL;
    IMFMediaType *actual = NULL;
    WAVEFORMATEX *wfx = NULL;
    UINT32 wfx_size = 0;

    HRESULT hr = MFCreateSourceReaderFromURL(path, NULL, &reader);
    if (FAILED(hr) || !reader) goto failed;
    IMFSourceReader_SetStreamSelection(reader, MF_SOURCE_READER_ALL_STREAMS, FALSE);
    hr = IMFSourceReader_SetStreamSelection(reader, audio_stream, TRUE);
    if (FAILED(hr)) goto failed;
    hr = MFCreateMediaType(&requested);
    if (FAILED(hr) || !requested) goto failed;
    IMFMediaType_SetGUID(requested, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    IMFMediaType_SetGUID(requested, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
    if (is_m4a_audio_extension(path)) {
        /* Stable output avoids devices rejecting low-rate mono AAC recordings. */
        IMFMediaType_SetUINT32(requested, &MF_MT_AUDIO_NUM_CHANNELS, 2);
        IMFMediaType_SetUINT32(requested, &MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
        IMFMediaType_SetUINT32(requested, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        IMFMediaType_SetUINT32(requested, &MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        IMFMediaType_SetUINT32(requested, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 192000);
    }
    hr = IMFSourceReader_SetCurrentMediaType(reader, audio_stream,
                                             NULL, requested);
    if (FAILED(hr) && is_m4a_audio_extension(path)) {
        IMFMediaType_Release(requested);
        requested = NULL;
        hr = MFCreateMediaType(&requested);
        if (FAILED(hr) || !requested) goto failed;
        IMFMediaType_SetGUID(requested, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
        IMFMediaType_SetGUID(requested, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
        hr = IMFSourceReader_SetCurrentMediaType(reader,
            audio_stream, NULL, requested);
    }
    if (FAILED(hr)) goto failed;
    hr = IMFSourceReader_GetCurrentMediaType(reader, audio_stream, &actual);
    if (FAILED(hr) || !actual) goto failed;
    hr = MFCreateWaveFormatExFromMFMediaType(actual, &wfx, &wfx_size,
                                             MFWaveFormatExConvertFlag_Normal);
    if (FAILED(hr) || !wfx) goto failed;

    *reader_out = reader;
    *requested_out = requested;
    *actual_out = actual;
    *wfx_out = wfx;
    *wfx_size_out = wfx_size;
    return S_OK;

failed:
    if (wfx) CoTaskMemFree(wfx);
    if (actual) IMFMediaType_Release(actual);
    if (requested) IMFMediaType_Release(requested);
    if (reader) IMFSourceReader_Release(reader);
    return FAILED(hr) ? hr : E_FAIL;
}

static BOOL pcm_formats_match(const WAVEFORMATEX *a, const WAVEFORMATEX *b) {
    return a && b && a->wFormatTag == b->wFormatTag &&
           a->nChannels == b->nChannels &&
           a->nSamplesPerSec == b->nSamplesPerSec &&
           a->nAvgBytesPerSec == b->nAvgBytesPerSec &&
           a->nBlockAlign == b->nBlockAlign &&
           a->wBitsPerSample == b->wBitsPerSample;
}

static DWORD WINAPI playback_thread_proc(LPVOID param) {
    PlaybackThreadArgs *args = (PlaybackThreadArgs *)param;
    wchar_t *path = args ? args->path : NULL;
    BOOL video_audio = args && args->video_audio;
    LONG video_generation = args ? args->video_generation : 0;
    LONG generation = args ? args->generation : 0;
    LONGLONG start_position = args ? args->start_position : 0;
    wchar_t compatible_path[MAX_PATH * 4] = L"";
    const wchar_t *decode_path = path;
    DWORD audio_stream = MF_SOURCE_READER_FIRST_AUDIO_STREAM;
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    BOOL co_initialized = SUCCEEDED(hr);
    if (co_initialized && video_audio)
        audio_stream = choose_audible_video_stream(path);
    IMFSourceReader *reader = NULL;
    IMFMediaType *requested = NULL;
    IMFMediaType *actual = NULL;
    WAVEFORMATEX *wfx = NULL;
    UINT32 wfx_size = 0;
    HANDLE wave_event = NULL;
    HWAVEOUT wave = NULL;
    WaveBufferSlot slots[5];
    ZeroMemory(slots, sizeof(slots));
    BOOL failed = FALSE;
    BOOL natural_end = FALSE;

    if (!video_audio && !is_native_audio_extension(path) &&
        make_compatible_audio_copy(path, compatible_path, ARRAY_LEN(compatible_path))) {
        decode_path = compatible_path;
    }

    hr = create_pcm_reader(decode_path, audio_stream,
                           &reader, &requested, &actual, &wfx, &wfx_size);
    if (FAILED(hr) && !video_audio && !compatible_path[0] &&
        make_compatible_audio_copy(path, compatible_path, ARRAY_LEN(compatible_path))) {
        decode_path = compatible_path;
        hr = create_pcm_reader(decode_path, audio_stream,
                               &reader, &requested, &actual, &wfx, &wfx_size);
    }
    if (FAILED(hr)) { failed = TRUE; goto done; }

    PROPVARIANT duration;
    PropVariantInit(&duration);
    if (SUCCEEDED(IMFSourceReader_GetPresentationAttribute(reader, MF_SOURCE_READER_MEDIASOURCE,
                                                            &MF_PD_DURATION, &duration)) &&
        duration.vt == VT_UI8) {
        InterlockedExchange64(&g_player_duration, (LONG64)duration.uhVal.QuadPart);
    } else if (duration.vt == VT_I8) {
        InterlockedExchange64(&g_player_duration, (LONG64)duration.hVal.QuadPart);
    }
    PropVariantClear(&duration);

    if (start_position > 0) {
        PROPVARIANT pos;
        PropVariantInit(&pos);
        pos.vt = VT_I8;
        pos.hVal.QuadPart = start_position;
        IMFSourceReader_SetCurrentPosition(reader, &GUID_NULL, &pos);
        PropVariantClear(&pos);
    }

    wave_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!wave_event) { failed = TRUE; goto done; }

    UINT device_id = WAVE_MAPPER;
    if (g_audio_output_index >= 0 && g_audio_output_index < g_audio_output_count)
        device_id = g_audio_outputs[g_audio_output_index].device_id;

    MMRESULT mm = waveOutOpen(&wave, device_id, wfx, (DWORD_PTR)wave_event, 0, CALLBACK_EVENT);
    if (mm != MMSYSERR_NOERROR || !wave) { failed = TRUE; goto done; }

    EnterCriticalSection(&g_audio_lock);
    g_waveout = wave;
    LeaveCriticalSection(&g_audio_lock);
    if (video_audio) {
        DWORD channel = (DWORD)MulDiv(
            max(0, min(100, g_volume_percent)), 0xFFFF, 100);
        waveOutSetVolume(wave, channel | (channel << 16));
    } else {
        apply_player_volume();
    }

    if (video_audio) {
        PostMessageW(g_main, WM_APP_VIDEO_AUDIO_READY, 0, (LPARAM)video_generation);
        HANDLE start_waits[2] = { g_playback_stop_event, g_video_audio_start_event };
        if (WaitForMultipleObjects(2, start_waits, FALSE, INFINITE) != WAIT_OBJECT_0 + 1)
            goto done;
    }
    if (g_is_paused) waveOutPause(wave);

    for (;;) {
        if (WaitForSingleObject(g_playback_stop_event, 0) == WAIT_OBJECT_0) break;
        if (g_is_paused) {
            Sleep(15);
            continue;
        }

        int slot_index = -1;
        for (int i = 0; i < (int)ARRAY_LEN(slots); ++i) {
            if (wave_slot_done(&slots[i])) {
                if (slots[i].prepared) release_wave_slot(wave, &slots[i]);
                slot_index = i;
                break;
            }
        }
        if (slot_index < 0) {
            HANDLE waits[2] = { g_playback_stop_event, wave_event };
            DWORD wr = WaitForMultipleObjects(2, waits, FALSE, 50);
            if (wr == WAIT_OBJECT_0) break;
            continue;
        }

        DWORD flags = 0;
        LONGLONG timestamp = 0;
        IMFSample *sample = NULL;
        hr = IMFSourceReader_ReadSample(reader, audio_stream, 0,
                                        NULL, &flags, &timestamp, &sample);
        if (FAILED(hr)) {
            if (sample) IMFSample_Release(sample);
            failed = TRUE;
            break;
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            if (sample) IMFSample_Release(sample);
            natural_end = TRUE;
            break;
        }
        if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
            IMFMediaType *changed_type = NULL;
            WAVEFORMATEX *changed_wfx = NULL;
            UINT32 changed_size = 0;
            hr = IMFSourceReader_GetCurrentMediaType(
                reader, audio_stream, &changed_type);
            if (SUCCEEDED(hr) && changed_type)
                hr = MFCreateWaveFormatExFromMFMediaType(
                    changed_type, &changed_wfx, &changed_size,
                    MFWaveFormatExConvertFlag_Normal);
            if (FAILED(hr) || !changed_wfx) {
                if (changed_type) IMFMediaType_Release(changed_type);
                if (changed_wfx) CoTaskMemFree(changed_wfx);
                if (sample) IMFSample_Release(sample);
                failed = TRUE;
                break;
            }
            if (!pcm_formats_match(wfx, changed_wfx)) {
                EnterCriticalSection(&g_audio_lock);
                if (g_waveout == wave) g_waveout = NULL;
                waveOutReset(wave);
                for (int i = 0; i < (int)ARRAY_LEN(slots); ++i)
                    release_wave_slot(wave, &slots[i]);
                waveOutClose(wave);
                LeaveCriticalSection(&g_audio_lock);
                wave = NULL;
                mm = waveOutOpen(&wave, device_id, changed_wfx,
                                 (DWORD_PTR)wave_event, 0, CALLBACK_EVENT);
                if (mm != MMSYSERR_NOERROR || !wave) {
                    IMFMediaType_Release(changed_type);
                    CoTaskMemFree(changed_wfx);
                    if (sample) IMFSample_Release(sample);
                    failed = TRUE;
                    break;
                }
                EnterCriticalSection(&g_audio_lock);
                g_waveout = wave;
                LeaveCriticalSection(&g_audio_lock);
                if (video_audio) {
                    DWORD channel = (DWORD)MulDiv(
                        max(0, min(100, g_volume_percent)), 0xFFFF, 100);
                    waveOutSetVolume(wave, channel | (channel << 16));
                } else apply_player_volume();
                if (g_is_paused) waveOutPause(wave);
                CoTaskMemFree(wfx);
                wfx = changed_wfx;
                wfx_size = changed_size;
                IMFMediaType_Release(actual);
                actual = changed_type;
            } else {
                CoTaskMemFree(changed_wfx);
                IMFMediaType_Release(changed_type);
            }
        }
        if (!sample) continue;

        IMFMediaBuffer *buffer = NULL;
        hr = IMFSample_ConvertToContiguousBuffer(sample, &buffer);
        IMFSample_Release(sample);
        if (FAILED(hr) || !buffer) { failed = TRUE; break; }

        BYTE *data = NULL;
        DWORD max_len = 0, cur_len = 0;
        hr = IMFMediaBuffer_Lock(buffer, &data, &max_len, &cur_len);
        if (FAILED(hr) || !data || cur_len == 0) {
            if (SUCCEEDED(hr)) IMFMediaBuffer_Unlock(buffer);
            IMFMediaBuffer_Release(buffer);
            if (FAILED(hr)) failed = TRUE;
            continue;
        }

        WaveBufferSlot *slot = &slots[slot_index];
        slot->data = (BYTE *)malloc(cur_len);
        if (!slot->data) {
            IMFMediaBuffer_Unlock(buffer);
            IMFMediaBuffer_Release(buffer);
            failed = TRUE;
            break;
        }
        memcpy(slot->data, data, cur_len);
        slot->bytes = cur_len;
        IMFMediaBuffer_Unlock(buffer);
        IMFMediaBuffer_Release(buffer);

        ZeroMemory(&slot->header, sizeof(slot->header));
        slot->header.lpData = (LPSTR)slot->data;
        slot->header.dwBufferLength = cur_len;
        mm = waveOutPrepareHeader(wave, &slot->header, sizeof(slot->header));
        if (mm != MMSYSERR_NOERROR) { failed = TRUE; break; }
        slot->prepared = TRUE;
        mm = waveOutWrite(wave, &slot->header, sizeof(slot->header));
        if (mm != MMSYSERR_NOERROR) { failed = TRUE; break; }

        InterlockedExchange64(&g_player_position, timestamp);
    }

    if (natural_end && !failed && WaitForSingleObject(g_playback_stop_event, 0) != WAIT_OBJECT_0) {
        BOOL pending = TRUE;
        while (pending && WaitForSingleObject(g_playback_stop_event, 0) != WAIT_OBJECT_0) {
            pending = FALSE;
            for (int i = 0; i < (int)ARRAY_LEN(slots); ++i) {
                if (slots[i].prepared && !wave_slot_done(&slots[i])) { pending = TRUE; break; }
            }
            if (pending) WaitForSingleObject(wave_event, 30);
        }
        InterlockedExchange64(&g_player_position, player_duration_100ns());
    }

done:
    if (wave) {
        waveOutReset(wave);
        for (int i = 0; i < (int)ARRAY_LEN(slots); ++i) release_wave_slot(wave, &slots[i]);
        EnterCriticalSection(&g_audio_lock);
        if (g_waveout == wave) g_waveout = NULL;
        LeaveCriticalSection(&g_audio_lock);
        waveOutClose(wave);
    } else {
        for (int i = 0; i < (int)ARRAY_LEN(slots); ++i) free(slots[i].data);
    }
    if (wave_event) CloseHandle(wave_event);
    if (wfx) CoTaskMemFree(wfx);
    if (actual) IMFMediaType_Release(actual);
    if (requested) IMFMediaType_Release(requested);
    if (reader) IMFSourceReader_Release(reader);
    if (compatible_path[0]) DeleteFileW(compatible_path);
    free(path);
    free(args);
    if (co_initialized) CoUninitialize();

    InterlockedExchange(&g_playback_failed, failed ? 1 : 0);
    BOOL stopped = !g_playback_stop_event ||
                   WaitForSingleObject(g_playback_stop_event, 0) == WAIT_OBJECT_0;
    if (video_audio && failed && !stopped) {
        PostMessageW(g_main, WM_APP_VIDEO_AUDIO_READY, 1, (LPARAM)video_generation);
    } else if (!video_audio && !stopped) {
        PostMessageW(g_main, WM_APP_AUDIO_COMPLETE, (WPARAM)(failed ? 1 : 0), (LPARAM)generation);
    }
    return 0;
}

static void stop_audio_decode_thread(void) {
    /* A completed worker may already have posted before Skip/Seek stopped it. */
    InterlockedIncrement(&g_playback_generation);
    if (g_playback_stop_event) SetEvent(g_playback_stop_event);
    if (g_video_audio_start_event) SetEvent(g_video_audio_start_event);
    EnterCriticalSection(&g_audio_lock);
    if (g_waveout) waveOutReset(g_waveout);
    LeaveCriticalSection(&g_audio_lock);
    if (g_playback_thread) {
        WaitForSingleObject(g_playback_thread, INFINITE);
        CloseHandle(g_playback_thread);
        g_playback_thread = NULL;
    }
    if (g_playback_stop_event) {
        CloseHandle(g_playback_stop_event);
        g_playback_stop_event = NULL;
    }
    if (g_video_audio_start_event) {
        CloseHandle(g_video_audio_start_event);
        g_video_audio_start_event = NULL;
    }
    EnterCriticalSection(&g_audio_lock);
    g_waveout = NULL;
    LeaveCriticalSection(&g_audio_lock);
}

static BOOL start_audio_decode_thread(const wchar_t *path, LONGLONG start_position,
                                      BOOL video_audio) {
    PlaybackThreadArgs *args = (PlaybackThreadArgs *)calloc(1, sizeof(*args));
    if (!args) return FALSE;
    args->path = dup_wstr(path);
    if (!args->path) {
        free(args);
        return FALSE;
    }
    args->start_position = max(0, start_position);
    args->video_audio = video_audio;
    args->generation = InterlockedIncrement(&g_playback_generation);
    args->video_generation = video_audio
        ? InterlockedIncrement(&g_video_audio_generation) : 0;

    g_playback_stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (video_audio)
        g_video_audio_start_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!g_playback_stop_event || (video_audio && !g_video_audio_start_event)) {
        if (g_playback_stop_event) CloseHandle(g_playback_stop_event);
        if (g_video_audio_start_event) CloseHandle(g_video_audio_start_event);
        g_playback_stop_event = NULL;
        g_video_audio_start_event = NULL;
        free(args->path);
        free(args);
        return FALSE;
    }

    g_playback_thread = CreateThread(NULL, 0, playback_thread_proc, args, 0, NULL);
    if (!g_playback_thread) {
        CloseHandle(g_playback_stop_event);
        if (g_video_audio_start_event) CloseHandle(g_video_audio_start_event);
        g_playback_stop_event = NULL;
        g_video_audio_start_event = NULL;
        free(args->path);
        free(args);
        return FALSE;
    }
    return TRUE;
}

static void start_video_when_ready(void) {
    if (!g_video_player || !g_video_media_ready || !g_video_audio_ready ||
        g_video_start_dispatched)
        return;
    g_video_start_dispatched = TRUE;
    g_video_uses_custom_audio = !g_video_audio_failed;
    apply_player_volume();
    if (g_video_uses_custom_audio && g_video_audio_start_event)
        SetEvent(g_video_audio_start_event);
    if (!g_is_paused) IMFPMediaPlayer_Play(g_video_player);
}

static void release_graph(void) {
    stop_standalone_child();
    if (g_video_player) {
        IMFPMediaPlayer_Stop(g_video_player);
        IMFPMediaPlayer_Shutdown(g_video_player);
        IMFPMediaPlayer_Release(g_video_player);
        g_video_player = NULL;
    }
    if (g_video_fullscreen) set_video_fullscreen(FALSE);
    if (g_video_window) ShowWindow(g_video_window, SW_HIDE);
    if (g_video_seek) slider_set_value(g_video_seek, 0);
    stop_audio_decode_thread();
    g_video_uses_custom_audio = FALSE;
    g_video_media_ready = FALSE;
    g_video_audio_ready = FALSE;
    g_video_audio_failed = FALSE;
    g_video_start_dispatched = FALSE;
    g_video_reached_end = FALSE;
    InterlockedIncrement(&g_video_audio_generation);
}

static void set_playing_snapshot_values(const wchar_t *path, const wchar_t *title,
                                        const wchar_t *artist, BOOL is_video) {
    wcsncpy(g_playing_path, path ? path : L"", ARRAY_LEN(g_playing_path) - 1);
    wcsncpy(g_playing_title, title ? title : L"Untitled media",
            ARRAY_LEN(g_playing_title) - 1);
    wcsncpy(g_playing_artist, artist ? artist : L"Unknown artist",
            ARRAY_LEN(g_playing_artist) - 1);
    g_playing_path[ARRAY_LEN(g_playing_path) - 1] = L'\0';
    g_playing_title[ARRAY_LEN(g_playing_title) - 1] = L'\0';
    g_playing_artist[ARRAY_LEN(g_playing_artist) - 1] = L'\0';
    g_playing_is_video = is_video;
    update_background_tray_icon();
}

static void stop_playback(void) {
    release_graph();
    g_is_playing = FALSE;
    g_is_paused = FALSE;
    g_playing_path[0] = L'\0';
    g_playing_title[0] = L'\0';
    g_playing_artist[0] = L'\0';
    update_background_tray_icon();
    g_external_playback = FALSE;
    InterlockedExchange64(&g_player_position, 0);
    InterlockedExchange64(&g_player_duration, 0);
    if (g_seek) slider_set_value(g_seek, 0);
    discord_mark_dirty();
    if (g_main) {
        RECT rc;
        GetClientRect(g_main, &rc);
        rc.top = g_micro_mode ? 0 : max(0, rc.bottom - S(110));
        InvalidateRect(g_main, &rc, FALSE);
    }
}

static BOOL play_media_path_at(const wchar_t *path, const wchar_t *title,
                               const wchar_t *artist, BOOL is_video,
                               size_t library_index, BOOL external,
                               LONGLONG start_position, BOOL start_paused) {
    if (!path || !path[0]) return FALSE;
    if (!is_video && !is_native_audio_extension(path)) {
        refresh_tool_paths();
        if (!g_ffmpeg_path[0]) {
            g_pending_playback_index = external ? (size_t)-1 : library_index;
            g_pending_playback_position = start_position;
            g_pending_playback_paused = start_paused;
            g_pending_playback_external = external;
            if (external) {
                wcsncpy(g_pending_external_path, path,
                        ARRAY_LEN(g_pending_external_path) - 1);
                g_pending_external_path[ARRAY_LEN(g_pending_external_path) - 1] = L'\0';
            }
            InterlockedExchange(&g_pending_playback, 1);
            InterlockedExchange(&g_pending_need_ffmpeg, 1);
            start_install_tools();
            set_status(L"Preparing Charter's compatibility decoder, then playback will start automatically...");
            return TRUE;
        }
    }
    release_graph();
    g_current_track_index = external ? (size_t)-1 : library_index;
    g_external_playback = external;
    g_is_playing = FALSE;
    g_is_paused = FALSE;

    if (is_video) {
        if (g_standalone_role == STANDALONE_NONE) {
            if (!launch_standalone_player(path, TRUE, g_main,
                                          start_position, start_paused)) {
                g_current_track_index = (size_t)-1;
                g_external_playback = FALSE;
                set_status(L"Charter could not launch the video player.");
                return FALSE;
            }
            g_is_paused = start_paused;
            g_is_playing = !start_paused;
            InterlockedExchange64(&g_player_position, max(0, start_position));
            InterlockedExchange64(&g_player_duration, 0);
            set_playing_snapshot_values(path, title, artist, TRUE);
            set_status(start_paused ? L"Video paused in its player."
                                    : L"Video opened in its own player.");
            discord_mark_dirty();
            return TRUE;
        }
        if (!g_video_window) {
            set_status(L"Charter could not create the in-app video surface.");
            return FALSE;
        }
        wchar_t caption[768];
        swprintf(caption, ARRAY_LEN(caption), L"%ls - Charter Media Player", title);
        SetWindowTextW(g_video_window, caption);
        ShowWindow(g_video_window, SW_SHOW);
        SetForegroundWindow(g_video_window);

        g_video_media_ready = FALSE;
        g_video_audio_ready = FALSE;
        g_video_audio_failed = FALSE;
        g_video_start_dispatched = FALSE;
        g_video_uses_custom_audio = FALSE;

        HRESULT video_hr = MFPCreateMediaPlayer(path, FALSE,
            MFP_OPTION_NONE, &g_video_callback.iface, g_video_surface, &g_video_player);
        if (FAILED(video_hr) || !g_video_player) {
            ShowWindow(g_video_window, SW_HIDE);
            g_video_player = NULL;
            g_current_track_index = (size_t)-1;
            g_external_playback = FALSE;
            set_status(L"Charter could not open this video. The file may use an unavailable codec.");
            return FALSE;
        }
        IMFPMediaPlayer_SetBorderColor(g_video_player, RGB(0, 0, 0));
        IMFPMediaPlayer_SetAspectRatioMode(g_video_player, MFVideoARMode_PreservePicture);
        if (start_position > 0) {
            PROPVARIANT pos;
            PropVariantInit(&pos);
            pos.vt = VT_I8;
            pos.hVal.QuadPart = start_position;
            IMFPMediaPlayer_SetPosition(g_video_player, &MFP_POSITIONTYPE_100NS, &pos);
            PropVariantClear(&pos);
        }
        g_is_paused = start_paused;
        g_is_playing = !start_paused;
        apply_player_volume();
        if (!start_audio_decode_thread(path, start_position, TRUE)) {
            g_video_audio_ready = TRUE;
            g_video_audio_failed = TRUE;
            start_video_when_ready();
        }
        update_video_play_label();
        show_video_controls(TRUE);
        InterlockedExchange64(&g_player_position, max(0, start_position));
        InterlockedExchange64(&g_player_duration, 0);
        wchar_t status[1024];
        swprintf(status, ARRAY_LEN(status), start_paused ? L"Paused %ls" : L"Playing video %ls",
                 title);
        set_status(status);
        set_playing_snapshot_values(path, title, artist, TRUE);
        if (external && g_external_launch && g_main) ShowWindow(g_main, SW_HIDE);
        discord_mark_dirty();
        return TRUE;
    }

    InterlockedExchange64(&g_player_position, max(0, start_position));
    InterlockedExchange64(&g_player_duration, 0);
    InterlockedExchange(&g_playback_failed, 0);
    g_is_paused = start_paused;
    g_is_playing = !start_paused;

    if (!start_audio_decode_thread(path, start_position, FALSE)) {
        g_is_playing = FALSE;
        g_is_paused = FALSE;
        g_current_track_index = (size_t)-1;
        g_external_playback = FALSE;
        set_status(L"Charter could not start the in-app audio engine.");
        return FALSE;
    }

    wchar_t status[1024];
    swprintf(status, ARRAY_LEN(status), start_paused ? L"Paused %ls" : L"Playing %ls",
             title);
    set_status(status);
    set_playing_snapshot_values(path, title, artist, FALSE);
    if (external && g_external_launch) {
        enter_micro_player_mode();
        ShowWindow(g_main, SW_SHOW);
        SetForegroundWindow(g_main);
    }
    discord_mark_dirty();
    return TRUE;
}

static BOOL play_track_index_at(size_t idx, LONGLONG start_position, BOOL start_paused) {
    if (idx >= g_track_count) return FALSE;
    Track *track = &g_tracks[idx];
    return play_media_path_at(track->path, track->title, track->artist,
                              track->is_video, idx, FALSE,
                              start_position, start_paused);
}

static BOOL play_external_media_at(const wchar_t *path, LONGLONG start_position,
                                   BOOL start_paused) {
    if (!path || !file_exists(path) || !is_media_extension(path)) return FALSE;
    wchar_t title[MAX_PATH * 2];
    title_from_filename(base_name(path), title, ARRAY_LEN(title));
    return play_media_path_at(path, title, L"External media",
                              is_video_extension(path), (size_t)-1, TRUE,
                              start_position, start_paused);
}

static void player_seek_to(LONGLONG position) {
    if (!g_playing_path[0]) return;
    LONGLONG duration = player_duration_100ns();
    if (position < 0) position = 0;
    if (duration > 0 && position > duration) position = duration;
    if (g_child_process) {
        if (g_child_window) PostMessageW(g_child_window, WM_APP_CHILD_SEEK,
                                         (WPARAM)position, 0);
        InterlockedExchange64(&g_player_position, position);
        discord_mark_dirty();
        return;
    }
    if (g_video_player) {
        BOOL paused = g_is_paused;
        IMFPMediaPlayer_Pause(g_video_player);
        stop_audio_decode_thread();
        g_video_uses_custom_audio = FALSE;
        g_video_audio_ready = FALSE;
        g_video_audio_failed = FALSE;
        g_video_start_dispatched = FALSE;
        PROPVARIANT pos;
        PropVariantInit(&pos);
        pos.vt = VT_I8;
        pos.hVal.QuadPart = position;
        HRESULT seek_hr = IMFPMediaPlayer_SetPosition(
            g_video_player, &MFP_POSITIONTYPE_100NS, &pos);
        if (SUCCEEDED(seek_hr)) {
            InterlockedExchange64(&g_player_position, position);
            apply_player_volume();
            if (!start_audio_decode_thread(g_playing_path, position, TRUE)) {
                g_video_audio_ready = TRUE;
                g_video_audio_failed = TRUE;
            }
            start_video_when_ready();
            discord_mark_dirty();
        } else {
            g_video_audio_ready = TRUE;
            g_video_audio_failed = TRUE;
            g_video_start_dispatched = TRUE;
            apply_player_volume();
            if (!paused) IMFPMediaPlayer_Play(g_video_player);
        }
        PropVariantClear(&pos);
        return;
    }
    BOOL paused = g_is_paused;
    if (g_external_playback) {
        wchar_t path_copy[MAX_PATH * 4];
        wcsncpy(path_copy, g_playing_path, ARRAY_LEN(path_copy) - 1);
        path_copy[ARRAY_LEN(path_copy) - 1] = L'\0';
        play_external_media_at(path_copy, position, paused);
    } else if (g_current_track_index < g_track_count) {
        play_track_index_at(g_current_track_index, position, paused);
    }
}

static BOOL play_queue_row(int row);
static size_t initial_automatic_track(void);

static void play_selected(void) {
    if (g_queue_view && g_page == PAGE_LIBRARY) {
        int row = ListView_GetNextItem(g_queue_list, -1, LVNI_SELECTED);
        if (row < 0 && ListView_GetItemCount(g_queue_list) > 0) row = 0;
        if (row < 0 || !play_queue_row(row))
            set_status(L"The queue has no playable track selected.");
        return;
    }
    size_t idx = selected_track_index();
    reset_playback_queue(FALSE);
    if (idx == (size_t)-1) {
        idx = initial_automatic_track();
        if (idx == (size_t)-1) {
            set_status(L"No eligible media is available in this library or playlist.");
            return;
        }
    }
    if (play_track_index_at(idx, 0, FALSE))
        append_playback_history(g_tracks[idx].path);
    populate_queue_view();
}

static void pause_resume(void) {
    if (!g_playing_path[0] || (!g_is_playing && !g_is_paused)) {
        if (g_micro_mode && g_micro_media_path[0])
            play_external_media_at(g_micro_media_path, 0, FALSE);
        else
            play_selected();
        return;
    }
    if (g_standalone_role == STANDALONE_VIDEO && g_video_reached_end) {
        wchar_t path[MAX_PATH * 4];
        wcsncpy(path, g_playing_path, ARRAY_LEN(path) - 1);
        path[ARRAY_LEN(path) - 1] = L'\0';
        if (!play_external_media_at(path, 0, FALSE))
            set_status(L"Charter could not restart this video.");
        return;
    }
    if (g_child_process) {
        if (g_child_window) PostMessageW(g_child_window, WM_APP_CHILD_TOGGLE, 0, 0);
        else g_pending_child_toggle = !g_pending_child_toggle;
        g_is_paused = !g_is_paused;
        g_is_playing = !g_is_paused;
        discord_mark_dirty();
        InvalidateRect(g_main, NULL, FALSE);
        return;
    }
    if (g_video_player) {
        if (g_video_start_dispatched) {
            if (g_is_paused) IMFPMediaPlayer_Play(g_video_player);
            else IMFPMediaPlayer_Pause(g_video_player);
            EnterCriticalSection(&g_audio_lock);
            if (g_waveout) {
                if (g_is_paused) waveOutRestart(g_waveout);
                else waveOutPause(g_waveout);
            }
            LeaveCriticalSection(&g_audio_lock);
        }
    } else {
        EnterCriticalSection(&g_audio_lock);
        if (g_waveout) {
            if (g_is_paused) waveOutRestart(g_waveout);
            else waveOutPause(g_waveout);
        }
        LeaveCriticalSection(&g_audio_lock);
    }

    if (g_is_paused) {
        g_is_paused = FALSE;
        g_is_playing = TRUE;
        set_status(L"Playback resumed.");
    } else {
        g_is_paused = TRUE;
        g_is_playing = FALSE;
        set_status(L"Playback paused.");
    }
    if (g_video_player && !g_video_start_dispatched) start_video_when_ready();
    update_video_play_label();
    if (g_video_player && g_is_paused) show_video_controls(TRUE);
    discord_mark_dirty();
    if (g_main) {
        RECT rc;
        GetClientRect(g_main, &rc);
        rc.top = g_micro_mode ? 0 : max(0, rc.bottom - S(110));
        InvalidateRect(g_main, &rc, FALSE);
    }
}

static int current_row_in_list(void) {
    if (g_current_track_index == (size_t)-1) return -1;
    int count = ListView_GetItemCount(g_list);
    for (int row = 0; row < count; ++row) {
        LVITEMW item;
        ZeroMemory(&item, sizeof(item));
        item.mask = LVIF_PARAM;
        item.iItem = row;
        if (ListView_GetItem(g_list, &item) && (size_t)item.lParam == g_current_track_index) return row;
    }
    return -1;
}

static size_t track_index_for_row(int row) {
    int count = ListView_GetItemCount(g_list);
    if (count <= 0 || row < 0 || row >= count) return (size_t)-1;
    LVITEMW item;
    ZeroMemory(&item, sizeof(item));
    item.mask = LVIF_PARAM;
    item.iItem = row;
    if (!ListView_GetItem(g_list, &item)) return (size_t)-1;
    size_t idx = (size_t)item.lParam;
    return idx < g_track_count ? idx : (size_t)-1;
}

static size_t track_index_for_path(const wchar_t *path) {
    if (!path) return (size_t)-1;
    for (size_t i = 0; i < g_track_count; ++i)
        if (g_tracks[i].path && _wcsicmp(g_tracks[i].path, path) == 0)
            return i;
    return (size_t)-1;
}

static void clear_path_array(wchar_t ***paths, size_t *count) {
    if (!paths || !count) return;
    for (size_t i = 0; i < *count; ++i) free((*paths)[i]);
    free(*paths);
    *paths = NULL;
    *count = 0;
}

static BOOL path_in_array(wchar_t **paths, size_t count, const wchar_t *path,
                          size_t start) {
    for (size_t i = start; i < count; ++i)
        if (_wcsicmp(paths[i], path) == 0) return TRUE;
    return FALSE;
}

static size_t remove_path_array_matches(wchar_t **paths, size_t *count,
                                        const wchar_t *path, size_t start) {
    if (!paths || !count) return 0;
    size_t out = start, removed = 0;
    for (size_t i = start; i < *count; ++i) {
        if (_wcsicmp(paths[i], path) == 0) {
            free(paths[i]);
            ++removed;
        } else paths[out++] = paths[i];
    }
    *count = out;
    return removed;
}

static BOOL auto_queue_path_excluded(const wchar_t *path) {
    return path_in_array(g_queue_excluded, g_queue_excluded_count, path, 0);
}

static BOOL enqueue_manual_track(const wchar_t *path, BOOL next) {
    if (!path || !path[0]) return FALSE;
    wchar_t *copy = dup_wstr(path);
    if (!copy) return FALSE;
    wchar_t **items = (wchar_t **)realloc(g_manual_queue,
        (g_manual_queue_count + 1) * sizeof(*items));
    if (!items) { free(copy); return FALSE; }
    g_manual_queue = items;
    if (next && g_manual_queue_count)
        memmove(g_manual_queue + 1, g_manual_queue,
                g_manual_queue_count * sizeof(*g_manual_queue));
    g_manual_queue[next ? 0 : g_manual_queue_count] = copy;
    ++g_manual_queue_count;
    remove_path_array_matches(g_playback_queue, &g_playback_queue_count,
                              path, g_playback_queue_position);
    populate_queue_view();
    return TRUE;
}

static size_t remove_from_current_queue(const wchar_t *path) {
    if (!path || !path[0]) return 0;
    size_t removed = remove_path_array_matches(g_manual_queue,
                                               &g_manual_queue_count, path, 0);
    removed += remove_path_array_matches(g_playback_queue,
                                         &g_playback_queue_count, path,
                                         g_playback_queue_position);
    if (g_playback_history_cursor != (size_t)-1 &&
        g_playback_history_cursor + 1 < g_playback_history_count)
        removed += remove_path_array_matches(g_playback_history,
                                             &g_playback_history_count, path,
                                             g_playback_history_cursor + 1);
    if (!auto_queue_path_excluded(path)) {
        wchar_t *copy = dup_wstr(path);
        wchar_t **items = copy ? (wchar_t **)realloc(g_queue_excluded,
            (g_queue_excluded_count + 1) * sizeof(*items)) : NULL;
        if (items) {
            g_queue_excluded = items;
            g_queue_excluded[g_queue_excluded_count++] = copy;
        } else free(copy);
    }
    populate_queue_view();
    return removed;
}

static BOOL queue_path_is_pending(const wchar_t *path) {
    if (!path || !path[0]) return FALSE;
    if (path_in_array(g_manual_queue, g_manual_queue_count, path, 0)) return TRUE;
    if (g_playback_history_cursor != (size_t)-1 &&
        path_in_array(g_playback_history, g_playback_history_count, path,
                      g_playback_history_cursor + 1)) return TRUE;
    if (auto_queue_path_excluded(path)) return FALSE;
    if (path_in_array(g_playback_queue, g_playback_queue_count,
                      path, g_playback_queue_position)) return TRUE;
    if (g_shuffle_mode != SHUFFLE_OFF &&
        g_playback_queue_position < g_playback_queue_count) return FALSE;
    int count = ListView_GetItemCount(g_list);
    for (int row = 0; row < count; ++row) {
        size_t index = track_index_for_row(row);
        if (index != (size_t)-1 && _wcsicmp(g_tracks[index].path, path) == 0 &&
            index != g_current_track_index &&
            !current_context_path_is_blacklisted(path)) return TRUE;
    }
    return FALSE;
}

static size_t take_next_manual_track(void) {
    while (g_manual_queue_count) {
        wchar_t *path = g_manual_queue[0];
        size_t index = track_index_for_path(path);
        free(path);
        --g_manual_queue_count;
        if (g_manual_queue_count)
            memmove(g_manual_queue, g_manual_queue + 1,
                    g_manual_queue_count * sizeof(*g_manual_queue));
        if (index != (size_t)-1) return index;
    }
    return (size_t)-1;
}

static void reset_playback_queue(BOOL clear_history) {
    clear_path_array(&g_playback_queue, &g_playback_queue_count);
    g_playback_queue_position = 0;
    clear_path_array(&g_queue_excluded, &g_queue_excluded_count);
    if (clear_history) {
        clear_path_array(&g_manual_queue, &g_manual_queue_count);
        clear_path_array(&g_playback_history, &g_playback_history_count);
        g_playback_history_capacity = 0;
        g_playback_history_cursor = (size_t)-1;
    }
}

static BOOL record_playback_history(const wchar_t *path, BOOL prepend) {
    if (!path || !path[0]) return FALSE;
    wchar_t *copy = dup_wstr(path);
    if (!copy) return FALSE;
    if (g_playback_history_count == g_playback_history_capacity) {
        size_t next_capacity = g_playback_history_capacity
            ? g_playback_history_capacity * 2 : 32;
        wchar_t **next = (wchar_t **)realloc(
            g_playback_history, next_capacity * sizeof(wchar_t *));
        if (!next) { free(copy); return FALSE; }
        g_playback_history = next;
        g_playback_history_capacity = next_capacity;
    }
    if (prepend) {
        /* Extending the beginning keeps the starting song and its forward
           history available to Next, rather than creating a new branch. */
        memmove(g_playback_history + 1, g_playback_history,
                g_playback_history_count * sizeof(*g_playback_history));
        g_playback_history[0] = copy;
        ++g_playback_history_count;
        g_playback_history_cursor = 0;
        return TRUE;
    }
    if (g_playback_history_cursor != (size_t)-1 &&
        g_playback_history_cursor + 1 < g_playback_history_count) {
        for (size_t i = g_playback_history_cursor + 1;
             i < g_playback_history_count; ++i)
            free(g_playback_history[i]);
        g_playback_history_count = g_playback_history_cursor + 1;
    }
    g_playback_history[g_playback_history_count++] = copy;
    g_playback_history_cursor = g_playback_history_count - 1;
    return TRUE;
}

static BOOL append_playback_history(const wchar_t *path) {
    return record_playback_history(path, FALSE);
}

static BOOL play_track_and_record(size_t index) {
    if (index >= g_track_count) return FALSE;
    if (!play_track_index_at(index, 0, FALSE)) return FALSE;
    append_playback_history(g_tracks[index].path);
    populate_queue_view();
    return TRUE;
}

static BOOL play_queue_row(int row) {
    if (!g_queue_list || row < 0) return FALSE;
    LVITEMW item = {0};
    item.mask = LVIF_PARAM;
    item.iItem = row;
    if (!ListView_GetItem(g_queue_list, &item) ||
        (size_t)item.lParam >= g_track_count) return FALSE;
    size_t index = (size_t)item.lParam;
    remove_from_current_queue(g_tracks[index].path);
    reset_playback_queue(FALSE);
    if (!play_track_and_record(index)) {
        populate_queue_view();
        return FALSE;
    }
    return TRUE;
}

static BOOL artist_is_unknown(const wchar_t *artist) {
    return !artist || !artist[0] || _wcsicmp(artist, L"Unknown artist") == 0;
}

static const wchar_t *track_artist_key(const Track *track) {
    if (!track) return L"";
    return artist_is_unknown(track->artist) ? track->path : track->artist;
}

static BOOL artists_match(const Track *a, const Track *b) {
    return a && b && _wcsicmp(track_artist_key(a), track_artist_key(b)) == 0;
}

static BOOL build_shuffle_queue(void) {
    clear_path_array(&g_playback_queue, &g_playback_queue_count);
    g_playback_queue_position = 0;
    int count = ListView_GetItemCount(g_list);
    if (count <= 0 || g_shuffle_mode == SHUFFLE_OFF) return FALSE;

    size_t *pool = (size_t *)calloc((size_t)count, sizeof(size_t));
    if (!pool) return FALSE;
    size_t pool_count = 0;
    for (int row = 0; row < count; ++row) {
        size_t index = track_index_for_row(row);
        if (index == (size_t)-1 ||
            current_context_path_is_blacklisted(g_tracks[index].path) ||
            auto_queue_path_excluded(g_tracks[index].path) ||
            path_in_array(g_manual_queue, g_manual_queue_count,
                          g_tracks[index].path, 0) ||
            (g_playing_path[0] && (g_is_playing || g_is_paused) &&
             g_current_track_index < g_track_count && index == g_current_track_index))
            continue;
        pool[pool_count++] = index;
    }
    if (!pool_count) {
        free(pool);
        return FALSE;
    }

    g_playback_queue = (wchar_t **)calloc(pool_count, sizeof(wchar_t *));
    if (!g_playback_queue) {
        free(pool);
        return FALSE;
    }

    if (g_shuffle_mode == SHUFFLE_STANDARD) {
        for (size_t i = pool_count; i > 1; --i) {
            size_t swap = (size_t)(rand() % (int)i);
            size_t temp = pool[i - 1];
            pool[i - 1] = pool[swap];
            pool[swap] = temp;
        }
        for (size_t i = 0; i < pool_count; ++i) {
            wchar_t *path = dup_wstr(g_tracks[pool[i]].path);
            if (path) g_playback_queue[g_playback_queue_count++] = path;
        }
    } else {
        size_t recent[5];
        size_t recent_count = 0;
        for (size_t offset = 0;
             offset < g_playback_history_count && recent_count < ARRAY_LEN(recent);
             ++offset) {
            size_t history_index = g_playback_history_count - 1 - offset;
            size_t track_index = track_index_for_path(g_playback_history[history_index]);
            if (track_index != (size_t)-1) recent[recent_count++] = track_index;
        }
        if (!recent_count && g_current_track_index < g_track_count)
            recent[recent_count++] = g_current_track_index;

        size_t remaining = pool_count;
        while (remaining) {
            int best_score = 99;
            size_t choice = 0;
            size_t equal_best = 0;
            for (size_t i = 0; i < remaining; ++i) {
                Track *candidate = &g_tracks[pool[i]];
                BOOL in_cooldown = FALSE;
                for (size_t r = 0; r < recent_count; ++r) {
                    if (artists_match(candidate, &g_tracks[recent[r]])) {
                        in_cooldown = TRUE;
                        break;
                    }
                }
                BOOL repeats_last = recent_count &&
                    artists_match(candidate, &g_tracks[recent[0]]);
                int score = in_cooldown ? (repeats_last ? 3 : 2) : 0;
                if (score < best_score) {
                    best_score = score;
                    choice = i;
                    equal_best = 1;
                } else if (score == best_score) {
                    ++equal_best;
                    if ((size_t)(rand() % (int)equal_best) == 0) choice = i;
                }
            }
            size_t selected = pool[choice];
            wchar_t *path = dup_wstr(g_tracks[selected].path);
            if (path) g_playback_queue[g_playback_queue_count++] = path;
            if (recent_count < ARRAY_LEN(recent)) ++recent_count;
            for (size_t r = recent_count - 1; r > 0; --r)
                recent[r] = recent[r - 1];
            recent[0] = selected;
            pool[choice] = pool[remaining - 1];
            --remaining;
        }
    }
    free(pool);
    return g_playback_queue_count > 0;
}

static size_t next_queued_track(void) {
    for (;;) {
        if (g_playback_queue_position >= g_playback_queue_count &&
            !build_shuffle_queue())
            return (size_t)-1;
        while (g_playback_queue_position < g_playback_queue_count) {
            const wchar_t *path = g_playback_queue[g_playback_queue_position++];
            size_t index = track_index_for_path(path);
            if (index != (size_t)-1 &&
                !current_context_path_is_blacklisted(g_tracks[index].path) &&
                !auto_queue_path_excluded(g_tracks[index].path))
                return index;
        }
    }
}

static size_t previous_queued_track(void) {
    BOOL rebuilt = FALSE;
    for (;;) {
        /* The unplayed queue is circular around the first selection. Take its
           tail for Previous without consuming Queue next or reshuffling it. */
        while (g_playback_queue_count > g_playback_queue_position) {
            wchar_t *path = g_playback_queue[--g_playback_queue_count];
            size_t index = track_index_for_path(path);
            BOOL eligible = index != (size_t)-1 &&
                index != g_current_track_index &&
                !current_context_path_is_blacklisted(path) &&
                !auto_queue_path_excluded(path) &&
                !path_in_array(g_manual_queue, g_manual_queue_count, path, 0);
            free(path);
            if (eligible) return index;
        }
        if (rebuilt || !build_shuffle_queue()) return (size_t)-1;
        rebuilt = TRUE;
    }
}

static size_t adjacent_eligible_track(int direction) {
    int count = ListView_GetItemCount(g_list);
    if (count <= 0) return (size_t)-1;
    int row = current_row_in_list();
    if (row < 0) row = selected_row();
    for (int checked = 0; checked < count; ++checked) {
        row = row < 0 ? (direction > 0 ? 0 : count - 1)
                      : (row + direction + count) % count;
        size_t index = track_index_for_row(row);
        if (index != (size_t)-1 &&
            !current_context_path_is_blacklisted(g_tracks[index].path) &&
            !auto_queue_path_excluded(g_tracks[index].path))
            return index;
    }
    return (size_t)-1;
}

static size_t previous_automatic_track(void) {
    return g_shuffle_mode == SHUFFLE_OFF
        ? adjacent_eligible_track(-1) : previous_queued_track();
}

static size_t initial_automatic_track(void) {
    if (g_shuffle_mode != SHUFFLE_OFF) return next_queued_track();

    /* Start anywhere in the visible library/playlist. With shuffle off,
       subsequent Next actions continue in the saved media order. */
    size_t choice = (size_t)-1, eligible = 0;
    int rows = ListView_GetItemCount(g_list);
    for (int row = 0; row < rows; ++row) {
        size_t index = track_index_for_row(row);
        if (index == (size_t)-1 ||
            current_context_path_is_blacklisted(g_tracks[index].path) ||
            auto_queue_path_excluded(g_tracks[index].path)) continue;
        if ((size_t)rand() % ++eligible == 0) choice = index;
    }
    return choice;
}

static BOOL play_history_position(size_t cursor) {
    if (cursor >= g_playback_history_count) return FALSE;
    size_t index = track_index_for_path(g_playback_history[cursor]);
    if (index == (size_t)-1 ||
        current_context_path_is_blacklisted(g_tracks[index].path))
        return FALSE;
    if (!play_track_index_at(index, 0, FALSE)) return FALSE;
    g_playback_history_cursor = cursor;
    populate_queue_view();
    return TRUE;
}

static void play_next_track(void) {
    if (g_external_playback) {
        set_status(L"The micro player has no next item.");
        return;
    }
    size_t manual = take_next_manual_track();
    if (manual != (size_t)-1) {
        if (!play_track_and_record(manual)) populate_queue_view();
        return;
    }
    if (g_playback_history_cursor != (size_t)-1) {
        for (size_t cursor = g_playback_history_cursor + 1;
             cursor < g_playback_history_count; ++cursor) {
            if (play_history_position(cursor)) return;
        }
    }
    size_t index = g_shuffle_mode == SHUFFLE_OFF
        ? adjacent_eligible_track(1) : next_queued_track();
    if (index == (size_t)-1) {
        set_status(L"No eligible media remains for automatic playback.");
        return;
    }
    play_track_and_record(index);
}

static void play_after_completion(void) {
    if (g_standalone_role == STANDALONE_VIDEO) {
        if (g_loop_enabled) {
            wchar_t path[MAX_PATH * 4];
            wcsncpy(path, g_playing_path, ARRAY_LEN(path) - 1);
            path[ARRAY_LEN(path) - 1] = L'\0';
            play_external_media_at(path, 0, FALSE);
            return;
        }
        g_is_playing = FALSE;
        g_is_paused = TRUE;
        g_video_reached_end = TRUE;
        show_video_controls(TRUE);
        update_video_play_label();
        set_status(L"Video finished. The player remains open.");
        if (g_standalone_parent)
            PostMessageW(g_standalone_parent, WM_APP_CHILD_ENDED, 0,
                         (LPARAM)GetCurrentProcessId());
        return;
    }
    if (g_external_playback) {
        wchar_t path_copy[MAX_PATH * 4];
        wcsncpy(path_copy, g_playing_path, ARRAY_LEN(path_copy) - 1);
        path_copy[ARRAY_LEN(path_copy) - 1] = L'\0';
        if (g_loop_enabled) {
            play_external_media_at(path_copy, 0, FALSE);
        } else {
            stop_playback();
            if (g_external_launch && g_standalone_role != STANDALONE_AUDIO) {
                enter_micro_player_mode();
                ShowWindow(g_main, SW_SHOW);
            }
        }
    } else if (g_loop_enabled && g_current_track_index < g_track_count)
        play_track_index_at(g_current_track_index, 0, FALSE);
    else
        play_next_track();
}

static void play_previous_track(void) {
    if (g_external_playback) {
        player_seek_to(0);
        return;
    }
    if (g_playback_history_cursor != (size_t)-1 && g_playback_history_cursor > 0) {
        size_t cursor = g_playback_history_cursor;
        while (cursor > 0) {
            --cursor;
            if (play_history_position(cursor)) return;
        }
    }
    size_t index = previous_automatic_track();
    if (index == (size_t)-1) {
        set_status(L"No eligible previous media is available.");
        return;
    }
    if (play_track_index_at(index, 0, FALSE)) {
        record_playback_history(g_tracks[index].path, TRUE);
        populate_queue_view();
    }
}

static void restart_on_selected_output(void) {
    if (!g_playing_path[0] || (!g_is_playing && !g_is_paused)) return;
    if (g_child_process) {
        if (g_player_preferences_dirty) save_player_preferences();
        if (g_child_window)
            PostMessageW(g_child_window, WM_APP_CHILD_OUTPUT, 0, 0);
        else g_pending_child_output = TRUE;
        set_status(L"Video audio output changed.");
        return;
    }
    if (g_video_player) {
        LONGLONG pos = player_position_100ns();
        BOOL paused = g_is_paused;
        player_seek_to(pos);
        if (paused) show_video_controls(TRUE);
        set_status(L"Video audio output changed.");
        return;
    }
    LONGLONG pos = player_position_100ns();
    BOOL paused = g_is_paused;
    if (g_external_playback) {
        wchar_t path_copy[MAX_PATH * 4];
        wcsncpy(path_copy, g_playing_path, ARRAY_LEN(path_copy) - 1);
        path_copy[ARRAY_LEN(path_copy) - 1] = L'\0';
        play_external_media_at(path_copy, pos, paused);
    } else {
        play_track_index_at(g_current_track_index, pos, paused);
    }
}

static BOOL handle_media_command(int command) {
    switch (command) {
        case APPCOMMAND_MEDIA_PLAY_PAUSE:
            pause_resume();
            break;
        case APPCOMMAND_MEDIA_PLAY:
            if (g_is_paused || !g_is_playing) pause_resume();
            break;
        case APPCOMMAND_MEDIA_PAUSE:
            if (g_is_playing) pause_resume();
            break;
        case APPCOMMAND_MEDIA_NEXTTRACK:
            play_next_track();
            break;
        case APPCOMMAND_MEDIA_PREVIOUSTRACK:
            play_previous_track();
            break;
        case APPCOMMAND_MEDIA_STOP:
            stop_playback();
            break;
        case APPCOMMAND_VOLUME_UP:
            set_player_volume_percent(g_volume_percent + 4);
            break;
        case APPCOMMAND_VOLUME_DOWN:
            set_player_volume_percent(g_volume_percent - 4);
            break;
        case APPCOMMAND_VOLUME_MUTE:
            if (g_volume_percent > 0) {
                g_volume_before_mute = g_volume_percent;
                set_player_volume_percent(0);
            } else {
                set_player_volume_percent(max(1, g_volume_before_mute));
            }
            break;
        default:
            return FALSE;
    }
    update_button_enabled_state();
    return TRUE;
}

static BOOL handle_media_app_command(LPARAM lParam) {
    return handle_media_command(GET_APPCOMMAND_LPARAM(lParam));
}

static void open_selected_folder(void) {
    Track *t = selected_track();
    if (!t) {
        set_status(L"Select a track first.");
        return;
    }

    wchar_t args[MAX_PATH * 4 + 32];
    swprintf(args, ARRAY_LEN(args), L"/select,\"%ls\"", t->path);
    ShellExecuteW(g_main, L"open", L"explorer.exe", args, NULL, SW_SHOWNORMAL);
}
