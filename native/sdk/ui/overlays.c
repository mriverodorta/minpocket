/* SPDX-License-Identifier: GPL-2.0-only */
#include "internal.h"
#include <stdlib.h>

enum { UI_OVERLAY_DEPTH = 8, UI_MENU_LIMIT = 64 };
enum layer_kind { DRAWER, MENU, CONFIRMATION };

struct layer {
    enum layer_kind kind;
    union {
        struct { const char *title; unsigned width; enum mp_ui_alignment edge; mp_ui_list *list; } drawer;
        struct {
            mp_ui_bounds anchor;
            mp_ui_menu_item items[UI_MENU_LIMIT];
            size_t count, focus, first, visible;
        } menu;
        struct { mp_ui_confirmation config; int accepting; } dialog;
    };
};

struct mp_ui_overlays { unsigned depth; struct layer layers[UI_OVERLAY_DEPTH]; };

mp_ui_overlays *mp_ui_overlays_open(void) { return calloc(1, sizeof(mp_ui_overlays)); }
void mp_ui_overlays_close(mp_ui_overlays *overlays) { free(overlays); }
int mp_ui_overlays_active(const mp_ui_overlays *overlays) { return overlays && overlays->depth; }

static struct layer *push(mp_ui_overlays *overlays, enum layer_kind kind)
{
    if (!overlays || overlays->depth == UI_OVERLAY_DEPTH)
        return NULL;
    struct layer *layer = &overlays->layers[overlays->depth++];
    memset(layer, 0, sizeof *layer);
    layer->kind = kind;
    return layer;
}

int mp_ui_drawer_open(mp_ui_overlays *overlays, const char *title, unsigned width,
                      enum mp_ui_alignment edge, mp_ui_list *list)
{
    if (!list || width > 8192 || (edge != MP_UI_LEFT && edge != MP_UI_RIGHT))
        return -1;
    struct layer *layer = push(overlays, DRAWER);
    if (!layer)
        return -1;
    layer->drawer.title = title;
    layer->drawer.width = width;
    layer->drawer.edge = edge;
    layer->drawer.list = list;
    return 0;
}

int mp_ui_menu_open(mp_ui_overlays *overlays, mp_ui_bounds anchor,
                    const mp_ui_menu_item *items, size_t count)
{
    if (!items || !count || count > UI_MENU_LIMIT)
        return -1;
    for (size_t i = 0; i < count; ++i)
        if (!items[i].label || !*items[i].label)
            return -1;
    struct layer *layer = push(overlays, MENU);
    if (!layer)
        return -1;
    layer->menu.anchor = anchor;
    layer->menu.count = count;
    layer->menu.focus = SIZE_MAX;
    memcpy(layer->menu.items, items, count * sizeof *items);
    for (size_t i = 0; i < count; ++i)
        if (!items[i].disabled) {
            layer->menu.focus = i;
            break;
        }
    return 0;
}

int mp_ui_confirmation_open(mp_ui_overlays *overlays, const mp_ui_confirmation *config)
{
    if (!config || !config->title || !*config->title || !config->accept || !*config->accept)
        return -1;
    struct layer *layer = push(overlays, CONFIRMATION);
    if (!layer)
        return -1;
    layer->dialog.config = *config;
    layer->dialog.accepting = !config->destructive;
    return 0;
}

void mp_ui_overlay_dismiss(mp_ui_overlays *overlays)
{
    if (mp_ui_overlays_active(overlays))
        --overlays->depth;
}

static void menu_reveal(struct layer *layer)
{
    if (layer->menu.focus == SIZE_MAX || !layer->menu.visible)
        return;
    if (layer->menu.focus < layer->menu.first)
        layer->menu.first = layer->menu.focus;
    if (layer->menu.focus - layer->menu.first >= layer->menu.visible)
        layer->menu.first = layer->menu.focus - layer->menu.visible + 1;
    size_t max = layer->menu.count - layer->menu.visible;
    if (layer->menu.first > max)
        layer->menu.first = max;
}

