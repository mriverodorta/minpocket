/* SPDX-License-Identifier: GPL-2.0-only */
#include "internal.h"
#include <stdlib.h>

struct mp_ui_list {
    mp_ui_list_config config;
    mp_ui_column columns[MP_UI_MAX_COLUMNS];
    size_t count, focus, first, visible;
    mp_ui_bounds rows;
    int header;
};

mp_ui_list *mp_ui_list_open(const mp_ui_list_config *config)
{
    if (!config || !config->columns || !config->row || !config->column_count ||
        config->column_count > MP_UI_MAX_COLUMNS ||
        (config->row_height && (config->row_height < 26 || config->row_height > 256)))
        return NULL;
    for (unsigned i = 0; i < config->column_count; ++i)
        if (config->columns[i].width > 8192 || config->columns[i].weight > 8192 ||
            config->columns[i].align < MP_UI_LEFT || config->columns[i].align > MP_UI_RIGHT)
            return NULL;
    mp_ui_list *list = calloc(1, sizeof *list);
    if (!list)
        return NULL;
    list->config = *config;
    list->config.row_height = config->row_height ? config->row_height : UI_MENU_ROW;
    memcpy(list->columns, config->columns, config->column_count * sizeof *list->columns);
    list->config.columns = list->columns;
    for (unsigned i = 0; i < config->column_count; ++i)
        list->header |= list->columns[i].title && *list->columns[i].title;
    list->focus = SIZE_MAX;
    return list;
}

void mp_ui_list_close(mp_ui_list *list) { free(list); }

static void reveal(mp_ui_list *list)
{
    if (!list->visible)
        return;
    if (list->focus != SIZE_MAX) {
        if (list->focus < list->first)
            list->first = list->focus;
        if (list->focus - list->first >= list->visible)
            list->first = list->focus - list->visible + 1;
    }
    size_t max = list->count > list->visible ? list->count - list->visible : 0;
    if (list->first > max)
        list->first = max;
}

static int selectable(const mp_ui_list *list, size_t index)
{
    mp_ui_row row = {0};
    return !list->config.row(list->config.data, index, &row) && !(row.flags & MP_UI_ROW_DISABLED);
}

static size_t seek(const mp_ui_list *list, size_t start, int direction)
{
    for (size_t i = start; i < list->count;) {
        if (selectable(list, i))
            return i;
        if (direction < 0 && !i)
            break;
        i = direction < 0 ? i - 1 : i + 1;
    }
    return SIZE_MAX;
}

void mp_ui_list_count(mp_ui_list *list, size_t count)
{
    if (!list)
        return;
    list->count = count;
    size_t at = 0;
    if (count && list->focus != SIZE_MAX)
        at = list->focus < count ? list->focus : count - 1;
    list->focus = seek(list, at, 1);
    if (list->focus == SIZE_MAX && at && at < count)
        list->focus = seek(list, at - 1, -1);
    if (list->first >= count)
        list->first = 0;
    reveal(list);
}

size_t mp_ui_list_focused(const mp_ui_list *list) { return list ? list->focus : SIZE_MAX; }

int mp_ui_list_focus(mp_ui_list *list, size_t row)
{
    if (!list || row >= list->count || !selectable(list, row))
        return -1;
    list->focus = row;
    reveal(list);
    return 0;
}

mp_ui_result mp_ui_list_key(mp_ui_list *list, enum mp_ui_input_key key)
{
    if (!list)
        return ui_result(MP_UI_IGNORED);
    if (key == MP_UI_KEY_UP || key == MP_UI_KEY_DOWN) {
        int down = key == MP_UI_KEY_DOWN;
        size_t next = SIZE_MAX;
        if (list->focus == SIZE_MAX)
            next = seek(list, down ? 0 : list->count - (list->count != 0), down ? 1 : -1);
        else if (down)
            next = seek(list, list->focus + 1, 1);
        else if (list->focus)
            next = seek(list, list->focus - 1, -1);
        if (next != SIZE_MAX)
            list->focus = next;
        reveal(list);
        return (mp_ui_result){MP_UI_HANDLED, list->focus, 0};
    }
    if (list->focus == SIZE_MAX || !selectable(list, list->focus))
        return ui_result(MP_UI_IGNORED);
    switch (key) {
    case MP_UI_KEY_ACCEPT: return (mp_ui_result){MP_UI_ACTIVATE, list->focus, 0};
    case MP_UI_KEY_TOGGLE: return (mp_ui_result){MP_UI_TOGGLED, list->focus, 0};
    case MP_UI_KEY_MENU: return (mp_ui_result){MP_UI_MENU, list->focus, 0};
    default: return ui_result(MP_UI_IGNORED);
    }
}

static void column_widths(const mp_ui_list *list, int total, unsigned *widths)
{
    unsigned fixed = 0, weights = 0;
    for (unsigned i = 0; i < list->config.column_count; ++i) {
        fixed += list->columns[i].width;
        if (!list->columns[i].width)
            weights += list->columns[i].weight ? list->columns[i].weight : 1;
    }
    unsigned remaining = fixed < (unsigned)total ? (unsigned)total - fixed : 0;
    unsigned used = 0, cumulative = 0;
    for (unsigned i = 0; i < list->config.column_count; ++i) {
        const mp_ui_column *column = &list->columns[i];
        if (column->width) {
            widths[i] = fixed > (unsigned)total ? column->width * (unsigned)total / fixed : column->width;
        } else {
            unsigned before = cumulative;
            cumulative += column->weight ? column->weight : 1;
            widths[i] = remaining * cumulative / weights - remaining * before / weights;
        }
        used += widths[i];
    }
    widths[list->config.column_count - 1] += (unsigned)total - used;
}

