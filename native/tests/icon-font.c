// SPDX-License-Identifier: GPL-2.0-only
#include "pixelarticons.h"
#include <assert.h>
#include <stdio.h>

enum { width = 49, height = 43 };
static const uint32_t background = 0x24283b, foreground = 0x7dcfff;

static void check(int rotated)
{
    uint32_t pixels[width * height];
    for (unsigned i = 0; i < width * height; ++i) pixels[i] = background;
    struct mp_paint paint = { .surface = { pixels, width, height, 1, width } };
    if (rotated) {
        paint.surface.pixels = pixels + (width - 1) * height;
        paint.surface.x_stride = -height;
        paint.surface.y_stride = 1;
    }
    const int left = -3, top = 17;
    mp_pixelarticon_draw(&paint, left - (MP_PIXELARTICON_SLOT - MP_PIXELARTICON_SIZE) / 2,
                        top, mp_icon_font_home, foreground);
    unsigned softened = 0;
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
        int sx = x - left, sy = y - top;
        unsigned alpha = sx >= 0 && sx < MP_PIXELARTICON_FONT_SIZE &&
            sy >= 0 && sy < MP_PIXELARTICON_FONT_SIZE ?
            mp_icon_font_home[sy * MP_PIXELARTICON_FONT_SIZE + sx] : 0;
        if (alpha > 0 && alpha < 255) ++softened;
        assert(paint.surface.pixels[x * paint.surface.x_stride + y * paint.surface.y_stride] ==
               mp_pixel_blend(background, foreground, alpha));
    }
    assert(softened > 0);
}

int main(void)
{
    check(0);
    check(1);
    puts("Icon font cache: exact alpha compositing and clipping in both scanout layouts.");
    return 0;
}