mp_ui_result mp_ui_overlay_key(mp_ui_overlays *overlays, enum mp_ui_input_key key)
{
    if (!mp_ui_overlays_active(overlays) || key == MP_UI_KEY_NONE)
        return ui_result(MP_UI_IGNORED);
    if (key == MP_UI_KEY_BACK) {
        mp_ui_overlay_dismiss(overlays);
        return ui_result(MP_UI_CANCEL);
    }
    struct layer *layer = &overlays->layers[overlays->depth - 1];
    if (layer->kind == DRAWER) {
        mp_ui_result result = mp_ui_list_key(layer->drawer.list, key);
        return result.kind == MP_UI_IGNORED ? ui_result(MP_UI_HANDLED) : result;
    }
    if (layer->kind == MENU && layer->menu.focus != SIZE_MAX) {
        int focus = (int)layer->menu.focus;
        if (key == MP_UI_KEY_UP || key == MP_UI_KEY_DOWN) {
            int step = key == MP_UI_KEY_UP ? -1 : 1;
            for (int i = focus + step; i >= 0 && i < (int)layer->menu.count; i += step)
                if (!layer->menu.items[i].disabled) {
                    layer->menu.focus = (size_t)i;
                    break;
                }
            menu_reveal(layer);
        }
        if (key == MP_UI_KEY_ACCEPT) {
            uint32_t action = layer->menu.items[focus].id;
            mp_ui_overlay_dismiss(overlays);
            return (mp_ui_result){MP_UI_ACTIVATE, (size_t)focus, action};
        }
    }
    if (layer->kind == CONFIRMATION) {
        if (key == MP_UI_KEY_LEFT || key == MP_UI_KEY_RIGHT)
            layer->dialog.accepting = key == MP_UI_KEY_RIGHT;
        if (key == MP_UI_KEY_ACCEPT) {
            mp_ui_result result = ui_result(layer->dialog.accepting ? MP_UI_ACTIVATE : MP_UI_CANCEL);
            if (layer->dialog.accepting)
                result.action = layer->dialog.config.action;
            mp_ui_overlay_dismiss(overlays);
            return result;
        }
    }
    return ui_result(MP_UI_HANDLED);
}

static void render_drawer(struct layer *layer, const mp_ui_surface *surface,
                          const mp_ui_theme *theme, int focused)
{
    int width = ui_min((int)surface->width, layer->drawer.width ? (int)layer->drawer.width : 420);
    int height = (int)surface->height;
    mp_ui_layout_item drawer_item={(unsigned)width,0,0};mp_ui_bounds box;
    if(mp_ui_layout_arrange(ui_viewport(surface),MP_UI_LAYOUT_ROW,0,layer->drawer.edge==MP_UI_LEFT?MP_UI_LAYOUT_START:MP_UI_LAYOUT_END,MP_UI_LAYOUT_START,MP_UI_LAYOUT_FLOOR,&drawer_item,1,&box))return;
    int x=box.x;
    ui_fill(surface, box, theme->panel);
    int title = layer->drawer.title && *layer->drawer.title ? 58 : 0;
    ui_text(surface, (mp_ui_bounds){x + UI_PAD, 0, width - UI_PAD * 2, title},
            box, UI_TITLE, layer->drawer.title, MP_UI_LEFT, theme->text);
    mp_ui_layout_item panes[]={{(unsigned)title,0,0},{0,1,0}};mp_ui_bounds panes_box[2];
    if(mp_ui_layout_arrange(box,MP_UI_LAYOUT_COLUMN,0,MP_UI_LAYOUT_START,MP_UI_LAYOUT_START,MP_UI_LAYOUT_FLOOR,panes,2,panes_box))return;
    mp_ui_list_draw(layer->drawer.list,surface,panes_box[1],theme,focused);
    int edge = layer->drawer.edge == MP_UI_LEFT ? x + width - 1 : x;
    ui_fill(surface, (mp_ui_bounds){edge, 0, 1, height}, theme->divider);
}

static void render_menu(struct layer *layer, const mp_ui_surface *surface, const mp_ui_theme *theme)
{
    int sw = (int)surface->width, sh = (int)surface->height;
    int width = ui_min(380, sw);
    int visible = ui_min((int)layer->menu.count, (sh - 8) / UI_MENU_ROW);
    if (visible <= 0)
        return;
    layer->menu.visible = (size_t)visible;
    menu_reveal(layer);
    int height = visible * UI_MENU_ROW + 8;
    mp_ui_bounds anchor = ui_intersect(layer->menu.anchor, ui_viewport(surface));
    int x = ui_min(anchor.x + anchor.width, sw - width);
    int y = ui_min(anchor.y, sh - height);
    mp_ui_bounds box = {x, y, width, height};
    ui_fill(surface, box, theme->panel);
    ui_outline(surface, box, theme->divider);
    mp_ui_layout_item items[64];mp_ui_bounds rows[64];
    for(int i=0;i<visible;i++)items[i]=(mp_ui_layout_item){UI_MENU_ROW,0,0};
    if(mp_ui_layout_arrange((mp_ui_bounds){x+4,y+4,width-8,height-8},MP_UI_LAYOUT_COLUMN,0,MP_UI_LAYOUT_START,MP_UI_LAYOUT_START,MP_UI_LAYOUT_FLOOR,items,(unsigned)visible,rows))return;
    for (int offset = 0; offset < visible; ++offset) {
        size_t index = layer->menu.first + (size_t)offset;
        const mp_ui_menu_item *item = &layer->menu.items[index];
        mp_ui_bounds row = rows[offset];
        if (index == layer->menu.focus) {
            ui_fill(surface, row, theme->focused_row);
            ui_outline(surface, row, theme->focus);
        }
        ui_text(surface, (mp_ui_bounds){row.x + 14, row.y, row.width - 28, row.height},
                row, UI_BODY, item->label, MP_UI_LEFT, item->disabled ? theme->disabled : theme->text);
    }
    if ((size_t)visible < layer->menu.count) {
        int track = visible * UI_MENU_ROW;
        int thumb = ui_max(6, track * visible / (int)layer->menu.count);
        int start = (track - thumb) * (int)layer->menu.first / ((int)layer->menu.count - visible);
        ui_fill(surface, (mp_ui_bounds){x + width - 4, y + 4 + start, 2, thumb}, theme->muted);
    }
}

