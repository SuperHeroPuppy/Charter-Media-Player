#pragma once

/* Logical pixels shared by allocation and the display-free layout checks. */
typedef struct { int x, y, width, height; } CharterRect;
enum {
    PLAYER_COVER, PLAYER_INFO, PLAYER_REPEAT, PLAYER_PREVIOUS, PLAYER_PLAY,
    PLAYER_NEXT, PLAYER_SHUFFLE, PLAYER_ELAPSED, PLAYER_SEEK, PLAYER_DURATION,
    PLAYER_VOLUME, PLAYER_PERCENT, PLAYER_PARTS
};

void charter_player_layout(int width, int height, CharterRect parts[PLAYER_PARTS]);
void charter_library_layout(int width, int height, int header, int playlist,
                            CharterRect parts[4]);
CharterRect charter_image_fit(int width, int height, int source_width,
                             int source_height, int limit);
