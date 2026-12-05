// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_BRAND_H
#define MP_BRAND_H
#include "brand-art.generated.h"
#include "pixel.h"
#include "scene.h"

static inline void mp_brand_draw(const struct mp_paint *paint, int x, int y,
                                 unsigned width, unsigned height, const uint32_t *rgba)
{
    struct mp_paint clipped;
    if (!mp_paint_clip(paint, (struct mp_ui_rect){x, y, width, height}, &clipped))
        return;
    const struct mp_font_surface *surface = &clipped.surface;
    for (unsigned col = 0; col < surface->width; ++col) {
        for (unsigned row = 0; row < surface->height; ++row) {
            uint32_t pixel = rgba[((unsigned)(clipped.y - y) + row) * width +
                                  (unsigned)(clipped.x - x) + col];
            unsigned alpha = pixel & 255;
            if (!alpha) continue;
            uint32_t *dst = surface->pixels + (ptrdiff_t)col * surface->x_stride +
                            (ptrdiff_t)row * surface->y_stride;
            *dst = alpha == 255 ? pixel >> 8 : mp_pixel_blend(*dst, pixel >> 8, alpha);
        }
    }
}
#endif
