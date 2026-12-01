#include "layout.h"

static int minimum(int a, int b) { return a < b ? a : b; }
static int maximum(int a, int b) { return a > b ? a : b; }

static CharterRect centered(int x, int y, int width, int height) {
    return (CharterRect){x - width / 2, y - height / 2, width, height};
}

void charter_library_layout(int width, int height, int header, int playlist,
                            CharterRect parts[4]) {
    int icon = 104, actions = playlist ? 214 : 254;
    int artist = maximum(130, width * 24 / 100);
    int name = maximum(140, width - icon - artist - actions);
    parts[0] = (CharterRect){8, header ? 0 : (height - 52) / 2, 88, header ? height : 52};
    parts[1] = (CharterRect){icon + 10, 0, name - 20, height};
    parts[2] = (CharterRect){icon + name + 10, 0, artist - 18, height};
    parts[3] = (CharterRect){width - actions + 4, 0, actions - 8, height};
}

void charter_player_layout(int width, int height, CharterRect parts[PLAYER_PARTS]) {
    int center = width / 2, top = maximum(0, (height - 104) / 2);
    parts[PLAYER_COVER] = (CharterRect){14, top + 18, 68, 68};
    parts[PLAYER_INFO] = (CharterRect){94, top + 24,
        maximum(100, minimum(280, center - 290)), 48};
    for (int i = PLAYER_REPEAT; i <= PLAYER_SHUFFLE; i++) {
        int size = i == PLAYER_PLAY ? 44 : 36;
        parts[i] = centered(center + (i - PLAYER_PLAY) * 52, top + 31, size, size);
    }
    int seek_width = minimum(410, maximum(180, width - 550));
    parts[PLAYER_SEEK] = centered(center, top + 73, seek_width, 24);
    parts[PLAYER_ELAPSED] = (CharterRect){center - seek_width / 2 - 48, top + 61, 38, 24};
    parts[PLAYER_DURATION] = (CharterRect){center + seek_width / 2 + 10, top + 61, 38, 24};
    parts[PLAYER_INFO].width = minimum(parts[PLAYER_INFO].width,
        maximum(80, parts[PLAYER_ELAPSED].x - parts[PLAYER_INFO].x - 12));
    parts[PLAYER_VOLUME] = (CharterRect){center + 264, top + 61, 118, 24};
    parts[PLAYER_PERCENT] = (CharterRect){center + 394, top + 61, 44, 24};
    if (width < 1000) {
        parts[PLAYER_VOLUME].width = 0;
        parts[PLAYER_PERCENT].width = 0;
    }
}

CharterRect charter_image_fit(int width, int height, int source_width,
                             int source_height, int limit) {
    if (source_width <= 0 || source_height <= 0 || width <= 0 || height <= 0)
        return (CharterRect){0, 0, 0, 0};
    double scale = (double)width / source_width;
    if ((double)height / source_height < scale) scale = (double)height / source_height;
    if (limit > 0 && (double)limit / maximum(source_width, source_height) < scale)
        scale = (double)limit / maximum(source_width, source_height);
    int w = maximum(1, (int)(source_width * scale + 0.5));
    int h = maximum(1, (int)(source_height * scale + 0.5));
    return centered(width / 2, height / 2, w, h);
}
