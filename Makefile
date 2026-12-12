CC ?= gcc
WINDRES ?= windres

STAGE := .build-stage
TARGET := $(STAGE)/CharterMediaPlayer.exe
CAMERA := $(STAGE)/CharterStreamerCamera.dll
RESOURCE_OBJECT := $(STAGE)/CharterMediaPlayer_resources.o
SOURCE := src/main.c
GAPI_SOURCE := components/CharterGAPI/src/charter_gapi.c
GAPI_CORE_SOURCE := components/CharterGAPI/src/charter_gapi_core.c
GAPI_HEADER := components/CharterGAPI/include/charter_gapi.h components/CharterGAPI/include/charter_gapi_core.h
RESOURCE_SCRIPT := resources/CharterMediaPlayer.rc
ICON_RESOURCES := assets/CharterMediaPlayer.ico $(wildcard assets/icons/*.ico)

CFLAGS := -Isrc -Iresources -Icomponents/CharterGAPI/include -O2 -std=c11 -Wall -Wextra -Wpedantic
LDFLAGS := -municode -mwindows -Wl,--no-insert-timestamp
LDLIBS := -lgdi32 -lcomctl32 -lshell32 -lole32 -loleaut32 -luuid -lwinmm \
	-ldwmapi -luxtheme -lurlmon -lmfplat -lmfreadwrite -lmfplay \
	-lmfuuid -lpropsys -lmsimg32 -ladvapi32 -lcomdlg32 -lws2_32 -liphlpapi -lbcrypt

.PHONY: all program clean

all: program
	powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build-installer.ps1 -SkipBuild

program: $(TARGET) $(CAMERA)

$(STAGE):
	mkdir -p $(STAGE)

$(RESOURCE_OBJECT): $(RESOURCE_SCRIPT) resources/resource.h resources/CharterMediaPlayer.manifest $(ICON_RESOURCES) | $(STAGE)
	$(WINDRES) $(RESOURCE_SCRIPT) -I resources -O coff -o $@

$(TARGET): $(SOURCE) $(GAPI_SOURCE) $(GAPI_CORE_SOURCE) $(GAPI_HEADER) $(wildcard src/*.inc.c) src/charter_internal.h src/camera_frames.h $(RESOURCE_OBJECT) | $(STAGE)
	$(CC) $(SOURCE) $(GAPI_SOURCE) $(GAPI_CORE_SOURCE) $(RESOURCE_OBJECT) $(CFLAGS) $(LDFLAGS) $(LDLIBS) -o $@

$(CAMERA): src/camera_filter.cpp src/camera_frames.h | $(STAGE)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Wpedantic -shared -static $< -lstrmiids -lole32 -loleaut32 -luuid -ladvapi32 -Wl,--no-insert-timestamp -o $@

clean:
	$(RM) $(TARGET) $(CAMERA) $(RESOURCE_OBJECT) build/CharterMediaPlayer-1.1.0-Setup.exe
