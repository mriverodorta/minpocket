/* SPDX-License-Identifier: GPL-2.0-only */
/* Image grid and full-screen image viewer (UI 1.28.0-r1; include/minpocket-gallery.h). Clay places the page
 * (mp_ui_layout_arrange) and the tiles (mp_ui_collection_bounds); the native renderer paints. The look follows the
 * Apps grid: square recessed tiles, discrete shadow pixels, a 3px focus frame on the slightly enlarged selection,
 * captions under the tiles that turn from muted to pale on selection, and legends bottom-right. */
#include "../include/minpocket-gallery.h"
#include "../include/minpocket-controls.h"
#include "../include/minpocket-document.h"
#include "../include/minpocket-layout.h"
#include "../include/minpocket-theme.h"
#include "../../button-prompts.h"
#include "../../button-prompts-extended.h"
#include "../../pixel.h"
#include "../../text-wrap.h"
#include <stdio.h>
#include <string.h>

enum {
    SIDE = 60, HEADER = 52, HEADING = 28, DETAIL = 18, GRID_TOP = 72, GRID_BOTTOM = 96, GAP = 24,
    CAPTION = 16, CAPTION_GAP = 6, FRAME = 3, GROW = 4, SHADOW = 4, SCROLL_WIDTH = 2, SCROLL_GAP = 18,
    DEFAULT_COLUMNS = 4, DEFAULT_ROWS = 3, MAX_COLUMNS = 8, MAX_ROWS = 6,
    STRIP_ALPHA = 232, TOP_STRIP = 52, BOTTOM_STRIP = 80, VIEW_CAPTION = 24,
    EMPTY_TITLE = 28, EMPTY_BODY = 19, EMPTY_WIDTH = 560,
};

static void fill(const struct mp_font_surface *s, int x, int y, int w, int h, uint32_t color)
{
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + w > (int)s->width ? (int)s->width : x + w, y1 = y + h > (int)s->height ? (int)s->height : y + h;
    for (int row = y0; row < y1; ++row)
        for (int col = x0; col < x1; ++col)
            s->pixels[(ptrdiff_t)col * s->x_stride + (ptrdiff_t)row * s->y_stride] = color;
}

static void shade(const struct mp_font_surface *s, int x, int y, int w, int h, uint32_t color, unsigned alpha)
{
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + w > (int)s->width ? (int)s->width : x + w, y1 = y + h > (int)s->height ? (int)s->height : y + h;
    for (int row = y0; row < y1; ++row)
        for (int col = x0; col < x1; ++col) {
            uint32_t *p = &s->pixels[(ptrdiff_t)col * s->x_stride + (ptrdiff_t)row * s->y_stride];
            *p = mp_pixel_blend(*p, color, alpha);
        }
}

static void frame(const struct mp_font_surface *s, mp_ui_bounds b, int width, uint32_t color)
{
    fill(s, b.x, b.y, b.width, width, color);
    fill(s, b.x, b.y + b.height - width, b.width, width, color);
    fill(s, b.x, b.y, width, b.height, color);
    fill(s, b.x + b.width - width, b.y, width, b.height, color);
}

static int image_valid(const mp_ui_image *image)
{
    return image && image->state == MP_UI_IMAGE_READY && image->pixels && image->width && image->height &&
           image->width <= 8192 && image->height <= 8192 && image->stride >= image->width && image->stride <= 8192;
}

/* The largest rectangle with the image's aspect inside box, centered (Clay places it). */
static int fitted(const mp_ui_image *image, mp_ui_bounds box, mp_ui_bounds *out)
{
    unsigned long long w = (unsigned)box.width, h = (unsigned)box.height;
    if (!w || !h)
        return -1;
    if (w * image->height > h * image->width)
        w = h * image->width / image->height;
    else
        h = w * image->height / image->width;
    if (!w || !h)
        return -1;
    mp_ui_layout_item row = {(unsigned)w, 0, (unsigned)h}, column = {(unsigned)h, 0, (unsigned)w};
    mp_ui_bounds line;
    if (mp_ui_layout_arrange(box, MP_UI_LAYOUT_COLUMN, 0, MP_UI_LAYOUT_MIDDLE, MP_UI_LAYOUT_MIDDLE,
                             MP_UI_LAYOUT_FLOOR, &column, 1, &line))
        return -1;
    line.x = box.x;
    line.width = box.width;
    return mp_ui_layout_arrange(line, MP_UI_LAYOUT_ROW, 0, MP_UI_LAYOUT_MIDDLE, MP_UI_LAYOUT_MIDDLE,
                                MP_UI_LAYOUT_FLOOR, &row, 1, out);
}

