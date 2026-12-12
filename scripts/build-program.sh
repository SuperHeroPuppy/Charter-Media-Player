#!/usr/bin/env bash
set -e
cd "$(dirname "$0")/.."

echo "Building Charter Media Player..."

mkdir -p .build-stage
windres resources/CharterMediaPlayer.rc -I resources -O coff -o .build-stage/CharterMediaPlayer_resources.o

gcc src/main.c components/CharterGAPI/src/charter_gapi.c components/CharterGAPI/src/charter_gapi_core.c .build-stage/CharterMediaPlayer_resources.o \
    -Isrc -Iresources -Icomponents/CharterGAPI/include -O2 -std=c11 -Wall -Wextra -Wpedantic -municode -mwindows \
    -lgdi32 -lcomctl32 -lshell32 -lole32 -loleaut32 -luuid -lwinmm -ldwmapi -luxtheme -lurlmon -lmfplat -lmfreadwrite -lmfplay -lmfuuid -lpropsys -lmsimg32 -ladvapi32 -lcomdlg32 -lws2_32 -liphlpapi -lbcrypt \
    -Wl,--no-insert-timestamp -o .build-stage/CharterMediaPlayer.exe

rm -f .build-stage/CharterMediaPlayer_resources.o

g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -shared -static src/camera_filter.cpp \
    -lstrmiids -lole32 -loleaut32 -luuid -ladvapi32 -Wl,--no-insert-timestamp -o .build-stage/CharterStreamerCamera.dll

echo
echo "Program staged in .build-stage/"
