/* SPDX-License-Identifier: GPL-2.0-only */
/* Task switcher modal (UI 1.23): the same centered panel as the action dialog, with one small icon per open
 * application under the selected application's name. Clay (mp_ui_layout_arrange) places the panel and the icon
 * cells; the native renderer paints. */
#include "task-switcher.h"
#include "../include/minpocket-controls.h"
#include "../include/minpocket-layout.h"
#include "../../button-prompts.h"
#include "../../button-prompts-extended.h"
#include "../../pixel.h"
#include "../../text-wrap.h"
#include <stdio.h>
#include <string.h>

enum { PADDING = 24, NAME = 22, NAME_GAP = 20, CELL = 80, GAP = 12, ICON = 56, FRAME = 3, LEGEND_GAP = 28,
       FOOTER = 57, MAX_WIDTH = 600, MANAGER_WIDTH = 760 };

/* Row top: the centered name line plus its padding. */
static int row_top(void) { return PADDING + (int)mp_font_line_height_px(NAME) + NAME_GAP; }

enum mp_ui_task_action mp_ui_task_switcher_key(mp_ui_task_switcher *switcher, enum mp_ui_input_key key)
{
    if (!switcher || !switcher->tasks || !switcher->count) return MP_UI_TASK_NONE;
    if (switcher->selected >= switcher->count) switcher->selected = 0;
    switch (key) {
    case MP_UI_KEY_LEFT: case MP_UI_KEY_UP:
        switcher->selected = (switcher->selected + switcher->count - 1) % switcher->count;
        return MP_UI_TASK_MOVED;
    case MP_UI_KEY_RIGHT: case MP_UI_KEY_DOWN:
        switcher->selected = (switcher->selected + 1) % switcher->count;
        return MP_UI_TASK_MOVED;
    case MP_UI_KEY_ACCEPT: return switcher->accept ? MP_UI_TASK_SWITCH : MP_UI_TASK_NONE;
    case MP_UI_KEY_BACK: return switcher->back ? MP_UI_TASK_BACK : MP_UI_TASK_NONE;
    case MP_UI_KEY_TOGGLE:
        return switcher->close && switcher->tasks[switcher->selected].closable ? MP_UI_TASK_CLOSE : MP_UI_TASK_NONE;
    default: return MP_UI_TASK_NONE;
    }
}

static const mp_ui_task_detail *detail(const mp_ui_task_manager *manager, unsigned index)
{
    return manager->details && index < manager->switcher.count ? &manager->details[index] : NULL;
}
static const char *accept_label(const mp_ui_task_switcher *switcher, const mp_ui_task_detail *d)
{
    const char *label = d && d->accept ? d->accept : switcher->accept;
    return label && label[0] ? label : NULL;
}
enum mp_ui_task_action mp_ui_task_manager_key(mp_ui_task_manager *manager, enum mp_ui_input_key key, int select_held)
{
    if (!manager || !manager->switcher.tasks || !manager->switcher.count) return MP_UI_TASK_NONE;
    mp_ui_task_switcher *switcher = &manager->switcher;
    if (switcher->selected >= switcher->count) switcher->selected = 0;
    const mp_ui_task_detail *d = detail(manager, switcher->selected);
    if (key == MP_UI_KEY_TOGGLE && select_held)
        return manager->force && d && d->can_force ? MP_UI_TASK_FORCE : MP_UI_TASK_NONE;
    if (key == MP_UI_KEY_MENU) return manager->stop && d && d->can_stop ? MP_UI_TASK_STOP : MP_UI_TASK_NONE;
    if (key == MP_UI_KEY_ACCEPT) return accept_label(switcher, d) ? MP_UI_TASK_SWITCH : MP_UI_TASK_NONE;
    return mp_ui_task_switcher_key(switcher, key);
}

