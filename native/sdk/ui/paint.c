/* SPDX-License-Identifier: GPL-2.0-only */
#include "internal.h"
#include "../../pixel.h"
#include <linux/input-event-codes.h>

uint32_t mp_ui_abi(void) { return MP_UI_ABI; }

enum mp_ui_input_key mp_ui_input(const mp_event *event)
{
    if (!event || event->type != MP_EVENT_INPUT || event->a != EV_KEY ||
        (event->c != 1 && event->c != 2))
        return MP_UI_KEY_NONE;
    switch (mp_ui_controls_code((unsigned)event->b)) {
    case KEY_UP: return MP_UI_KEY_UP;
    case KEY_DOWN: return MP_UI_KEY_DOWN;
    case KEY_LEFT: return MP_UI_KEY_LEFT;
    case KEY_RIGHT: return MP_UI_KEY_RIGHT;
    default: break;
    }
    if (event->c != 1)
        return MP_UI_KEY_NONE;
    switch (mp_ui_controls_code((unsigned)event->b)) {
    case BTN_EAST: return MP_UI_KEY_ACCEPT;
    case BTN_SOUTH: return MP_UI_KEY_BACK;
    case BTN_NORTH: return MP_UI_KEY_TOGGLE;
    case BTN_WEST: return MP_UI_KEY_MENU;
    default: return MP_UI_KEY_NONE;
    }
}

int ui_min(int a, int b) { return a < b ? a : b; }
int ui_max(int a, int b) { return a > b ? a : b; }

int ui_surface_valid(const mp_ui_surface *surface)
{
    return surface && surface->pixels && surface->width && surface->height &&
           surface->width <= 8192 && surface->height <= 8192 &&
           surface->stride >= surface->width && surface->stride <= 8192;
}

mp_ui_bounds ui_intersect(mp_ui_bounds a, mp_ui_bounds b)
{
    if (a.width <= 0 || a.height <= 0 || b.width <= 0 || b.height <= 0)
        return (mp_ui_bounds){0};
    int x = ui_max(a.x, b.x), y = ui_max(a.y, b.y);
    int64_t ar = (int64_t)a.x + a.width, br = (int64_t)b.x + b.width;
    int64_t ab = (int64_t)a.y + a.height, bb = (int64_t)b.y + b.height;
    int64_t right = ar < br ? ar : br, bottom = ab < bb ? ab : bb;
    if (right <= x || bottom <= y)
        return (mp_ui_bounds){0};
    return (mp_ui_bounds){x, y, (int)(right - x), (int)(bottom - y)};
}

mp_ui_bounds ui_viewport(const mp_ui_surface *surface)
{
    return (mp_ui_bounds){0, 0, (int)surface->width, (int)surface->height};
}

mp_ui_result ui_result(enum mp_ui_result_kind kind)
{
    return (mp_ui_result){.kind = kind, .row = SIZE_MAX};
}

void ui_fill(const mp_ui_surface *surface, mp_ui_bounds bounds, uint32_t color)
{
    bounds = ui_intersect(bounds, ui_viewport(surface));
    for (int y = 0; y < bounds.height; ++y) {
        uint32_t *pixel = surface->pixels + (size_t)(bounds.y + y) * surface->stride + bounds.x;
        for (int x = 0; x < bounds.width; ++x)
            pixel[x] = color;
    }
}

void ui_dim(const mp_ui_surface *surface)
{
    for (unsigned y = 0; y < surface->height; ++y) {
        uint32_t *pixel = surface->pixels + (size_t)y * surface->stride;
        for (unsigned x = 0; x < surface->width; ++x)
            pixel[x] = (pixel[x] & 0x00fefefe) >> 1;
    }
}

void ui_outline(const mp_ui_surface *surface, mp_ui_bounds box, uint32_t color)
{
    if (box.width <= 0 || box.height <= 0)
        return;
    ui_fill(surface, (mp_ui_bounds){box.x, box.y, box.width, 1}, color);
    ui_fill(surface, (mp_ui_bounds){box.x, box.y + box.height - 1, box.width, 1}, color);
    ui_fill(surface, (mp_ui_bounds){box.x, box.y, 1, box.height}, color);
    ui_fill(surface, (mp_ui_bounds){box.x + box.width - 1, box.y, 1, box.height}, color);
}

static int alignment(enum mp_ui_alignment align, int extra)
{
    return align == MP_UI_RIGHT ? extra : align == MP_UI_CENTER ? extra / 2 : 0;
}

void ui_text(const mp_ui_surface *surface, mp_ui_bounds bounds, mp_ui_bounds clip,
             unsigned size, const char *text, enum mp_ui_alignment align, uint32_t color)
{
    if (!text || !*text || bounds.width <= 0 || bounds.height <= 0)
        return;
    clip = ui_intersect(ui_intersect(bounds, clip), ui_viewport(surface));
    if (!clip.width)
        return;
    struct mp_text_layout layout;
    mp_text_wrap(text, (unsigned)bounds.width, size, 1, MP_TEXT_ELLIPSIS, &layout);
    if (!layout.count)
        return;
    int width = (int)mp_font_width_px(layout.lines[0], size);
    struct mp_font_surface dst = {
        surface->pixels + (size_t)clip.y * surface->stride + clip.x,
        (unsigned)clip.width, (unsigned)clip.height, 1, surface->stride,
    };
    mp_font_draw_px(&dst, bounds.x - clip.x + alignment(align, bounds.width - width),
                    bounds.y - clip.y + (bounds.height - (int)size) / 2,
                    size, layout.lines[0], color);
}

void ui_mask(const mp_ui_surface *surface, mp_ui_bounds bounds, mp_ui_bounds clip,
             const mp_ui_cell *cell, enum mp_ui_alignment align, uint32_t color)
{
    if (!cell->mask || !cell->width || !cell->height || cell->width > 256 ||
        cell->height > 256 || cell->stride < cell->width || cell->stride > 8192 ||
        bounds.width <= 0 || bounds.height <= 0)
        return;
    const uint8_t *mask=cell->width==32&&cell->height==32&&cell->stride==32?mp_style_resolve_icon(cell->mask):cell->mask;
    mp_ui_bounds ink = {
        bounds.x + alignment(align, bounds.width - (int)cell->width),
        bounds.y + (bounds.height - (int)cell->height) / 2,
        (int)cell->width, (int)cell->height,
    };
    clip = ui_intersect(ui_intersect(ui_intersect(bounds, ink), clip), ui_viewport(surface));
    for (int y = clip.y; y < clip.y + clip.height; ++y)
        for (int x = clip.x; x < clip.x + clip.width; ++x) {
            uint32_t *pixel = surface->pixels + (size_t)y * surface->stride + x;
            *pixel = mp_pixel_blend(*pixel, color,
                                    mask[(size_t)(y - ink.y) * cell->stride + (x - ink.x)]);
        }
}
