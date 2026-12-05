// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_PIXELARTICONS_H
#define MP_PIXELARTICONS_H

#include "pixelarticons-art.h"
#include "pixelarticons-font.generated.h"
#include "pixel.h"
#include "scene.h"

enum {
    MP_PIXELARTICON_PREVIEW_SIZE = MP_PIXELARTICON_FONT_SIZE,
    MP_PIXELARTICON_PREVIEW_SLOT = MP_PIXELARTICON_SLOT + MP_PIXELARTICON_PREVIEW_SIZE - MP_PIXELARTICON_SIZE,
    MP_PIXELARTICON_PREVIEW_Y_OFFSET = (MP_PIXELARTICON_SIZE - MP_PIXELARTICON_PREVIEW_SIZE) / 2,
    MP_PIXELARTICON_STATUS_HEIGHT = 42,
    MP_PIXELARTICON_MAX_STATUS_HEIGHT = 54
};

static inline void mp_pixelarticon_draw_alpha(const struct mp_paint *paint, int x, int y,
                                             const uint8_t *coverage, uint32_t color, unsigned opacity)
{
    coverage = mp_style_resolve_icon(coverage);
    const int inset = (MP_PIXELARTICON_SLOT - MP_PIXELARTICON_SIZE) / 2;
    x += inset;
    struct mp_paint clipped;
    if (!mp_paint_clip(paint, (struct mp_ui_rect){
            x, y, MP_PIXELARTICON_PREVIEW_SIZE, MP_PIXELARTICON_PREVIEW_SIZE
        }, &clipped)) return;

    const uint8_t *source = coverage +
        (clipped.y - y) * MP_PIXELARTICON_PREVIEW_SIZE + clipped.x - x;
    const struct mp_font_surface *dst = &clipped.surface;
    /* MP1 scanout is portrait. Follow its contiguous Y stride. */
    for (unsigned column = 0; column < dst->width; ++column) {
        uint32_t *pixel = dst->pixels + (ptrdiff_t)column * dst->x_stride;
        const uint8_t *alpha = source + column;
        for (unsigned row = 0; row < dst->height; ++row) {
            if (*alpha) {
                unsigned a = opacity == 255 ? *alpha : (*alpha * opacity + 127) / 255;
                if (a == 255) *pixel = color;
                else if (a) *pixel = mp_pixel_blend(*pixel, color, a);
            }
            if (row + 1 < dst->height) {
                alpha += MP_PIXELARTICON_PREVIEW_SIZE;
                pixel += dst->y_stride;
            }
        }
    }
}

static inline void mp_pixelarticon_draw(const struct mp_paint *paint, int x, int y,
                                       const uint8_t *coverage, uint32_t color)
{
    mp_pixelarticon_draw_alpha(paint, x, y, coverage, color, 255);
}

static inline unsigned mp_pixelarticon_status_slot(unsigned height)
{
    return height - 30 + MP_PIXELARTICON_SLOT;
}

static inline void mp_pixelarticon_status_draw(struct mp_ui_index_surface *window, int x,
                                              unsigned height, unsigned size, const uint8_t *pixels)
{
    x += (MP_PIXELARTICON_SLOT - MP_PIXELARTICON_SIZE) / 2;
    unsigned y = (height - size) / 2;
    if (size == MP_PIXELARTICON_SIZE) {
        mp_ui_index_sprite(window, x, y, pixels, MP_PIXELARTICON_SIZE,
                           MP_PIXELARTICON_SIZE, MP_PIXELARTICON_SIZE);
        return;
    }
    for (unsigned row = 0; row < size && y + row < window->height; ++row) {
        uint8_t *dest = window->pixels + (y + row) * window->stride;
        const uint8_t *src = pixels + (row * MP_PIXELARTICON_SIZE / size) * MP_PIXELARTICON_SIZE;
        for (unsigned col = 0; col < size && (unsigned)x + col < window->width; ++col) {
            uint8_t color = src[col * MP_PIXELARTICON_SIZE / size];
            if (color) dest[(unsigned)x + col] = color;
        }
    }
}

#endif
