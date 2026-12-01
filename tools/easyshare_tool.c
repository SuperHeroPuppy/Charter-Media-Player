/* Offline companion. It never contacts a server or runs the downloader. */
#include "easyshare_codec.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static void to_utf8(const wchar_t *input, char *output, int capacity) {
    if (!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,input,-1,output,capacity,NULL,NULL)) output[0] = 0;
}
static int tool_main(int argc, wchar_t **argv) {
    ESMedia media = {0}; wchar_t error[512], output[4096]; char code[32];
    if (argc >= 3 && !wcscmp(argv[1],L"--decode")) {
        char input[ES_CODE_CAP+512]; to_utf8(argv[2],input,sizeof(input));
        if (!es_code_decode(input,&media)) { fwprintf(stderr,L"That is not a valid download code.\n"); return 1; }
        printf("Title: %s\nArtist: %s\nFormat: %s\nSource: %s\n",media.title,media.artist,media.extension,media.url);
        return 0;
    }
    if (argc >= 4 && !wcscmp(argv[1],L"--unpack")) {
        char expected[32] = "";
        if (argc >= 5) {
            char input[64]; to_utf8(argv[4],input,sizeof(input));
            if (!es_file_code(input,expected)) { fwprintf(stderr,L"Invalid package code.\n"); return 1; }
        }
        if (!es_package_import(argv[2],argv[3],expected,&media,output,4096,NULL,NULL,error,512)) {
            fwprintf(stderr,L"%ls\n",error); return 1;
        }
        char utf8_path[16384]; to_utf8(output,utf8_path,sizeof(utf8_path));
        printf("Imported offline: %s\n",utf8_path); return 0;
    }
    if (argc >= 4 && !wcscmp(argv[1],L"--pack")) {
        const wchar_t *name = wcsrchr(argv[2],L'\\'); name = name ? name+1 : argv[2];
        const wchar_t *extension = wcsrchr(name,L'.');
        if (!extension) { fwprintf(stderr,L"The media file needs a supported extension.\n"); return 1; }
        to_utf8(extension+1,media.extension,sizeof(media.extension));
        wchar_t title[513]; wcsncpy(title,name,512); title[512] = 0;
        wchar_t *dot = wcsrchr(title,L'.'); if (dot) *dot = 0;
        to_utf8(argc >= 5 ? argv[4] : title,media.title,sizeof(media.title));
        to_utf8(argc >= 6 ? argv[5] : L"Unknown artist",media.artist,sizeof(media.artist));
        if (!es_package_write(argv[2],NULL,&media,argv[3],code,NULL,NULL,error,512)) {
            fwprintf(stderr,L"%ls\n",error); return 1;
        }
        printf("%s\n",code); return 0;
    }
    wprintf(L"Charter EasyShare offline tool\n\n"
        L"  EasyShareTool --pack media_file output.cshare [title] [artist]\n"
        L"  EasyShareTool --unpack input.cshare output_folder [package_code]\n"
        L"  EasyShareTool --decode download_code_or_share_link\n\n"
        L"Send the .cshare file together with its code. Unpacking restores the original\n"
        L"media and metadata offline. A download code describes an online source; it\n"
        L"still needs Internet access and Charter's downloader to fetch the media.\n");
    return argc == 1 ? 0 : 2;
}
int wmain(int argc, wchar_t **argv) {
    HANDLE running = CreateMutexW(NULL,FALSE,L"Local\\SuperNetwork.CharterMediaPlayer.Running");
    int result = tool_main(argc,argv);
    if (running) CloseHandle(running);
    return result;
}
