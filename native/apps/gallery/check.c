// SPDX-License-Identifier: GPL-2.0-only
/* Screenshots app check (host, synthetic fixtures): folder scan and order, name parsing, captions, the grid ->
 * viewer -> delete flows with the shared SDK components, rescans that keep the selection, and the empty state.
 * Decoding is not available here (no GStreamer runtime): thumbnails end as failed tiles. */
#define _GNU_SOURCE
#include "fixture.h"
#include "view.h"
#include <assert.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

static uint32_t frame[GV_WIDTH * GV_HEIGHT];

static int present(const char *dir, const char *name)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    return !access(path, F_OK);
}

int main(void)
{
    mp_ui_controls_configure((mp_ui_control_policy){0, 400, 80});
    unsetenv("MP_GSTREAMER_ROOT");
    setenv("MP_GSTREAMER_REGISTRY", "/nonexistent/registry.json", 1);
    char caption[GM_CAPTION];
    struct tm when;
    unsigned sequence = 9;
    assert(!gm_parse_name("Metroid Fusion 20261204-083100-2.jpg", caption, sizeof caption, &when, &sequence));
    assert(!strcmp(caption, "Metroid Fusion") && sequence == 2 && when.tm_year == 126 && when.tm_mon == 11 &&
           when.tm_mday == 4 && when.tm_hour == 8 && when.tm_min == 31);
    assert(!gm_parse_name("20261204-083100.jpg", caption, sizeof caption, &when, NULL) &&
           !strcmp(caption, "Screenshot"));
    assert(gm_parse_name("Holiday photo.JPEG", caption, sizeof caption, &when, &sequence) == -1 &&
           !strcmp(caption, "Holiday photo") && sequence == 0);
    assert(gm_parse_name("Game 20261304-083100.jpg", caption, sizeof caption, &when, NULL) == -1);

    char dir[] = "/tmp/minpocket-gallery-XXXXXX";
    assert(mkdtemp(dir));
    /* Empty folder first, then a missing one: both show the empty state. */
    struct gallery_view view;
    gv_open(&view, dir);
    assert(view.model.count == 0 && view.grid.count == 0 && !view.grid.heading);
    assert(!gv_draw(&view, frame, GV_WIDTH) && frame[0] == mp_ui_default_theme().background);
    assert(gv_key(&view, MP_UI_KEY_ACCEPT) == GV_NONE && gv_key(&view, MP_UI_KEY_TOGGLE) == GV_NONE);
    assert(gv_key(&view, MP_UI_KEY_BACK) == GV_EXIT);
    gv_close(&view);
    char missing[600];
    snprintf(missing, sizeof missing, "%s/Screenshots", dir);
    gv_open(&view, missing);
    assert(view.model.count == 0 && !gm_changed(&view.model));
    gv_close(&view);

    /* Fixture: four screenshots and things to skip. */
    assert(!fixture_jpeg(dir, "Metroid Fusion 20261204-083100.jpg", 960, 720));
    assert(!fixture_jpeg(dir, "Metroid Fusion 20261204-083100-2.jpg", 960, 720));
    assert(!fixture_jpeg(dir, "Home 20261203-221500.jpg", 960, 720));
    assert(!fixture_jpeg(dir, "Holiday photo.JPEG", 640, 480));
    assert(!fixture_jpeg(dir, "Later 20261204-090000.jpg.part", 960, 720));
    assert(!fixture_jpeg(dir, ".hidden 20261204-090000.jpg", 960, 720));
    assert(!fixture_jpeg(dir, "notes.txt", 1, 1));
    char path[1024];
    snprintf(path, sizeof path, "%s/Folder.jpg", dir);
    assert(!mkdir(path, 0755));
    snprintf(path, sizeof path, "%s/empty.jpg", dir);
    fclose(fopen(path, "w"));
    snprintf(path, sizeof path, "%s/Holiday photo.JPEG", dir);
    struct timeval old[2] = {{1700000000, 0}, {1700000000, 0}}; /* 2023: older than the stamped shots */
    assert(!utimes(path, old));

    gv_open(&view, dir);
    struct gm_model *m = &view.model;
    assert(m->count == 4);
    assert(!strcmp(m->shots[0].name, "Metroid Fusion 20261204-083100-2.jpg"));
    assert(!strcmp(m->shots[1].name, "Metroid Fusion 20261204-083100.jpg"));
    assert(!strcmp(m->shots[2].name, "Home 20261203-221500.jpg"));
    assert(!strcmp(m->shots[3].name, "Holiday photo.JPEG"));
    assert(!strcmp(m->shots[0].date, "4 Dec 2026 08:31") && !strcmp(m->shots[0].time, "4 Dec 08:31"));
    assert(!strcmp(view.grid.heading, "Metroid Fusion") && !strcmp(view.grid.detail, "1 of 4"));
    assert(m->thumb_width >= 160 && m->thumb_width % 2 == 0 && m->thumb_height % 2 == 0);

    /* No runtime: every visible thumbnail ends failed and nothing stays busy. */
    gv_work(&view);
    gv_work(&view);
    gv_work(&view);
    assert(!gm_busy(m));
    for (unsigned i = 0; i < m->count; ++i)
        assert(gm_thumbnail(m, i).state == MP_UI_IMAGE_FAILED);
    assert(!gv_draw(&view, frame, GV_WIDTH));

    /* Grid -> viewer -> browse; delete cancelled, then accepted. */
    assert(gv_key(&view, MP_UI_KEY_RIGHT) == GV_REDRAW && view.grid.selected == 1);
    assert(!strcmp(view.grid.detail, "2 of 4"));
    assert(gv_key(&view, MP_UI_KEY_ACCEPT) == GV_REDRAW && view.mode == GV_VIEWER && view.viewer.index == 1);
    gv_work(&view);
    assert(gm_full(m, 1).state == MP_UI_IMAGE_FAILED);
    assert(gv_key(&view, MP_UI_KEY_RIGHT) == GV_REDRAW && view.viewer.index == 2);
    assert(!strcmp(view.viewer.caption, "Home") && !strcmp(view.viewer.detail, "3 Dec 2026 22:15"));
    assert(!gv_draw(&view, frame, GV_WIDTH));
    assert(gv_key(&view, MP_UI_KEY_TOGGLE) == GV_REDRAW && view.asking);
    assert(strstr(view.message, "Home, 3 Dec 2026 22:15"));
    assert(!gv_draw(&view, frame, GV_WIDTH));
    assert(gv_key(&view, MP_UI_KEY_RIGHT) == GV_NONE && view.asking); /* the dialog owns input */
    assert(gv_key(&view, MP_UI_KEY_BACK) == GV_REDRAW && !view.asking && view.mode == GV_VIEWER);
    assert(present(dir, "Home 20261203-221500.jpg"));
    assert(gv_key(&view, MP_UI_KEY_TOGGLE) == GV_REDRAW);
    assert(gv_key(&view, MP_UI_KEY_ACCEPT) == GV_REDRAW && !view.asking);
    assert(!present(dir, "Home 20261203-221500.jpg") && m->count == 3 && view.viewer.index == 2);
    assert(!strcmp(view.viewer.caption, "Holiday photo") && !gm_changed(m));
    assert(gv_key(&view, MP_UI_KEY_BACK) == GV_REDRAW && view.mode == GV_GRID && view.grid.selected == 2);

    /* A new screenshot appears (M + R1 while open): the selection stays on the same file. */
    sleep(1); /* coarse directory timestamps */
    assert(!fixture_jpeg(dir, "Metroid Fusion 20261205-090000.jpg", 960, 720));
    assert(gm_changed(m));
    gv_refresh(&view);
    assert(m->count == 4 && view.grid.selected == 3 && !strcmp(view.grid.heading, "Holiday photo"));
    assert(!strcmp(m->shots[0].name, "Metroid Fusion 20261205-090000.jpg"));
    /* A file removed elsewhere is still deleted cleanly. */
    snprintf(path, sizeof path, "%s/Holiday photo.JPEG", dir);
    assert(!unlink(path));
    assert(gv_key(&view, MP_UI_KEY_TOGGLE) == GV_REDRAW && gv_key(&view, MP_UI_KEY_ACCEPT) == GV_REDRAW);
    assert(m->count == 3 && view.grid.selected == 2 && !view.failure[0]);

    /* Delete everything from the viewer: back to the empty grid. */
    assert(gv_key(&view, MP_UI_KEY_ACCEPT) == GV_REDRAW && view.mode == GV_VIEWER);
    for (unsigned i = 0; i < 3; ++i) {
        assert(gv_key(&view, MP_UI_KEY_TOGGLE) == GV_REDRAW);
        assert(gv_key(&view, MP_UI_KEY_ACCEPT) == GV_REDRAW);
    }
    assert(m->count == 0 && view.mode == GV_GRID && !view.grid.heading);
    assert(!gv_draw(&view, frame, GV_WIDTH));
    assert(gv_key(&view, MP_UI_KEY_BACK) == GV_EXIT);
    gv_close(&view);

    /* Clean up the fixture. */
    const char *rest[] = {"Later 20261204-090000.jpg.part", ".hidden 20261204-090000.jpg", "notes.txt", "empty.jpg"};
    for (unsigned i = 0; i < sizeof rest / sizeof *rest; ++i) {
        snprintf(path, sizeof path, "%s/%s", dir, rest[i]);
        assert(!unlink(path));
    }
    snprintf(path, sizeof path, "%s/Folder.jpg", dir);
    assert(!rmdir(path) && !rmdir(dir));
    puts("screenshots check ok");
    return 0;
}