static void cells(mp_ui_list *list, const mp_ui_surface *surface, mp_ui_bounds box,
                  const unsigned *widths, const mp_ui_row *row, uint32_t color)
{
    mp_ui_layout_item items[MP_UI_MAX_COLUMNS];mp_ui_bounds boxes[MP_UI_MAX_COLUMNS];
    for(unsigned i=0;i<list->config.column_count;i++)items[i]=(mp_ui_layout_item){widths[i],0,0};
    if(mp_ui_layout_arrange((mp_ui_bounds){box.x+10,box.y,box.width-20,box.height},MP_UI_LAYOUT_ROW,0,MP_UI_LAYOUT_START,MP_UI_LAYOUT_START,MP_UI_LAYOUT_FLOOR,items,list->config.column_count,boxes))return;
    for(unsigned i=0;i<list->config.column_count;i++){
        const mp_ui_column *column=&list->columns[i];
        mp_ui_bounds cell={boxes[i].x+6,boxes[i].y,boxes[i].width-12,boxes[i].height};
        if(row&&row->cells[i].kind==MP_UI_ICON)ui_mask(surface,cell,box,&row->cells[i],column->align,color);
        else ui_text(surface,cell,box,row?UI_BODY:UI_SMALL,row?row->cells[i].text:column->title,column->align,color);
    }

}

void mp_ui_list_draw(mp_ui_list *list, const mp_ui_surface *surface, mp_ui_bounds bounds,
                    const mp_ui_theme *theme, int focused)
{
    if (!list || !ui_surface_valid(surface))
        return;
    mp_ui_theme defaults = mp_ui_default_theme();
    if (!theme)
        theme = &defaults;
    bounds = ui_intersect(bounds, ui_viewport(surface));
    const int row_height = (int)list->config.row_height;
    const int heading = list->header ? ui_min(38, bounds.height) : 0;
    mp_ui_layout_item areas[]={{(unsigned)heading,0,0},{0,1,0}};mp_ui_bounds area_boxes[2];
    if(mp_ui_layout_arrange(bounds,MP_UI_LAYOUT_COLUMN,0,MP_UI_LAYOUT_START,MP_UI_LAYOUT_START,MP_UI_LAYOUT_FLOOR,areas,2,area_boxes))return;
    list->rows = area_boxes[1];
    list->visible = (size_t)(list->rows.height / row_height);
    reveal(list);
    ui_fill(surface, bounds, theme->panel);
    if (bounds.width <= 20)
        return;
    unsigned widths[MP_UI_MAX_COLUMNS];
    column_widths(list, bounds.width - 20, widths);
    if (heading) {
        mp_ui_bounds header = {bounds.x, bounds.y, bounds.width, heading};
        cells(list, surface, header, widths, NULL, theme->muted);
        ui_fill(surface, (mp_ui_bounds){header.x, header.y + heading - 1, header.width, 1}, theme->divider);
    }
    if (!list->count) {
        ui_text(surface, list->rows, list->rows, UI_BODY, list->config.empty_text, MP_UI_CENTER, theme->muted);
        return;
    }
    size_t visible=list->visible<list->count-list->first?list->visible:list->count-list->first;
    mp_ui_layout_item row_items[64];mp_ui_bounds row_boxes[64];
    int row_top=list->rows.y;
    for (size_t offset = 0; offset < visible; ++offset) {
        if(offset%64==0){
            unsigned batch=(unsigned)(visible-offset>64?64:visible-offset);
            for(unsigned i=0;i<batch;i++)row_items[i]=(mp_ui_layout_item){(unsigned)row_height,0,0};
            if(mp_ui_layout_arrange((mp_ui_bounds){list->rows.x,row_top,list->rows.width,list->rows.height-(row_top-list->rows.y)},MP_UI_LAYOUT_COLUMN,0,MP_UI_LAYOUT_START,MP_UI_LAYOUT_START,MP_UI_LAYOUT_FLOOR,row_items,batch,row_boxes))return;
            row_top=row_boxes[batch-1].y+row_boxes[batch-1].height;
        }
        size_t index = list->first + offset;
        mp_ui_row row = {0};
        if (list->config.row(list->config.data, index, &row))
            continue;
        mp_ui_bounds box = row_boxes[offset%64];
        const int selected = focused && index == list->focus && !(row.flags & MP_UI_ROW_DISABLED);
        if (selected) {
            ui_fill(surface, box, theme->focused_row);
            ui_outline(surface, box, theme->focus);
        }
        if (row.flags & MP_UI_ROW_MARKED)
            ui_fill(surface, (mp_ui_bounds){box.x + 5, box.y + box.height / 2 - 3, 6, 6}, theme->focus);
        cells(list, surface, box, widths, &row, row.flags & MP_UI_ROW_DISABLED ? theme->disabled : theme->text);
    }
    if (list->visible && list->count > list->visible) {
        int track = list->rows.height;
        int length = ui_max(8, (int)((double)track * list->visible / list->count));
        int start = (int)((double)(track - length) * list->first / (list->count - list->visible));
        ui_fill(surface, (mp_ui_bounds){bounds.x + bounds.width - 4, list->rows.y + start, 3, length}, theme->muted);
    }
}

int mp_ui_list_row_bounds(const mp_ui_list *list, size_t row, mp_ui_bounds *bounds)
{
    if (!list || !bounds || row >= list->count || row < list->first || row - list->first >= list->visible)
        return 0;
    *bounds = list->rows;
    bounds->height = (int)list->config.row_height;
    bounds->y += (int)(row - list->first) * bounds->height;
    return 1;
}