/* Nearest-neighbour scale into dst (whole pixels; 1:1 when the sizes match), clipped to the surface. */
static void blit(const struct mp_font_surface *s, const mp_ui_image *image, mp_ui_bounds dst)
{
    for (int row = 0; row < dst.height; ++row) {
        int y = dst.y + row;
        if (y < 0 || (unsigned)y >= s->height)
            continue;
        const uint32_t *line = image->pixels + (size_t)((unsigned long long)row * image->height / (unsigned)dst.height) *
                                                   image->stride;
        for (int col = 0; col < dst.width; ++col) {
            int x = dst.x + col;
            if (x < 0 || (unsigned)x >= s->width)
                continue;
            s->pixels[(ptrdiff_t)x * s->x_stride + (ptrdiff_t)y * s->y_stride] =
                line[(unsigned long long)col * image->width / (unsigned)dst.width] & 0xffffff;
        }
    }
}

static void text_fit(const struct mp_font_surface *s, int x, int y, int width, unsigned size, const char *text,
                     uint32_t color, int centered)
{
    if (!text || !*text || width <= 0)
        return;
    struct mp_text_layout line;
    mp_text_wrap(text, (unsigned)width, size, 1, MP_TEXT_ELLIPSIS, &line);
    if (!line.count)
        return;
    if (centered)
        x += (width - (int)mp_font_width_px(line.lines[0], size)) / 2;
    mp_font_draw_px(s, x, y, size, line.lines[0], color);
}

static unsigned columns_of(const mp_ui_gallery *g)
{
    return g->columns && g->columns <= MAX_COLUMNS ? g->columns : DEFAULT_COLUMNS;
}

static unsigned rows_of(const mp_ui_gallery *g)
{
    return g->rows && g->rows <= MAX_ROWS ? g->rows : DEFAULT_ROWS;
}

/* First visible item: on a row boundary, keeping the selection inside the page and the page filled at the end. */
static unsigned first_of(const mp_ui_gallery *g)
{
    unsigned columns = columns_of(g), page = columns * rows_of(g);
    if (!g->count)
        return 0;
    unsigned selected = g->selected < g->count ? g->selected : g->count - 1;
    unsigned first = g->first / columns * columns;
    if (selected < first)
        first = selected / columns * columns;
    else if (selected >= first + page)
        first = (selected / columns + 1) * columns - page;
    unsigned last_row = (g->count - 1) / columns * columns;
    unsigned latest = last_row + columns > page ? last_row + columns - page : 0;
    return first > latest ? latest : first;
}

static int grid_area(unsigned width, unsigned height, mp_ui_bounds *area)
{
    if (width < 2 * SIDE + 64 || height < GRID_TOP + GRID_BOTTOM + 64)
        return -1;
    mp_ui_layout_item rows[] = {{GRID_TOP, 0, 0}, {0, 1, 0}, {GRID_BOTTOM, 0, 0}};
    mp_ui_bounds split[3];
    if (mp_ui_layout_arrange((mp_ui_bounds){0, 0, (int)width, (int)height}, MP_UI_LAYOUT_COLUMN, 0,
                             MP_UI_LAYOUT_START, MP_UI_LAYOUT_START, MP_UI_LAYOUT_FLOOR, rows, 3, split))
        return -1;
    mp_ui_layout_item columns[] = {{SIDE, 0, 0}, {0, 1, 0}, {SIDE, 0, 0}};
    mp_ui_bounds sides[3];
    if (mp_ui_layout_arrange(split[1], MP_UI_LAYOUT_ROW, 0, MP_UI_LAYOUT_START, MP_UI_LAYOUT_START,
                             MP_UI_LAYOUT_FLOOR, columns, 3, sides))
        return -1;
    *area = sides[1];
    return 0;
}

