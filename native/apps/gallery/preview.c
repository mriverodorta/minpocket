// SPDX-License-Identifier: GPL-2.0-only
/* Design preview (host): renders the grid, the viewer, the delete dialog and the empty state with synthetic
 * screenshots into PPM files (art.py preview turns them into PNG). Thumbnails and the full image are generated, not
 * decoded, so the preview needs no GStreamer runtime. */
#define _GNU_SOURCE
#include "fixture.h"
#include "view.h"
#include <assert.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

static uint32_t frame[GV_WIDTH * GV_HEIGHT], full[GV_WIDTH * GV_HEIGHT];
static uint32_t thumbs[16][320 * 240];

static void capture(struct gallery_view *view, const char *dir, const char *name)
{
    assert(!gv_draw(view, frame, GV_WIDTH));
    char path[1024];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *out = fopen(path, "wb");
    assert(out);
    fprintf(out, "P6\n%u %u\n255\n", GV_WIDTH, GV_HEIGHT);
    for (size_t i = 0; i < sizeof frame / sizeof *frame; ++i) {
        fputc(frame[i] >> 16 & 255, out);
        fputc(frame[i] >> 8 & 255, out);
        fputc(frame[i] & 255, out);
    }
    assert(!fclose(out));
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    mp_ui_controls_configure((mp_ui_control_policy){0, 400, 80});
    const char *out = argv[1];
    mkdir(out, 0755);
    char dir[] = "/tmp/minpocket-gallery-preview-XXXXXX";
    assert(mkdtemp(dir));
    static const char *const names[] = {
        "Metroid Fusion 20261204-083100.jpg", "Metroid Fusion 20261204-082955.jpg", "Home 20261204-081500.jpg",
        "Mega Man X2 20261203-221500.jpg",    "Mega Man X2 20261203-221432.jpg",    "Settings 20261203-200100.jpg",
        "Kirby Nightmare in Dream Land 20261203-191000.jpg", "Home 20261202-120000.jpg",
        "Tetris 20261201-093000.jpg",         "Pokemon Emerald 20261130-180000.jpg",
        "Pokemon Emerald 20261130-175900.jpg", "File Manager 20261129-101000.jpg",
        "Advance Wars 20261128-210000.jpg",   "Golden Sun 20261127-160000.jpg"};
    const unsigned count = sizeof names / sizeof *names;
    for (unsigned i = 0; i < count; ++i)
        assert(!fixture_jpeg(dir, names[i], 960, 720));

    struct gallery_view view;
    gv_open(&view, dir);
    struct gm_model *m = &view.model;
    assert(m->count == count && m->thumb_width <= 320 && m->thumb_height <= 240);
    for (unsigned i = 0; i < count; ++i) {
        fixture_picture(thumbs[i], m->thumb_width, m->thumb_height, m->thumb_width, i);
        m->shots[i].thumb = i == 6 ? GM_RUNNING : i == 9 ? GM_FAILED : GM_READY; /* one loading, one broken */
        m->shots[i].image = (mp_media_image){thumbs[i], m->thumb_width, m->thumb_height, m->thumb_width, 0};
    }
    capture(&view, out, "grid");
    gv_key(&view, MP_UI_KEY_RIGHT);
    gv_key(&view, MP_UI_KEY_DOWN);
    capture(&view, out, "grid-selected");
    for (unsigned i = 0; i < 3; ++i)
        gv_key(&view, MP_UI_KEY_DOWN);
    capture(&view, out, "grid-scrolled");
    gv_key(&view, MP_UI_KEY_TOGGLE);
    capture(&view, out, "grid-delete");
    gv_key(&view, MP_UI_KEY_BACK);

    /* Viewer with the full image of the first shot. */
    view.grid.selected = 0;
    view.grid.first = 0;
    gv_key(&view, MP_UI_KEY_ACCEPT);
    fixture_picture(full, GV_WIDTH, GV_HEIGHT, GV_WIDTH, 0);
    snprintf(m->full_name, sizeof m->full_name, "%s", m->shots[0].name);
    m->full_state = GM_READY;
    m->full_image = (mp_media_image){full, GV_WIDTH, GV_HEIGHT, GV_WIDTH, 0};
    capture(&view, out, "viewer");
    gv_key(&view, MP_UI_KEY_TOGGLE);
    capture(&view, out, "viewer-delete");
    gv_key(&view, MP_UI_KEY_BACK);
    gv_key(&view, MP_UI_KEY_MENU);
    capture(&view, out, "viewer-hidden");
    gv_key(&view, MP_UI_KEY_MENU);
    gv_key(&view, MP_UI_KEY_RIGHT); /* the next one is still loading: its thumbnail stands in */
    capture(&view, out, "viewer-loading");
    m->full_name[0] = 0;
    m->full_state = GM_IDLE;
    for (unsigned i = 0; i < count; ++i)
        m->shots[i].thumb = GM_IDLE; /* the pixels are ours, not a job's */
    gv_close(&view);

    for (unsigned i = 0; i < count; ++i) {
        char path[1024];
        snprintf(path, sizeof path, "%s/%s", dir, names[i]);
        unlink(path);
    }
    gv_open(&view, dir);
    capture(&view, out, "empty");
    gv_close(&view);
    rmdir(dir);
    return 0;
}
