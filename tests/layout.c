#include "layout.h"
#include <assert.h>
#include <stdio.h>

static int midpoint(CharterRect r) { return r.x + r.width / 2; }
int main(void) {
    /* Real desktop widths, including odd sizes and the compact breakpoint. */
    const int widths[] = {860, 900, 999, 1000, 1024, 1280, 1365, 1380, 1920, 2560, 3840};
    for (unsigned n = 0; n < sizeof(widths) / sizeof(widths[0]); n++) {
        int width = widths[n];
        CharterRect parts[PLAYER_PARTS];
        charter_player_layout(width, 104, parts);
        assert(midpoint(parts[PLAYER_PLAY]) == width / 2);
        assert(midpoint(parts[PLAYER_SEEK]) == width / 2);
        assert(midpoint(parts[PLAYER_REPEAT]) + midpoint(parts[PLAYER_SHUFFLE]) == 2 * (width / 2));
        assert(midpoint(parts[PLAYER_PREVIOUS]) + midpoint(parts[PLAYER_NEXT]) == 2 * (width / 2));
        assert(parts[PLAYER_SEEK].width <= 410);
        assert(parts[PLAYER_INFO].x + parts[PLAYER_INFO].width + 12 <= parts[PLAYER_ELAPSED].x);
        for (int i = 0; i < PLAYER_PARTS; i++) {
            if (parts[i].width == 0) continue;
            assert(parts[i].x >= 0 && parts[i].y >= 0);
            assert(parts[i].x + parts[i].width <= width);
            assert(parts[i].y + parts[i].height <= 104);
        }
        for (int i = PLAYER_REPEAT; i < PLAYER_SHUFFLE; i++)
            assert(parts[i].x + parts[i].width < parts[i + 1].x);
        assert((parts[PLAYER_VOLUME].width > 0) == (width >= 1000));
    }
    CharterRect wide = charter_image_fit(88, 48, 1920, 1080, 0);
    CharterRect square = charter_image_fit(88, 48, 600, 600, 0);
    CharterRect portrait = charter_image_fit(68, 68, 600, 900, 0);
    CharterRect glyph = charter_image_fit(36, 56, 64, 64, 20);
    assert(wide.width == 85 && wide.height == 48);
    assert(square.width == 48 && square.height == 48);
    assert(portrait.width == 45 && portrait.height == 68);
    assert(glyph.width == 20 && glyph.height == 20 && glyph.y == 18);
    for (int width = 700; width <= 2400; width += 100) {
        for (int playlist = 0; playlist <= 1; playlist++) {
            CharterRect row[4], header[4];
            charter_library_layout(width, 56, 0, playlist, row);
            charter_library_layout(width, 24, 1, playlist, header);
            for (int i = 0; i < 4; i++) {
                assert(row[i].x == header[i].x && row[i].width == header[i].width);
                assert(row[i].x >= 0 && row[i].x + row[i].width <= width);
                if (i < 3) assert(row[i].x + row[i].width < row[i + 1].x);
            }
            assert(row[3].x + row[3].width == width - 4);
            assert(row[2].width + 18 == width * 24 / 100);
        }
    }
    puts("Passed: Windows transport spacing/centering at 11 widths; bounded timeline; artwork and icons preserve size/aspect.");
    return 0;
}
