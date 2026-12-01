CC ?= cc
CFLAGS += -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror=implicit-function-declaration -Werror=incompatible-pointer-types -Werror=format -Icomponents/CharterGAPI/include $(shell pkg-config --cflags gtk4 gstreamer-pbutils-1.0 json-glib-1.0)
LDLIBS += $(shell pkg-config --libs gtk4 gstreamer-pbutils-1.0 json-glib-1.0)

.PHONY: all test-assets test-layout test-style
all: build/charter-media-player

build:
	mkdir -p build

build/charter-resources.c: assets/charter.gresource.xml assets/charter-media-player.png $(wildcard assets/icons/*.png) tools/setup-downloads.sh | build
	glib-compile-resources $< --sourcedir=assets --generate-source --c-name=charter_assets --target=$@

build/charter-resources.o: build/charter-resources.c
	$(CC) $(CFLAGS) -Wno-overlength-strings -c $< -o $@

build/charter-media-player: $(wildcard src/*.c) $(wildcard src/*.h) build/charter-resources.o components/CharterGAPI/src/charter_gapi_core.c components/CharterGAPI/include/charter_gapi_core.h | build
	$(CC) $(CFLAGS) $(wildcard src/*.c) build/charter-resources.o components/CharterGAPI/src/charter_gapi_core.c $(LDLIBS) -o $@

build/test-assets: tests/assets.c src/assets.c src/charter.h build/charter-resources.o | build
	$(CC) $(CFLAGS) -Isrc tests/assets.c src/assets.c build/charter-resources.o $(LDLIBS) -o $@

test-assets: build/test-assets
	cd /tmp && $(abspath build/test-assets)

build/test-layout: tests/layout.c src/layout.c src/layout.h | build
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc tests/layout.c src/layout.c -o $@

test-layout: build/test-layout
	$(abspath build/test-layout)

build/test-style: tests/style.c src/style.c src/charter.h components/CharterGAPI/src/charter_gapi_core.c | build
	$(CC) $(CFLAGS) -Isrc tests/style.c src/style.c components/CharterGAPI/src/charter_gapi_core.c $(LDLIBS) -o $@

test-style: build/test-style
	$(abspath build/test-style)