/* One cell: the 4:3 image box over a caption line. */
static int tile(const mp_ui_gallery *g, unsigned width, unsigned height, unsigned slot, mp_ui_bounds *image,
                mp_ui_bounds *caption)
{
    mp_ui_bounds area, cell;
    unsigned columns = columns_of(g), rows = rows_of(g);
    if (slot >= columns * rows || grid_area(width, height, &area) ||
        mp_ui_collection_bounds(area, columns, rows, GAP, slot, &cell))
        return -1;
    mp_ui_layout_item parts[] = {{0, 1, 0}, {CAPTION_GAP, 0, 0}, {mp_font_line_height_px(CAPTION), 0, 0}};
    mp_ui_bounds split[3];
    if (mp_ui_layout_arrange(cell, MP_UI_LAYOUT_COLUMN, 0, MP_UI_LAYOUT_START, MP_UI_LAYOUT_START,
                             MP_UI_LAYOUT_FLOOR, parts, 3, split))
        return -1;
    const mp_ui_image shape = {NULL, 4, 3, 4, MP_UI_IMAGE_READY};
    if (fitted(&shape, split[0], image))
        return -1;
    if (caption)
        *caption = (mp_ui_bounds){cell.x, split[2].y, cell.width, split[2].height};
    return 0;
}

int mp_ui_gallery_tile_bounds(const mp_ui_gallery *gallery, unsigned width, unsigned height, unsigned slot,
                              mp_ui_bounds *image)
{
    if (!gallery || !image)
        return -1;
    return tile(gallery, width, height, slot, image, NULL);
}

void mp_ui_gallery_visible(const mp_ui_gallery *gallery, unsigned width, unsigned height, unsigned *first,
                           unsigned *count)
{
    unsigned start = 0, shown = 0;
    mp_ui_bounds area;
    if (gallery && gallery->count && !grid_area(width, height, &area)) {
        start = first_of(gallery);
        unsigned page = columns_of(gallery) * rows_of(gallery);
        shown = gallery->count - start < page ? gallery->count - start : page;
    }
    if (first)
        *first = start;
    if (count)
        *count = shown;
}

enum mp_ui_gallery_action mp_ui_gallery_key(mp_ui_gallery *g, enum mp_ui_input_key key)
{
    if (!g)
        return MP_UI_GALLERY_NONE;
    if (key == MP_UI_KEY_BACK)
        return g->back ? MP_UI_GALLERY_BACK : MP_UI_GALLERY_NONE;
    if (!g->count)
        return MP_UI_GALLERY_NONE;
    if (g->selected >= g->count)
        g->selected = g->count - 1;
    unsigned columns = columns_of(g);
    int horizontal = key == MP_UI_KEY_LEFT ? -1 : key == MP_UI_KEY_RIGHT ? 1 : 0;
    int vertical = key == MP_UI_KEY_UP ? -1 : key == MP_UI_KEY_DOWN ? 1 : 0;
    if (horizontal || vertical) {
        int next = mp_ui_collection_move(MP_THEME_GRID, columns, g->count, g->selected, horizontal, vertical);
        if (next < 0 && vertical > 0 && g->selected / columns < (g->count - 1) / columns)
            next = (int)g->count - 1; /* Down into a short last row */
        if (next < 0 || (unsigned)next == g->selected)
            return MP_UI_GALLERY_NONE;
        g->selected = (unsigned)next;
        g->first = first_of(g);
        return MP_UI_GALLERY_MOVED;
    }
    if (key == MP_UI_KEY_ACCEPT)
        return g->open ? MP_UI_GALLERY_OPEN : MP_UI_GALLERY_NONE;
    if (key == MP_UI_KEY_TOGGLE)
        return g->remove ? MP_UI_GALLERY_DELETE : MP_UI_GALLERY_NONE;
    return MP_UI_GALLERY_NONE;
}

static void heading(const struct mp_font_surface *s, const char *title, const char *detail, uint32_t text,
                    uint32_t muted)
{
    /* The OS status tray floats over the top right; the heading keeps to the left two thirds. */
    const int limit = (int)s->width * 2 / 3 - SIDE;
    int x = SIDE, y = (HEADER - (int)mp_font_line_height_px(HEADING)) / 2 + 6;
    if (title && *title) {
        int room = limit - (detail && *detail ? (int)mp_font_width_px(detail, DETAIL) + 16 : 0);
        struct mp_text_layout line;
        mp_text_wrap(title, (unsigned)(room > 64 ? room : 64), HEADING, 1, MP_TEXT_ELLIPSIS, &line);
        if (line.count) {
            mp_font_draw_px(s, x, y, HEADING, line.lines[0], text);
            x += (int)mp_font_width_px(line.lines[0], HEADING) + 16;
        }
    }
    if (detail && *detail)
        text_fit(s, x, y + HEADING - DETAIL - 1, SIDE + limit - x, DETAIL, detail, muted, 0);
}

