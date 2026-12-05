// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_BUTTON_PROMPTS_H
#define MP_BUTTON_PROMPTS_H

#include "font.h"
#include "pixel.h"
#include "pixelarticons-font.generated.h"

enum { MP_BUTTON_FOOTER_MARGIN = 24, MP_BUTTON_FOOTER_TEXT = 18,
       MP_BUTTON_GLYPH_GAP = 8, MP_BUTTON_LEGEND_GAP = 24 };

struct mp_button_legend {
    const uint8_t *glyph;
    const char *label;
    const uint8_t *second_glyph;
};

typedef unsigned (*mp_button_label_width)(const char *, unsigned);
typedef void (*mp_button_label_draw)(const void *, int, int, unsigned, const char *, uint32_t);

static inline void mp_button_glyph(const struct mp_font_surface *surface, int x, int y,
                                   const uint8_t *bitmap, uint32_t color)
{
    bitmap = mp_style_resolve_icon(bitmap);
    const int size = MP_PIXELARTICON_FONT_SIZE;
    for (int col = 0; col < size; ++col) {
        if ((unsigned)(x + col) >= surface->width) continue;
        for (int row = 0; row < size; ++row) {
            if ((unsigned)(y + row) >= surface->height) continue;
            unsigned alpha = bitmap[row * size + col];
            if (!alpha) continue;
            uint32_t *pixel = surface->pixels + (x + col) * surface->x_stride
                + (y + row) * surface->y_stride;
            *pixel = mp_pixel_blend(*pixel, color, alpha);
        }
    }
}

static inline void mp_button_footer_paint(const struct mp_font_surface *surface,
                                          const struct mp_button_legend *items, unsigned count,
                                          uint32_t color, mp_button_label_width width,
                                          mp_button_label_draw draw, const void *context)
{
    const int size = MP_PIXELARTICON_FONT_SIZE;
    const int y = (int)surface->height - MP_BUTTON_FOOTER_MARGIN - size;
    const int text_y = y + (size - MP_BUTTON_FOOTER_TEXT) / 2;
    int right = (int)surface->width - MP_BUTTON_FOOTER_MARGIN;
    while (count) {
        const struct mp_button_legend *item = &items[--count];
        int text_x = right - (int)width(item->label, MP_BUTTON_FOOTER_TEXT);
        int glyph_x = text_x - MP_BUTTON_GLYPH_GAP - size;
        if (item->second_glyph) {
            mp_button_glyph(surface, glyph_x, y, item->second_glyph, color);
            glyph_x -= size;
        }
        mp_button_glyph(surface, glyph_x, y, item->glyph, color);
        draw(context, text_x, text_y, MP_BUTTON_FOOTER_TEXT, item->label, color);
        right = glyph_x - MP_BUTTON_LEGEND_GAP;
    }
}

static inline void mp_button_native_label(const void *surface, int x, int y,
                                          unsigned size, const char *label, uint32_t color)
{
    mp_font_draw_px(surface, x, y, size, label, color);
}

static inline void mp_button_footer(const struct mp_font_surface *surface,
                                    const struct mp_button_legend *items, unsigned count,
                                    uint32_t color)
{
    mp_button_footer_paint(surface, items, count, color, mp_font_width_px,
                           mp_button_native_label, surface);
}

#endif
