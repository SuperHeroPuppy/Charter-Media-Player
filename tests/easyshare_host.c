/* Production code exercised without starting Charter or connecting to Discord. */
#define wWinMain charter_unused_app_entry
#include "../src/main.c"
#include <assert.h>

static void utf8(const wchar_t *text, char *out, int capacity) {
    assert(WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text,-1,out,capacity,NULL,NULL));
}
static BOOL cancel_copy(uint64_t completed, uint64_t total, void *context) {
    (void)total; (void)context; return completed == 0;
}
int wmain(int argc, wchar_t **argv) {
    if (argc >= 6 && !wcscmp(argv[1],L"--encode")) {
        ESMedia media = {0}; char code[ES_CODE_CAP];
        utf8(argv[2],media.url,sizeof(media.url)); utf8(argv[3],media.title,sizeof(media.title));
        utf8(argv[4],media.artist,sizeof(media.artist)); utf8(argv[5],media.extension,sizeof(media.extension));
        assert(es_code_encode(&media,code,sizeof(code))); puts(code); return 0;
    }
    if (argc >= 3 && !wcscmp(argv[1],L"--source")) {
        ESMedia media; char code[ES_CODE_CAP];
        assert(easyshare_snapshot(argv[2],L"Shared song",L"Shared artist",&media));
        assert(es_code_encode(&media,code,sizeof(code))); puts(code); return 0;
    }
    if (argc >= 3 && !wcscmp(argv[1],L"--privacy")) {
        wcscpy(g_playing_path,argv[2]); wcscpy(g_playing_title,L"Private song title");
        wcscpy(g_playing_artist,L"Private artist"); g_is_playing = TRUE;
        char payload[6144];
        MediaFlagEntry *flag = ensure_media_flag(g_playing_path); assert(flag); flag->blacklisted = TRUE;
        g_discord_hide_blacklisted = TRUE; g_discord_easyshare = TRUE;
        assert(discord_build_presence(payload,sizeof(payload)) > 0);
        assert(strstr(payload,"\"activity\":null") && !strstr(payload,"Private") && !strstr(payload,"buttons"));
        g_discord_hide_blacklisted = FALSE;
        assert(discord_build_presence(payload,sizeof(payload)) > 0 && strstr(payload,"Private song title") && strstr(payload,"#code=ES1-"));
        g_discord_easyshare = FALSE;
        assert(discord_build_presence(payload,sizeof(payload)) > 0 && !strstr(payload,"buttons"));
        flag->blacklisted = FALSE; g_discord_hide_blacklisted = TRUE;
        g_playlist_count = 1; g_playlists[0].blacklisted_paths = calloc(1,sizeof(wchar_t *));
        g_playlists[0].blacklisted_paths[0] = dup_wstr(g_playing_path); g_playlists[0].blacklist_count = 1;
        g_page = PAGE_SETTINGS; g_is_playing = FALSE; g_is_paused = TRUE;
        assert(discord_build_presence(payload,sizeof(payload)) > 0 && strstr(payload,"\"activity\":null"));
        free(g_playlists[0].blacklisted_paths[0]); free(g_playlists[0].blacklisted_paths);
        g_playlists[0].blacklisted_paths = NULL; g_playlists[0].blacklist_count = 0; g_playlist_count = 0;
        assert(discord_build_presence(payload,sizeof(payload)) > 0 && strstr(payload,"Private song title"));
        swprintf(g_discord_config_path,ARRAY_LEN(g_discord_config_path),L"%ls.cfg",argv[2]);
        g_discord_enabled = TRUE; g_discord_hide_blacklisted = TRUE; g_discord_easyshare = TRUE;
        assert(save_discord_config()); g_discord_hide_blacklisted = FALSE; g_discord_easyshare = FALSE;
        load_discord_config(); assert(g_discord_hide_blacklisted && g_discord_easyshare);
        puts("Passed: opt-in privacy, library/playlist blacklist, paused activity, no metadata/code leaks, share buttons, saved settings.");
        return 0;
    }
    if (argc >= 3 && !wcscmp(argv[1],L"--metadata")) {
        wchar_t *title = NULL, *artist = NULL; char text[8192];
        read_track_metadata(argv[2],&title,&artist); assert(title && artist);
        utf8(title,text,sizeof(text)); puts(text); utf8(artist,text,sizeof(text)); puts(text);
        free(title); free(artist); return 0;
    }
    if (argc >= 6 && !wcscmp(argv[1],L"--cancel")) {
        ESMedia media = {0}; wchar_t error[512], output[4096]; char code[32];
        strcpy(media.title,"Cancellation fixture"); strcpy(media.artist,"Charter"); strcpy(media.extension,"wav");
        assert(!es_package_write(argv[2],NULL,&media,argv[3],code,cancel_copy,NULL,error,512));
        assert(!es_package_import(argv[4],argv[5],NULL,&media,output,4096,cancel_copy,NULL,error,512));
        puts("Passed: cancelled export/import leave no partial media."); return 0;
    }
    if (argc >= 5 && !wcscmp(argv[1],L"--cover")) {
        ESMedia media = {0}; char code[32]; wchar_t error[512];
        strcpy(media.title,"Cover fixture"); strcpy(media.artist,"Charter"); strcpy(media.extension,"wav");
        strcpy(media.cover_extension,"png");
        assert(es_package_write(argv[2],argv[3],&media,argv[4],code,NULL,NULL,error,512));
        puts(code); return 0;
    }
    if (argc >= 4 && !wcscmp(argv[1],L"--download-result")) {
        ESMedia media = {0}; char code[ES_CODE_CAP]; utf8(argv[3],code,sizeof(code)); assert(es_code_decode(code,&media));
        wcscpy(g_library_root,argv[2]);
        DownloadJob job = {0}; job.easyshare = TRUE; job.easyshare_metadata = media;
        char path[8192]; wchar_t output[4096]; swprintf(output,ARRAY_LEN(output),L"%ls\\download.wav",argv[2]);
        utf8(output,path,sizeof(path)); char line[9000]; snprintf(line,sizeof(line),"__CHARTER_EASYSHARE__%s",path);
        post_utf8_line(&job,line,(int)strlen(line)); easyshare_download_finished(&job);
        ESMedia loaded; assert(es_metadata_load(output,&loaded)); assert(!strcmp(media.title,loaded.title));
        wcscpy(job.easyshare_output,L"C:\\outside-library.wav"); easyshare_download_finished(&job);
        puts("Passed: downloader result capture and exact shared metadata restore."); return 0;
    }
    if (argc >= 3 && !wcscmp(argv[1],L"--fuzz")) {
        ESMedia media; char text[ES_CODE_CAP+1]; uint32_t random = 1234567;
        for (int trial = 0; trial < 5000; trial++) {
            strcpy(text,"ES1-"); int length = trial%1000;
            for (int i = 4; i < length+4; i++) { random = random*1664525u+1013904223u; text[i] = (char)(33+random%94); }
            text[length+4] = 0; es_code_decode(text,&media);
        }
        for (int i = 0; i < ES_CODE_CAP; i++) text[i] = 'A'; text[ES_CODE_CAP] = 0;
        assert(!es_code_decode(text,&media));
        puts("Passed: malformed/oversized code fuzz checks."); return 0;
    }
    return 2;
}