static void put(const struct mp_font_surface *s, int x, int y, uint32_t color)
{
    if (x >= 0 && y >= 0 && (unsigned)x < s->width && (unsigned)y < s->height)
        s->pixels[(ptrdiff_t)x * s->x_stride + (ptrdiff_t)y * s->y_stride] = color;
}

static void fill(const struct mp_font_surface *s, int x, int y, int w, int h, uint32_t color)
{
    for (int row = 0; row < h; ++row)
        for (int col = 0; col < w; ++col) put(s, x + col, y + row, color);
}

static unsigned alpha_at(const mp_ui_task *task, unsigned x, unsigned y)
{
    uint32_t pixel = task->icon[(size_t)y * task->icon_width + x];
    return task->icon_format == MP_UI_ICON_RGBA ? pixel & 255 : task->icon_format == MP_UI_ICON_ARGB ? pixel >> 24 : 255;
}

/* Nearest-neighbour fit into ICON x ICON: whole-number enlargement keeps pixel art crisp. Icons with alpha are sized
 * by their visible pixels, so artwork with transparent padding matches artwork without it. */
static void icon(const struct mp_font_surface *s, const mp_ui_task *task, int cx, int cy, uint32_t text)
{
    unsigned sw = task->icon_width, sh = task->icon_height, sx = 0, sy = 0;
    if (!task->icon || !sw || !sh || sw > 1024 || sh > 1024) {
        char initial[2] = {task->title && task->title[0] ? task->title[0] : '?', 0};
        unsigned width = mp_font_width_px(initial, 40);
        mp_font_draw_px(s, cx - (int)width / 2, cy - 20, 40, initial, text);
        return;
    }
    if (task->icon_format != MP_UI_ICON_XRGB) {
        unsigned left = sw, top = sh, right = 0, bottom = 0;
        for (unsigned y = 0; y < sh; ++y)
            for (unsigned x = 0; x < sw; ++x)
                if (alpha_at(task, x, y)) {
                    if (x < left) left = x;
                    if (x >= right) right = x + 1;
                    if (y < top) top = y;
                    if (y >= bottom) bottom = y + 1;
                }
        if (right <= left) return; /* fully transparent */
        sx = left; sy = top; sw = right - left; sh = bottom - top;
    }
    unsigned w, h;
    if (sw <= ICON && sh <= ICON) {
        unsigned factor = ICON / sw < ICON / sh ? ICON / sw : ICON / sh;
        w = sw * factor; h = sh * factor;
    } else if (sw >= sh) {
        w = ICON; h = sh * ICON / sw; if (!h) h = 1;
    } else {
        h = ICON; w = sw * ICON / sh; if (!w) w = 1;
    }
    int left = cx - (int)w / 2, top = cy - (int)h / 2;
    for (unsigned row = 0; row < h; ++row)
        for (unsigned col = 0; col < w; ++col) {
            uint32_t pixel = task->icon[(size_t)(sy + row * sh / h) * task->icon_width + sx + col * sw / w];
            int x = left + (int)col, y = top + (int)row;
            if (x < 0 || y < 0 || (unsigned)x >= s->width || (unsigned)y >= s->height) continue;
            uint32_t *target = &s->pixels[(ptrdiff_t)x * s->x_stride + (ptrdiff_t)y * s->y_stride];
            if (task->icon_format == MP_UI_ICON_RGBA || task->icon_format == MP_UI_ICON_ARGB) {
                unsigned alpha = task->icon_format == MP_UI_ICON_RGBA ? pixel & 255 : pixel >> 24;
                uint32_t color = task->icon_format == MP_UI_ICON_RGBA ? pixel >> 8 : pixel & 0xffffff;
                if (alpha) *target = alpha == 255 ? color : mp_pixel_blend(*target, color, alpha);
            } else {
                *target = pixel & 0xffffff;
            }
        }
}

