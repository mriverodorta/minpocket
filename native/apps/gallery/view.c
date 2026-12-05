// SPDX-License-Identifier: GPL-2.0-only
#include "view.h"
#include <stdio.h>
#include <string.h>

static int item(void *data, unsigned index, mp_ui_gallery_item *out)
{
    struct gallery_view *v = data;
    if (index >= v->model.count)
        return -1;
    out->image = gm_thumbnail(&v->model, index);
    out->caption = v->model.shots[index].time;
    return 0;
}

static unsigned clamp(unsigned index, unsigned count)
{
    return count && index >= count ? count - 1 : count ? index : 0;
}

/* Heading and legends follow the current selection. */
static void describe(struct gallery_view *v)
{
    struct gm_model *m = &v->model;
    v->grid.count = m->count;
    v->grid.selected = clamp(v->grid.selected, m->count);
    v->viewer.count = m->count;
    v->viewer.index = clamp(v->viewer.index, m->count);
    if (!m->count) {
        v->grid.heading = v->grid.detail = NULL;
        return;
    }
    const struct gm_shot *s = &m->shots[v->grid.selected];
    snprintf(v->heading, sizeof v->heading, "%s", s->caption);
    snprintf(v->detail, sizeof v->detail, "%u of %u", v->grid.selected + 1, m->count); /* tiles show dates */
    v->grid.heading = v->heading;
    v->grid.detail = v->detail;
    const struct gm_shot *shown = &m->shots[v->viewer.index];
    snprintf(v->viewer_detail, sizeof v->viewer_detail, "%s", shown->date);
    v->viewer.caption = shown->caption;
    v->viewer.detail = v->viewer_detail;
}

void gv_open(struct gallery_view *v, const char *dir)
{
    memset(v, 0, sizeof *v);
    v->grid = (mp_ui_gallery){.item = item, .data = v, .empty_title = "No screenshots yet",
                              .empty_message = "Press M + R1 to save the screen. Your screenshots appear here.",
                              .open = "View", .remove = "Delete", .back = "Back"};
    v->viewer = (mp_ui_image_viewer){.remove = "Delete", .back = "Back"};
    mp_ui_bounds tile = {0};
    if (mp_ui_gallery_tile_bounds(&v->grid, GV_WIDTH, GV_HEIGHT, 0, &tile))
        tile = (mp_ui_bounds){0, 0, 184, 138};
    gm_init(&v->model, dir, (unsigned)tile.width & ~1u, (unsigned)tile.height & ~1u);
    gm_scan(&v->model);
    describe(v);
}

void gv_close(struct gallery_view *v)
{
    gm_close(&v->model);
}

void gv_refresh(struct gallery_view *v)
{
    struct gm_model *m = &v->model;
    char grid_name[GM_NAME] = "", viewer_name[GM_NAME] = "";
    if (v->grid.selected < m->count)
        snprintf(grid_name, sizeof grid_name, "%s", m->shots[v->grid.selected].name);
    if (v->viewer.index < m->count)
        snprintf(viewer_name, sizeof viewer_name, "%s", m->shots[v->viewer.index].name);
    gm_scan(m);
    int at = gm_find(m, grid_name);
    if (at >= 0)
        v->grid.selected = (unsigned)at;
    at = gm_find(m, viewer_name);
    if (at >= 0)
        v->viewer.index = (unsigned)at;
    else if (v->mode == GV_VIEWER && !m->count)
        v->mode = GV_GRID;
    describe(v);
}

static enum gv_result confirm(struct gallery_view *v, enum mp_ui_input_key key)
{
    const mp_ui_action_dialog dialog = {"Delete screenshot?", v->message, "Delete", NULL, "Cancel"};
    enum mp_ui_dialog_action action = mp_ui_action_dialog_key(&dialog, key);
    if (action == MP_UI_DIALOG_NONE)
        return GV_NONE;
    v->asking = 0;
    if (action == MP_UI_DIALOG_ACCEPT) {
        unsigned index = v->mode == GV_VIEWER ? v->viewer.index : v->grid.selected;
        int error = gm_delete(&v->model, index);
        if (error)
            snprintf(v->failure, sizeof v->failure, "Could not delete the screenshot (%s).", strerror(error));
        else if (!v->model.count)
            v->mode = GV_GRID;
        v->grid.selected = v->viewer.index = clamp(index, v->model.count);
        describe(v);
    }
    return GV_REDRAW;
}

enum gv_result gv_key(struct gallery_view *v, enum mp_ui_input_key key)
{
    if (key == MP_UI_KEY_NONE)
        return GV_NONE;
    if (v->asking)
        return confirm(v, key);
    enum mp_ui_gallery_action action = v->mode == GV_VIEWER ? mp_ui_image_viewer_key(&v->viewer, key)
                                                            : mp_ui_gallery_key(&v->grid, key);
    switch (action) {
    case MP_UI_GALLERY_NONE: return GV_NONE;
    case MP_UI_GALLERY_OPEN:
        v->mode = GV_VIEWER;
        v->viewer.index = v->grid.selected;
        break;
    case MP_UI_GALLERY_DELETE: {
        unsigned index = v->mode == GV_VIEWER ? v->viewer.index : v->grid.selected;
        const struct gm_shot *s = &v->model.shots[index];
        snprintf(v->message, sizeof v->message, "%.60s, %s. This cannot be undone.", s->caption, s->date);
        v->asking = 1;
        break;
    }
    case MP_UI_GALLERY_BACK:
        if (v->mode == GV_GRID)
            return GV_EXIT;
        v->mode = GV_GRID;
        v->grid.selected = v->viewer.index; /* the grid follows what was viewed */
        gm_drop_full(&v->model);
        break;
    default: break;
    }
    describe(v);
    return GV_REDRAW;
}

enum gv_result gv_work(struct gallery_view *v)
{
    unsigned first, count;
    mp_ui_gallery_visible(&v->grid, GV_WIDTH, GV_HEIGHT, &first, &count);
    if (v->mode == GV_VIEWER) {
        gm_request_full(&v->model, v->viewer.index);
        /* The thumbnail is the preview while the full image loads. */
        first = v->viewer.index;
        count = 1;
    }
    gm_schedule(&v->model, first, count, v->grid.columns ? v->grid.columns : 4);
    return gm_poll(&v->model) ? GV_REDRAW : GV_NONE;
}

int gv_draw(struct gallery_view *v, uint32_t *pixels, unsigned stride)
{
    mp_ui_surface surface = {pixels, GV_WIDTH, GV_HEIGHT, stride};
    const mp_ui_theme theme = mp_ui_default_theme();
    if (v->mode == GV_VIEWER && v->viewer.index < v->model.count) {
        v->viewer.image = gm_full(&v->model, v->viewer.index);
        v->viewer.preview = gm_thumbnail(&v->model, v->viewer.index);
        mp_ui_image_viewer_draw(&v->viewer, &surface, &theme);
    } else {
        mp_ui_gallery_draw(&v->grid, &surface, &theme);
    }
    if (v->asking) {
        const mp_ui_action_dialog dialog = {"Delete screenshot?", v->message, "Delete", NULL, "Cancel"};
        mp_ui_action_dialog_draw(&dialog, &surface, &theme);
    }
    return 0;
}
