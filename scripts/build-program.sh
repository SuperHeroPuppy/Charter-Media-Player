#!/usr/bin/env bash
set -e
cd "$(dirname "$0")/.."

echo "Building Charter Media Player..."

mkdir -p build
windres resources/CharterMediaPlayer.rc -I resources -O coff -o build/CharterMediaPlayer_resources.o

gcc src/main.c src/easyshare_codec.c components/CharterGAPI/src/charter_gapi.c components/CharterGAPI/src/charter_gapi_core.c build/CharterMediaPlayer_resources.o \
    -Isrc -Iresources -Icomponents/CharterGAPI/include -O2 -std=c11 -Wall -Wextra -Wpedantic -municode -mwindows \
    -lgdi32 -lcomctl32 -lshell32 -lole32 -loleaut32 -luuid -lwinmm -ldwmapi -luxtheme -lurlmon -lmfplat -lmfreadwrite -lmfplay -lmfuuid -lpropsys -lmsimg32 -ladvapi32 -lcomdlg32 -lws2_32 -liphlpapi -lbcrypt -lcabinet \
    -o build/CharterMediaPlayer.exe

rm -f build/CharterMediaPlayer_resources.o
gcc tools/easyshare_tool.c src/easyshare_codec.c -Isrc -O2 -std=c11 -Wall -Wextra -Wpedantic -municode -lbcrypt -lcabinet -o build/EasyShareTool.exe

echo
echo "Build complete: build/CharterMediaPlayer.exe"