static void legends(const struct mp_font_surface *s, const char *open, const char *remove, const char *back,
                    uint32_t color)
{
    struct mp_button_legend items[3];
    unsigned count = 0;
    if (remove)
        items[count++] = (struct mp_button_legend){mp_icon_font_mp1_button_x_outline, remove, NULL};
    if (back)
        items[count++] = (struct mp_button_legend){mp_ui_controls_back_glyph(), back, NULL};
    if (open)
        items[count++] = (struct mp_button_legend){mp_ui_controls_confirm_glyph(), open, NULL};
    mp_button_footer(s, items, count, color);
}

static void empty_state(const struct mp_font_surface *s, const mp_ui_gallery *g, const mp_ui_theme *theme)
{
    struct mp_text_layout body;
    mp_text_wrap(g->empty_message ? g->empty_message : "", EMPTY_WIDTH, EMPTY_BODY, 4, MP_TEXT_ELLIPSIS, &body);
    unsigned title_height = mp_font_line_height_px(EMPTY_TITLE), line = mp_font_line_height_px(EMPTY_BODY);
    mp_ui_layout_item parts[] = {{title_height, 0, EMPTY_WIDTH}, {12, 0, EMPTY_WIDTH},
                                 {body.count * line, 0, EMPTY_WIDTH}};
    mp_ui_bounds placed[3];
    if (mp_ui_layout_arrange((mp_ui_bounds){0, HEADER, (int)s->width, (int)s->height - HEADER - GRID_BOTTOM},
                             MP_UI_LAYOUT_COLUMN, 0, MP_UI_LAYOUT_MIDDLE, MP_UI_LAYOUT_MIDDLE, MP_UI_LAYOUT_FLOOR,
                             parts, body.count ? 3 : 1, placed))
        return;
    text_fit(s, placed[0].x, placed[0].y, placed[0].width, EMPTY_TITLE, g->empty_title ? g->empty_title : "",
             theme->text, 1);
    for (unsigned i = 0; i < body.count; ++i) {
        int width = (int)mp_font_width_px(body.lines[i], EMPTY_BODY);
        mp_font_draw_px(s, placed[2].x + (placed[2].width - width) / 2, placed[2].y + (int)(i * line), EMPTY_BODY,
                        body.lines[i], theme->muted);
    }
}

static void notice(const struct mp_font_surface *s, mp_ui_bounds box, const char *text, uint32_t color)
{
    unsigned line = mp_font_line_height_px(CAPTION);
    text_fit(s, box.x + 6, box.y + (box.height - (int)line) / 2, box.width - 12, CAPTION, text, color, 1);
}

