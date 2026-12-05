/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_GALLERY_H
#define MINPOCKET_GALLERY_H
/* Image grid and full-screen image viewer (UI 1.28.0-r1, symbol node MINPOCKET_UI_1_19).
 *
 * The grid shows one page of image tiles with captions under a task heading, the focus frame on the selected tile,
 * a scroll marker and the button legends bottom-right; with no items it shows the empty state instead. The viewer
 * fits one image into the whole surface with an optional caption strip on top and the legends at the bottom. Clay
 * (mp_ui_layout_arrange, mp_ui_collection_bounds) places the tiles; the native renderer paints them with the theme
 * colors and Monogram. The app owns the images and decodes them (for example with mp_media_decode_start() in
 * minpocket-media.h); the components never read files. Route keys through the *_key functions, then redraw. */
#include "minpocket-ui.h"

#ifdef __cplusplus
extern "C" {
#endif

enum mp_ui_image_state { MP_UI_IMAGE_LOADING, MP_UI_IMAGE_READY, MP_UI_IMAGE_FAILED };
/* Opaque XRGB 0x00RRGGBB pixels, row-major, stride in pixels (at most 8192 x 8192). Only READY images are drawn;
 * LOADING draws an empty recessed tile and FAILED a short notice. */
typedef struct {
    const uint32_t *pixels;
    unsigned width, height, stride;
    enum mp_ui_image_state state;
} mp_ui_image;

typedef struct {
    mp_ui_image image;
    const char *caption; /* NULL: none. Ellipsized to the tile width. */
} mp_ui_gallery_item;
/* Fills item for index (called for the visible tiles while drawing). The strings and pixels must stay valid until
 * the draw call returns. A nonzero result draws the tile as FAILED. */
typedef int (*mp_ui_gallery_source)(void *data, unsigned index, mp_ui_gallery_item *item);

typedef struct {
    mp_ui_gallery_source item;
    void *data;
    unsigned count, selected;
    unsigned first;          /* first visible item; the key and draw calls keep it on a row and the selection visible */
    unsigned columns, rows;  /* 0 selects 4 x 3; at most 8 x 6 */
    const char *heading;     /* task heading over the grid (NULL: none) */
    const char *detail;      /* muted text after the heading, such as "3 of 12" (NULL: none) */
    const char *empty_title, *empty_message; /* shown when count is 0 */
    const char *open, *remove, *back;        /* A, X and B legends; NULL hides the legend and disables the key */
} mp_ui_gallery;

enum mp_ui_gallery_action {
    MP_UI_GALLERY_NONE,
    MP_UI_GALLERY_MOVED,   /* the selection (grid) or index (viewer) changed */
    MP_UI_GALLERY_CHANGED, /* the view changed without moving (viewer caption shown or hidden) */
    MP_UI_GALLERY_OPEN,    /* A on the selected tile */
    MP_UI_GALLERY_DELETE,  /* X: ask before deleting (mp_ui_action_dialog) */
    MP_UI_GALLERY_BACK     /* B */
};

/* D-pad moves through the grid and stops at its edges (Down on a short last row selects the last item). */
enum mp_ui_gallery_action mp_ui_gallery_key(mp_ui_gallery *gallery, enum mp_ui_input_key key);
/* The items drawn on a width x height surface: the first index and how many. Decode these first. */
void mp_ui_gallery_visible(const mp_ui_gallery *gallery, unsigned width, unsigned height, unsigned *first,
                           unsigned *count);
/* The image area of a tile (slot 0 .. columns x rows - 1 on the page) on a width x height surface; images are fitted
 * into it with their aspect kept. Decode thumbnails at this size. Returns -1 when the grid does not fit. */
int mp_ui_gallery_tile_bounds(const mp_ui_gallery *gallery, unsigned width, unsigned height, unsigned slot,
                              mp_ui_bounds *image);
void mp_ui_gallery_draw(const mp_ui_gallery *gallery, const mp_ui_surface *surface, const mp_ui_theme *theme);

typedef struct {
    mp_ui_image image;   /* the full image */
    mp_ui_image preview; /* drawn enlarged while image is LOADING, such as the grid thumbnail */
    const char *caption, *detail; /* top strip: caption, then muted detail (NULL: none) */
    unsigned index, count;        /* Left/Right step through 0 .. count - 1 and stop at the ends */
    unsigned hide_details;        /* Y hides or shows the strips and legends */
    const char *remove, *back;    /* X and B legends; NULL hides the legend and disables the key */
} mp_ui_image_viewer;

/* Left/Right return MOVED with the new index, Y returns CHANGED, X DELETE, B BACK. */
enum mp_ui_gallery_action mp_ui_image_viewer_key(mp_ui_image_viewer *viewer, enum mp_ui_input_key key);
void mp_ui_image_viewer_draw(const mp_ui_image_viewer *viewer, const mp_ui_surface *surface,
                             const mp_ui_theme *theme);

#ifdef __cplusplus
}
#endif
#endif
