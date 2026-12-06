/* SPDX-License-Identifier: GPL-2.0-only */
/* Charging screen (UI 1.29, T131). Pixel battery, title, status and diagnostics, laid out by Clay
 * (mp_ui_layout_arrange) and drawn with the built-in pixel font, so it needs no files or storage. */
#include "charging-screen.h"
#include "../include/minpocket-layout.h"

enum {
    SEGMENTS = 5, STEP_MS = 450, BLINK_MS = 600,
    BODY_W = 216, BODY_H = 108, LINE = 6, GAP = 6, NUB_W = 14, NUB_H = 44,
    TITLE = 32, STATUS = 20, DETAIL = 16
};

static void fill(const struct mp_font_surface *s, int x, int y, int w, int h, uint32_t color)
{
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + w > (int)s->width ? (int)s->width : x + w, y1 = y + h > (int)s->height ? (int)s->height : y + h;
    for (int j = y0; j < y1; ++j)
        for (int i = x0; i < x1; ++i)
            s->pixels[i * s->x_stride + j * s->y_stride] = color;
}

static void centred(const struct mp_font_surface *s, mp_ui_bounds box, unsigned height, const char *text,
                    uint32_t color)
{
    int width = (int)mp_font_width_px(text, height);
    mp_font_draw_px(s, box.x + (box.width - width) / 2, box.y, height, text, color);
}

/* Battery at (x, y): outline, terminal nub and five segments; lit segments in fill_color. */
static void battery(const struct mp_font_surface *s, int x, int y, unsigned lit, uint32_t outline,
                    uint32_t fill_color, uint32_t empty)
{
    fill(s, x, y, BODY_W, LINE, outline);
    fill(s, x, y + BODY_H - LINE, BODY_W, LINE, outline);
    fill(s, x, y, LINE, BODY_H, outline);
    fill(s, x + BODY_W - LINE, y, LINE, BODY_H, outline);
    fill(s, x + BODY_W, y + (BODY_H - NUB_H) / 2, NUB_W, NUB_H, outline);
    int inner_x = x + LINE + GAP, inner_y = y + LINE + GAP;
    int inner_w = BODY_W - 2 * (LINE + GAP), inner_h = BODY_H - 2 * (LINE + GAP);
    int segment = (inner_w - (SEGMENTS - 1) * GAP) / SEGMENTS;
    for (unsigned i = 0; i < SEGMENTS; ++i)
        fill(s, inner_x + (int)i * (segment + GAP), inner_y, segment, inner_h, i < lit ? fill_color : empty);
}

unsigned mp_charging_screen_draw(const mp_ui_charging_screen *screen, const struct mp_font_surface *surface,
                                 const mp_ui_theme *theme, uint64_t now_ms)
{
    if (!screen || !screen->title || !surface || !surface->pixels || surface->width < BODY_W + NUB_W ||
        surface->height < BODY_H)
        return 0;
    mp_ui_theme defaults;
    if (!theme) {
        defaults = mp_ui_default_theme();
        theme = &defaults;
    }
    unsigned base = screen->level < 0 ? 0 : (unsigned)(screen->level >= 100 ? SEGMENTS : screen->level * SEGMENTS / 100);
    unsigned lit, next;
    uint32_t outline = theme->text, color = theme->focus;
    if (screen->charging) {
        /* Segments above the known level fill one by one, then start again from the level. */
        unsigned span = SEGMENTS - (base == SEGMENTS ? SEGMENTS - 1 : base) + 1;
        uint64_t step = now_ms / STEP_MS;
        lit = (base == SEGMENTS ? SEGMENTS - 1 : base) + (unsigned)(step % span);
        next = (unsigned)(STEP_MS - now_ms % STEP_MS);
    } else {
        /* Not charging: the battery blinks in danger, with at least one segment so it reads as nearly empty. */
        int on = (now_ms / BLINK_MS) % 2 == 0;
        outline = on ? theme->danger : theme->muted;
        color = theme->danger;
        lit = on ? (base ? base : 1) : base;
        next = (unsigned)(BLINK_MS - now_ms % BLINK_MS);
    }
    fill(surface, 0, 0, (int)surface->width, (int)surface->height, theme->background);
    /* Battery, title, then the optional lines: absent lines take no space. */
    mp_ui_layout_item items[4] = {{BODY_H, 0, BODY_W + NUB_W}, {mp_font_line_height_px(TITLE), 0, 0}};
    const char *text[4] = {NULL, screen->title};
    unsigned sizes[4] = {0, TITLE}, count = 2;
    uint32_t colors[4] = {0, theme->text};
    if (screen->status)
        items[count] = (mp_ui_layout_item){mp_font_line_height_px(STATUS), 0, 0}, text[count] = screen->status,
        sizes[count] = STATUS, colors[count++] = theme->muted;
    if (screen->detail)
        items[count] = (mp_ui_layout_item){mp_font_line_height_px(DETAIL), 0, 0}, text[count] = screen->detail,
        sizes[count] = DETAIL, colors[count++] = theme->disabled;
    mp_ui_bounds boxes[4];
    if (mp_ui_layout_arrange((mp_ui_bounds){0, 0, (int)surface->width, (int)surface->height}, MP_UI_LAYOUT_COLUMN,
                             24, MP_UI_LAYOUT_MIDDLE, MP_UI_LAYOUT_MIDDLE, MP_UI_LAYOUT_FLOOR, items, count, boxes))
        return 0;
    battery(surface, boxes[0].x, boxes[0].y, lit, outline, color, theme->panel);
    for (unsigned i = 1; i < count; ++i)
        centred(surface, boxes[i], sizes[i], text[i], colors[i]);
    return next ? next : 1;
}

unsigned mp_ui_charging_screen_draw(const mp_ui_charging_screen *screen, const mp_ui_surface *surface,
                                    const mp_ui_theme *theme, uint64_t now_ms)
{
    if (!surface || !surface->pixels || surface->stride < surface->width || surface->width > 8192 ||
        surface->height > 8192)
        return 0;
    const struct mp_font_surface target = {
        .pixels = surface->pixels, .width = surface->width, .height = surface->height,
        .x_stride = 1, .y_stride = surface->stride,
    };
    return mp_charging_screen_draw(screen, &target, theme, now_ms);
}