static void gallery_draw(const mp_ui_gallery *g, const struct mp_font_surface *s, const mp_ui_theme *theme)
{
    fill(s, 0, 0, (int)s->width, (int)s->height, theme->background);
    heading(s, g->heading, g->detail, theme->text, theme->muted);
    if (!g->count) {
        empty_state(s, g, theme);
        legends(s, NULL, NULL, g->back, theme->text);
        return;
    }
    const uint32_t recess = mp_theme_color(MP_TC_RECESS), shadow = mp_theme_color(MP_TC_SHADOW);
    unsigned first = first_of(g), page = columns_of(g) * rows_of(g);
    unsigned selected = g->selected < g->count ? g->selected : g->count - 1;
    mp_ui_bounds focus_box = {0}, focus_caption = {0};
    mp_ui_gallery_item focus_item = {0};
    int focus_ok = 0;
    for (unsigned slot = 0; slot < page && first + slot < g->count; ++slot) {
        mp_ui_bounds box, caption;
        if (tile(g, s->width, s->height, slot, &box, &caption))
            return;
        mp_ui_gallery_item item = {.image = {.state = MP_UI_IMAGE_LOADING}};
        if (!g->item || g->item(g->data, first + slot, &item))
            item.image.state = MP_UI_IMAGE_FAILED;
        if (first + slot == selected) { /* drawn last, over its neighbours' shadows */
            focus_box = box;
            focus_caption = caption;
            focus_item = item;
            focus_ok = 1;
            continue;
        }
        fill(s, box.x + SHADOW, box.y + SHADOW, box.width, box.height, shadow);
        fill(s, box.x, box.y, box.width, box.height, recess);
        mp_ui_bounds picture;
        if (image_valid(&item.image) && !fitted(&item.image, box, &picture))
            blit(s, &item.image, picture);
        else if (item.image.state == MP_UI_IMAGE_FAILED)
            notice(s, box, "Cannot open", theme->muted);
        text_fit(s, caption.x, caption.y, caption.width, CAPTION, item.caption, theme->muted, 1);
    }
    if (focus_ok) {
        /* Selection enlarges the tile around its center (like Apps) and frames it in the focus color. */
        mp_ui_bounds big = {focus_box.x - GROW, focus_box.y - GROW * 3 / 4, focus_box.width + 2 * GROW,
                            focus_box.height + 2 * (GROW * 3 / 4)};
        fill(s, big.x + SHADOW, big.y + SHADOW, big.width, big.height, shadow);
        fill(s, big.x, big.y, big.width, big.height, recess);
        mp_ui_bounds inner = {big.x + FRAME, big.y + FRAME, big.width - 2 * FRAME, big.height - 2 * FRAME}, picture;
        if (image_valid(&focus_item.image) && !fitted(&focus_item.image, inner, &picture))
            blit(s, &focus_item.image, picture);
        else if (focus_item.image.state == MP_UI_IMAGE_FAILED)
            notice(s, inner, "Cannot open", theme->text);
        frame(s, big, FRAME, theme->focus);
        text_fit(s, focus_caption.x, focus_caption.y + GROW, focus_caption.width, CAPTION, focus_item.caption,
                 theme->text, 1);
    }
    /* Scroll marker: a thin track right of the grid, only when the items do not fit one page. */
    mp_ui_bounds area;
    if (g->count > page && !grid_area(s->width, s->height, &area)) {
        unsigned columns = columns_of(g), total_rows = (g->count + columns - 1) / columns, rows = rows_of(g);
        int track = area.height, thumb = (int)((unsigned long long)track * rows / total_rows);
        if (thumb < 18)
            thumb = 18;
        int offset = (int)((unsigned long long)(track - thumb) * (first / columns) / (total_rows - rows));
        int x = area.x + area.width + SCROLL_GAP;
        fill(s, x, area.y, SCROLL_WIDTH, track, theme->divider);
        fill(s, x, area.y + offset, SCROLL_WIDTH, thumb, theme->muted);
    }
    legends(s, g->open, g->remove, g->back, theme->text);
}

static int surface_of(const mp_ui_surface *surface, struct mp_font_surface *out)
{
    if (!surface || !surface->pixels || surface->stride < surface->width || surface->width > 8192 ||
        surface->height > 8192 || !surface->width || !surface->height)
        return -1;
    *out = (struct mp_font_surface){.pixels = surface->pixels, .width = surface->width, .height = surface->height,
                                    .x_stride = 1, .y_stride = surface->stride};
    return 0;
}

void mp_ui_gallery_draw(const mp_ui_gallery *gallery, const mp_ui_surface *surface, const mp_ui_theme *theme)
{
    struct mp_font_surface s;
    if (!gallery || surface_of(surface, &s))
        return;
    mp_ui_theme defaults;
    if (!theme) {
        defaults = mp_ui_default_theme();
        theme = &defaults;
    }
    gallery_draw(gallery, &s, theme);
}

enum mp_ui_gallery_action mp_ui_image_viewer_key(mp_ui_image_viewer *v, enum mp_ui_input_key key)
{
    if (!v)
        return MP_UI_GALLERY_NONE;
    switch (key) {
    case MP_UI_KEY_LEFT:
        if (!v->count || !v->index)
            return MP_UI_GALLERY_NONE;
        v->index = (v->index < v->count ? v->index : v->count) - 1;
        return MP_UI_GALLERY_MOVED;
    case MP_UI_KEY_RIGHT:
        if (v->index + 1 >= v->count)
            return MP_UI_GALLERY_NONE;
        ++v->index;
        return MP_UI_GALLERY_MOVED;
    case MP_UI_KEY_MENU:
        v->hide_details = !v->hide_details;
        return MP_UI_GALLERY_CHANGED;
    case MP_UI_KEY_TOGGLE: return v->remove && v->count ? MP_UI_GALLERY_DELETE : MP_UI_GALLERY_NONE;
    case MP_UI_KEY_BACK: return v->back ? MP_UI_GALLERY_BACK : MP_UI_GALLERY_NONE;
    default: return MP_UI_GALLERY_NONE;
    }
}