static void render_confirmation(struct layer *layer, const mp_ui_surface *surface,
                                const mp_ui_theme *theme)
{
    const mp_ui_confirmation *config = &layer->dialog.config;
    int sh = (int)surface->height;
    int width = ui_min(640, (int)surface->width - 24), content = width - 48;
    if (content <= 0 || sh < 144)
        return;
    unsigned line_height = mp_font_line_height_px(UI_BODY);
    unsigned max_lines = (unsigned)(sh - 140) / line_height;
    struct mp_text_layout message;
    mp_text_wrap(config->message, (unsigned)content, UI_BODY, max_lines, MP_TEXT_ELLIPSIS, &message);
    int height = 128 + (int)message.box_height;
    mp_ui_layout_item dialog={(unsigned)height,0,(unsigned)width};mp_ui_bounds box;
    if(mp_ui_layout_arrange(ui_viewport(surface),MP_UI_LAYOUT_COLUMN,0,MP_UI_LAYOUT_MIDDLE,MP_UI_LAYOUT_MIDDLE,MP_UI_LAYOUT_FLOOR,&dialog,1,&box))return;
    ui_fill(surface, box, theme->panel);
    ui_outline(surface, box, theme->divider);
    int left = box.x + 24;
    mp_ui_layout_item content_items[]={{12,0,0},{44,0,0},{5,0,0},{message.box_height,0,0},{9,0,0},{42,0,0},{16,0,0}};mp_ui_bounds content_boxes[7];
    if(mp_ui_layout_arrange((mp_ui_bounds){left,box.y,content,height},MP_UI_LAYOUT_COLUMN,0,MP_UI_LAYOUT_START,MP_UI_LAYOUT_START,MP_UI_LAYOUT_FLOOR,content_items,7,content_boxes))return;
    ui_text(surface,content_boxes[1],box,UI_TITLE,config->title,MP_UI_LEFT,theme->text);
    for(unsigned i=0;i<message.count;i++)ui_text(surface,(mp_ui_bounds){content_boxes[3].x,content_boxes[3].y+(int)(i*line_height),content,(int)line_height},box,UI_BODY,message.lines[i],MP_UI_LEFT,theme->text);
    int button_width = ui_min(196, (content - 10) / 2);
    mp_ui_layout_item buttons[]={{(unsigned)button_width,0,42},{(unsigned)button_width,0,42}};mp_ui_bounds button_boxes[2];
    if(mp_ui_layout_arrange(content_boxes[5],MP_UI_LAYOUT_ROW,10,MP_UI_LAYOUT_END,MP_UI_LAYOUT_START,MP_UI_LAYOUT_FLOOR,buttons,2,button_boxes))return;
    for (int i = 0; i < 2; ++i) {
        mp_ui_bounds button = button_boxes[i];
        int focus = i == layer->dialog.accepting;
        ui_fill(surface, button, focus ? theme->focused_row : theme->background);
        ui_outline(surface, button, focus ? theme->focus : theme->divider);
        const char *label = i ? config->accept : config->cancel ? config->cancel : "Cancel";
        ui_text(surface, (mp_ui_bounds){button.x + 8, button.y, button.width - 16, button.height},
                button, UI_BODY, label, MP_UI_CENTER, i && config->destructive ? theme->danger : theme->text);
    }
}

void mp_ui_overlay_draw(mp_ui_overlays *overlays, const mp_ui_surface *surface,
                        const mp_ui_theme *theme)
{
    if (!mp_ui_overlays_active(overlays) || !ui_surface_valid(surface))
        return;
    mp_ui_theme defaults = mp_ui_default_theme();
    if (!theme)
        theme = &defaults;
    for (unsigned i = 0; i < overlays->depth; ++i) {
        struct layer *layer = &overlays->layers[i];
        if (layer->kind != MENU)
            ui_dim(surface);
        if (layer->kind == DRAWER)
            render_drawer(layer, surface, theme, i + 1 == overlays->depth);
        else if (layer->kind == MENU)
            render_menu(layer, surface, theme);
        else
            render_confirmation(layer, surface, theme);
    }
}