static int panel_bounds(const mp_ui_task_switcher *switcher, int manager, unsigned width, unsigned height,
                        mp_ui_bounds *panel)
{
    if (!switcher || !switcher->tasks || !switcher->count || !panel) return -1;
    int panel_width = (int)width - 2 * PADDING, limit = manager ? MANAGER_WIDTH : MAX_WIDTH;
    if (panel_width > limit) panel_width = limit;
    int panel_height = row_top() + CELL + LEGEND_GAP + FOOTER;
    if (panel_width < CELL + 2 * PADDING || (int)height < panel_height) return -1;
    mp_ui_layout_item item = {(unsigned)panel_height, 0, (unsigned)panel_width};
    return mp_ui_layout_arrange((mp_ui_bounds){0, 0, (int)width, (int)height}, MP_UI_LAYOUT_COLUMN, 0,
                                MP_UI_LAYOUT_MIDDLE, MP_UI_LAYOUT_MIDDLE, MP_UI_LAYOUT_FLOOR, &item, 1, panel);
}
int mp_task_switcher_bounds(const mp_ui_task_switcher *switcher, unsigned width, unsigned height,
                            mp_ui_bounds *panel)
{
    return panel_bounds(switcher, 0, width, height, panel);
}

static void draw(const mp_ui_task_switcher *switcher, const mp_ui_task_manager *manager,
                 const struct mp_font_surface *surface, const mp_ui_theme *theme)
{
    mp_ui_theme defaults;
    if (!theme) { defaults = mp_ui_default_theme(); theme = &defaults; }
    mp_ui_bounds box;
    if (panel_bounds(switcher, manager != NULL, surface->width, surface->height, &box)) return;
    struct mp_font_surface panel = {
        .pixels = surface->pixels + box.x * surface->x_stride + box.y * surface->y_stride,
        .width = (unsigned)box.width, .height = (unsigned)box.height,
        .x_stride = surface->x_stride, .y_stride = surface->y_stride,
    };
    for (int y = 0; y < box.height; ++y)
        for (int x = 0; x < box.width; ++x)
            put(&panel, x, y, x == 0 || x == box.width - 1 || y == 0 || y == box.height - 1 ? theme->divider
                                                                                           : theme->panel);
    /* Header: the selected task's name, centered; the switcher title stands in for a task without one. The task
     * manager appends the task's status in parentheses ("Scraper (45%)"), so no line is reserved under the icons. */
    unsigned selected = switcher->selected < switcher->count ? switcher->selected : 0;
    const char *name = switcher->tasks[selected].title && switcher->tasks[selected].title[0]
                           ? switcher->tasks[selected].title : switcher->title;
    const mp_ui_task_detail *d = manager ? detail(manager, selected) : NULL;
    char titled[192];
    if (d && d->status && d->status[0]) {
        snprintf(titled, sizeof titled, "%s (%s)", name ? name : "", d->status);
        name = titled;
    }
    struct mp_text_layout header;
    mp_text_wrap(name ? name : "", (unsigned)(box.width - 2 * PADDING), NAME, 1, MP_TEXT_ELLIPSIS, &header);
    if (header.count) {
        unsigned width = mp_font_width_px(header.lines[0], NAME);
        mp_font_draw_px(&panel, (box.width - (int)width) / 2, PADDING, NAME, header.lines[0], theme->text);
    }

    /* One page of whole cells; the page holding the selection is shown. */
    const int top = row_top();
    unsigned visible = (unsigned)(box.width - 2 * PADDING + GAP) / (CELL + GAP);
    if (visible > 64) visible = 64;
    unsigned first = selected / visible * visible, shown = switcher->count - first;
    if (shown > visible) shown = visible;
    mp_ui_layout_item cells[64];
    mp_ui_bounds placed[64];
    for (unsigned i = 0; i < shown; ++i) cells[i] = (mp_ui_layout_item){CELL, 0, CELL};
    if (mp_ui_layout_arrange((mp_ui_bounds){PADDING, top, box.width - 2 * PADDING, CELL}, MP_UI_LAYOUT_ROW, GAP,
                             MP_UI_LAYOUT_MIDDLE, MP_UI_LAYOUT_MIDDLE, MP_UI_LAYOUT_FLOOR, cells, shown, placed))
        return;
    for (unsigned i = 0; i < shown; ++i) {
        const mp_ui_task *task = &switcher->tasks[first + i];
        mp_ui_bounds cell = placed[i];
        if (first + i == selected) {
            fill(&panel, cell.x, cell.y, cell.width, cell.height, theme->focused_row);
            fill(&panel, cell.x, cell.y, cell.width, FRAME, theme->focus);
            fill(&panel, cell.x, cell.y + cell.height - FRAME, cell.width, FRAME, theme->focus);
            fill(&panel, cell.x, cell.y, FRAME, cell.height, theme->focus);
            fill(&panel, cell.x + cell.width - FRAME, cell.y, FRAME, cell.height, theme->focus);
        }
        icon(&panel, task, cell.x + cell.width / 2, cell.y + cell.height / 2, theme->text);
    }
    /* Page markers: a short bar on the side that has more tasks. */
    if (first) fill(&panel, PADDING - 14, top + CELL / 2 - 12, 4, 24, theme->muted);
    if (first + shown < switcher->count)
        fill(&panel, box.width - PADDING + 10, top + CELL / 2 - 12, 4, 24, theme->muted);

    struct mp_button_legend legends[5];
    unsigned count = 0;
    const char *accept = manager ? accept_label(switcher, d) : switcher->accept;
    if (accept)
        legends[count++] = (struct mp_button_legend){mp_ui_controls_confirm_glyph(), accept, NULL};
    if (switcher->close && switcher->tasks[selected].closable)
        legends[count++] = (struct mp_button_legend){mp_icon_font_mp1_button_x_outline, switcher->close, NULL};
    if (manager && manager->stop && d && d->can_stop)
        legends[count++] = (struct mp_button_legend){mp_icon_font_mp1_button_y_outline, manager->stop, NULL};
    if (manager && manager->force && d && d->can_force)
        legends[count++] = (struct mp_button_legend){mp_icon_font_mp1_button_select_outline, manager->force,
                                                     mp_icon_font_mp1_button_x_outline};
    if (switcher->back)
        legends[count++] = (struct mp_button_legend){mp_ui_controls_back_glyph(), switcher->back, NULL};
    mp_button_footer(&panel, legends, count, theme->text);
}
void mp_task_switcher_draw(const mp_ui_task_switcher *switcher, const struct mp_font_surface *surface,
                           const mp_ui_theme *theme)
{
    draw(switcher, NULL, surface, theme);
}
void mp_task_manager_draw(const mp_ui_task_manager *manager, const struct mp_font_surface *surface,
                          const mp_ui_theme *theme)
{
    if (manager) draw(&manager->switcher, manager, surface, theme);
}

void mp_ui_task_switcher_draw(const mp_ui_task_switcher *switcher, const mp_ui_surface *surface,
                              const mp_ui_theme *theme)
{
    if (!switcher || !surface || !surface->pixels || surface->stride < surface->width || surface->width > 8192 ||
        surface->height > 8192)
        return;
    const struct mp_font_surface target = {
        .pixels = surface->pixels, .width = surface->width, .height = surface->height,
        .x_stride = 1, .y_stride = surface->stride,
    };
    mp_task_switcher_draw(switcher, &target, theme);
}

void mp_ui_task_manager_draw(const mp_ui_task_manager *manager, const mp_ui_surface *surface,
                             const mp_ui_theme *theme)
{
    if (!manager || !surface || !surface->pixels || surface->stride < surface->width || surface->width > 8192 ||
        surface->height > 8192)
        return;
    const struct mp_font_surface target = {
        .pixels = surface->pixels, .width = surface->width, .height = surface->height,
        .x_stride = 1, .y_stride = surface->stride,
    };
    mp_task_manager_draw(manager, &target, theme);
}