static void viewer_draw(const mp_ui_image_viewer *v, const struct mp_font_surface *s, const mp_ui_theme *theme)
{
    fill(s, 0, 0, (int)s->width, (int)s->height, theme->background);
    const mp_ui_bounds whole = {0, 0, (int)s->width, (int)s->height};
    const mp_ui_image *shown = image_valid(&v->image) ? &v->image : image_valid(&v->preview) ? &v->preview : NULL;
    mp_ui_bounds picture;
    if (shown && !fitted(shown, whole, &picture))
        blit(s, shown, picture);
    else if (v->image.state == MP_UI_IMAGE_FAILED)
        text_fit(s, 0, (int)s->height / 2 - 12, (int)s->width, EMPTY_BODY, "This screenshot cannot be opened.",
                 theme->muted, 1);
    if (v->hide_details)
        return;
    /* Nearly opaque Storm strips: screenshots of the UI are full of pixel text that bled through the caption-strip alpha (176). */
    shade(s, 0, 0, (int)s->width, TOP_STRIP, theme->background, STRIP_ALPHA);
    shade(s, 0, (int)s->height - BOTTOM_STRIP, (int)s->width, BOTTOM_STRIP, theme->background, STRIP_ALPHA);
    const int limit = (int)s->width * 2 / 3 - 24;
    int y = (TOP_STRIP - (int)mp_font_line_height_px(VIEW_CAPTION)) / 2 + 4, x = 24;
    if (v->caption && *v->caption) {
        int room = limit - (v->detail && *v->detail ? (int)mp_font_width_px(v->detail, DETAIL) + 16 : 0);
        struct mp_text_layout line;
        mp_text_wrap(v->caption, (unsigned)(room > 64 ? room : 64), VIEW_CAPTION, 1, MP_TEXT_ELLIPSIS, &line);
        if (line.count) {
            mp_font_draw_px(s, x, y, VIEW_CAPTION, line.lines[0], theme->text);
            x += (int)mp_font_width_px(line.lines[0], VIEW_CAPTION) + 16;
        }
    }
    if (v->detail && *v->detail)
        text_fit(s, x, y + VIEW_CAPTION - DETAIL - 1, 24 + limit - x, DETAIL, v->detail, theme->muted, 0);
    if (v->count) {
        char position[32];
        snprintf(position, sizeof position, "%u / %u", (v->index < v->count ? v->index : v->count - 1) + 1, v->count);
        mp_font_draw_px(s, 24, (int)s->height - MP_BUTTON_FOOTER_MARGIN - 32 + (32 - MP_BUTTON_FOOTER_TEXT) / 2,
                        MP_BUTTON_FOOTER_TEXT, position, theme->muted);
    }
    struct mp_button_legend items[4];
    unsigned count = 0;
    if (v->count > 1)
        items[count++] = (struct mp_button_legend){mp_icon_font_mp1_button_left_outline, "Browse",
                                                   mp_icon_font_mp1_button_right_outline};
    items[count++] = (struct mp_button_legend){mp_icon_font_mp1_button_y_outline, "Hide", NULL};
    if (v->remove && v->count)
        items[count++] = (struct mp_button_legend){mp_icon_font_mp1_button_x_outline, v->remove, NULL};
    if (v->back)
        items[count++] = (struct mp_button_legend){mp_ui_controls_back_glyph(), v->back, NULL};
    mp_button_footer(s, items, count, theme->text);
}

void mp_ui_image_viewer_draw(const mp_ui_image_viewer *viewer, const mp_ui_surface *surface,
                             const mp_ui_theme *theme)
{
    struct mp_font_surface s;
    if (!viewer || surface_of(surface, &s))
        return;
    mp_ui_theme defaults;
    if (!theme) {
        defaults = mp_ui_default_theme();
        theme = &defaults;
    }
    viewer_draw(viewer, &s, theme);
}
