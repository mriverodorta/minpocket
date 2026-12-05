// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_GALLERY_VIEW_H
#define MP_GALLERY_VIEW_H
#include "model.h"

enum { GV_WIDTH = 960, GV_HEIGHT = 720 };
enum gv_mode { GV_GRID, GV_VIEWER };
enum gv_result { GV_NONE, GV_REDRAW, GV_EXIT };

/* Screen state of the gallery: the SDK grid, viewer and delete confirmation supply all widgets; this file only
 * supplies content and maps their actions to the folder model. */
struct gallery_view {
    struct gm_model model;
    mp_ui_gallery grid;
    mp_ui_image_viewer viewer;
    enum gv_mode mode;
    int asking;
    char heading[GM_CAPTION], detail[96], message[200], viewer_detail[96];
    char failure[96]; /* set when a delete failed; the app shows it as a notification */
};

void gv_open(struct gallery_view *, const char *dir);
void gv_close(struct gallery_view *);
/* Rescans the folder and keeps the selection on the same file when it is still there. */
void gv_refresh(struct gallery_view *);
enum gv_result gv_key(struct gallery_view *, enum mp_ui_input_key);
/* Starts and collects decode jobs; returns GV_REDRAW when a thumbnail or image arrived. */
enum gv_result gv_work(struct gallery_view *);
int gv_draw(struct gallery_view *, uint32_t *pixels, unsigned stride);
#endif
