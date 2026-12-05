/* SPDX-License-Identifier: GPL-2.0-only */
/* Gallery component check (UI 1.28.0-r1): grid navigation and paging, visible range, tile geometry, drawing of ready,
 * loading and failed tiles with the focus frame, padded strides, the empty state, legends that follow the labels,
 * and the image viewer (stepping, hiding the strips, delete/back, preview while loading). Synthetic images only. */
#include "minpocket-gallery.h"
#include "minpocket-theme.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { W = 960, H = 720 };
static uint32_t pixels[W * H], padded[(W + 40) * H], other[W * H];
static uint32_t solid[12][8 * 6];
static uint32_t photo[W * H], small[4 * 3];
static char names[12][16];

static int source(void *data, unsigned index, mp_ui_gallery_item *item)
{
    (void)data;
    if (index >= 12)
        return -1;
    snprintf(names[index], sizeof names[index], "Shot %u", index);
    item->caption = names[index];
    if (index == 5)
        return -1; /* drawn as failed */
    if (index % 2) {
        item->image.state = MP_UI_IMAGE_LOADING;
        return 0;
    }
    item->image = (mp_ui_image){solid[index], 8, 6, 8, MP_UI_IMAGE_READY};
    return 0;
}

static int center(mp_ui_bounds b, unsigned *x, unsigned *y)
{
    *x = (unsigned)(b.x + b.width / 2);
    *y = (unsigned)(b.y + b.height / 2);
    return 0;
}

static int region_differs(const uint32_t *a, const uint32_t *b, int x0, int y0, int x1, int y1)
{
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
            if (a[y * W + x] != b[y * W + x])
                return 1;
    return 0;
}

int main(void)
{
    mp_ui_controls_configure((mp_ui_control_policy){0, 400, 80});
    const mp_ui_theme theme = mp_ui_default_theme();
    for (unsigned i = 0; i < 12; ++i)
        for (unsigned p = 0; p < 8 * 6; ++p)
            solid[i][p] = 0x102030u + i * 0x010101u;
    mp_ui_surface surface = {pixels, W, H, W};

    /* Empty state: B only; A and X do nothing. */
    mp_ui_gallery g = {.item = source, .empty_title = "No screenshots yet",
                       .empty_message = "Press M + R1 to take one.", .open = "Open", .remove = "Delete",
                       .back = "Back"};
    assert(mp_ui_gallery_key(&g, MP_UI_KEY_ACCEPT) == MP_UI_GALLERY_NONE);
    assert(mp_ui_gallery_key(&g, MP_UI_KEY_TOGGLE) == MP_UI_GALLERY_NONE);
    assert(mp_ui_gallery_key(&g, MP_UI_KEY_BACK) == MP_UI_GALLERY_BACK);
    unsigned first = 9, count = 9;
    mp_ui_gallery_visible(&g, W, H, &first, &count);
    assert(first == 0 && count == 0);
    mp_ui_gallery_draw(&g, &surface, &theme);
    assert(pixels[0] == theme.background);
    int ink = 0;
    for (unsigned x = 0; x < W; ++x)
        for (unsigned y = 250; y < 400; ++y)
            ink |= pixels[y * W + x] == theme.text;
    assert(ink); /* the empty title is drawn in the middle */

    /* Twelve items on a 4 x 3 page; Down past the page scrolls by one row. */
    g.count = 12;
    g.columns = 4;
    g.rows = 2;
    assert(mp_ui_gallery_key(&g, MP_UI_KEY_LEFT) == MP_UI_GALLERY_NONE && g.selected == 0);
    assert(mp_ui_gallery_key(&g, MP_UI_KEY_UP) == MP_UI_GALLERY_NONE);
    assert(mp_ui_gallery_key(&g, MP_UI_KEY_RIGHT) == MP_UI_GALLERY_MOVED && g.selected == 1);
    assert(mp_ui_gallery_key(&g, MP_UI_KEY_DOWN) == MP_UI_GALLERY_MOVED && g.selected == 5 && g.first == 0);
    assert(mp_ui_gallery_key(&g, MP_UI_KEY_DOWN) == MP_UI_GALLERY_MOVED && g.selected == 9 && g.first == 4);
    mp_ui_gallery_visible(&g, W, H, &first, &count);
    assert(first == 4 && count == 8);
    assert(mp_ui_gallery_key(&g, MP_UI_KEY_DOWN) == MP_UI_GALLERY_NONE && g.selected == 9);
    assert(mp_ui_gallery_key(&g, MP_UI_KEY_UP) == MP_UI_GALLERY_MOVED && g.selected == 5 && g.first == 4);
    assert(mp_ui_gallery_key(&g, MP_UI_KEY_UP) == MP_UI_GALLERY_MOVED && g.selected == 1 && g.first == 0);
    assert(mp_ui_gallery_key(&g, MP_UI_KEY_ACCEPT) == MP_UI_GALLERY_OPEN);
    assert(mp_ui_gallery_key(&g, MP_UI_KEY_TOGGLE) == MP_UI_GALLERY_DELETE);
    assert(mp_ui_gallery_key(&g, MP_UI_KEY_MENU) == MP_UI_GALLERY_NONE);
    /* Down into a short last row selects the last item; a shrunken count keeps the selection in range. */
    g.count = 11;
    g.selected = 7;
    assert(mp_ui_gallery_key(&g, MP_UI_KEY_DOWN) == MP_UI_GALLERY_MOVED && g.selected == 10);
    g.count = 3;
    g.first = 8;
    mp_ui_gallery_visible(&g, W, H, &first, &count);
    assert(first == 0 && count == 3);
    assert(mp_ui_gallery_key(&g, MP_UI_KEY_LEFT) == MP_UI_GALLERY_MOVED && g.selected == 1);

    /* Default 4 x 3 grid geometry: 4:3 tiles inside the screen, left to right, no overlap. */
    g = (mp_ui_gallery){.item = source, .count = 12, .heading = "Shot 0", .detail = "1 of 12", .open = "Open",
                        .remove = "Delete", .back = "Back"};
    mp_ui_bounds a, b, c;
    assert(!mp_ui_gallery_tile_bounds(&g, W, H, 0, &a) && !mp_ui_gallery_tile_bounds(&g, W, H, 1, &b) &&
           !mp_ui_gallery_tile_bounds(&g, W, H, 4, &c));
    assert(mp_ui_gallery_tile_bounds(&g, W, H, 12, &c) == -1 && mp_ui_gallery_tile_bounds(&g, 100, 100, 0, &c) == -1);
    assert(!mp_ui_gallery_tile_bounds(&g, W, H, 4, &c));
    assert(a.x >= 60 && a.y >= 52 && b.x > a.x + a.width && c.y > a.y + a.height && c.x == a.x);
    assert(a.width >= 160 && abs(a.width * 3 - a.height * 4) <= 4);
    mp_ui_gallery_visible(&g, W, H, &first, &count);
    assert(first == 0 && count == 12);

    /* Drawing: selected tile 0 shows its image and the focus frame; 1 is loading (recess); 2 is ready. */
    mp_ui_gallery_draw(&g, &surface, &theme);
    unsigned x, y;
    center(a, &x, &y);
    assert(pixels[y * W + x] == solid[0][0]);
    assert(pixels[(a.y - 3) * W + x] == theme.focus); /* enlarged frame above the tile */
    center(b, &x, &y);
    assert(pixels[y * W + x] == mp_theme_color(MP_TC_RECESS));
    mp_ui_bounds t2;
    assert(!mp_ui_gallery_tile_bounds(&g, W, H, 2, &t2));
    center(t2, &x, &y);
    assert(pixels[y * W + x] == solid[2][0]);
    assert(pixels[(t2.y - 1) * W + x] != theme.focus);
    memcpy(other, pixels, sizeof other);

    /* A padded stride draws the same pixels. */
    mp_ui_surface wide = {padded, W, H, W + 40};
    mp_ui_gallery_draw(&g, &wide, &theme);
    for (unsigned row = 0; row < H; ++row)
        assert(!memcmp(padded + row * (W + 40), pixels + row * W, W * 4));

    /* Legends follow the labels: hiding A changes only the footer. */
    g.open = NULL;
    mp_ui_gallery_draw(&g, &surface, &theme);
    assert(region_differs(pixels, other, 480, H - 64, W, H));
    assert(!region_differs(pixels, other, 0, 0, W, H - 80));
    assert(mp_ui_gallery_key(&g, MP_UI_KEY_ACCEPT) == MP_UI_GALLERY_NONE);

    /* More items than a page: a scroll marker right of the grid. */
    g.count = 40;
    g.item = NULL; /* every tile failed: drawn without a provider */
    mp_ui_gallery_draw(&g, &surface, &theme);
    int marker = 0;
    for (unsigned row = 72; row < H - 96; ++row)
        marker |= pixels[row * W + 900 + 18] == theme.muted;
    assert(marker);

    /* Viewer. */
    for (unsigned i = 0; i < W * H; ++i)
        photo[i] = (i * 2654435761u) & 0xffffff;
    for (unsigned i = 0; i < 12; ++i)
        small[i] = 0x445566;
    mp_ui_image_viewer v = {.image = {photo, W, H, W, MP_UI_IMAGE_READY}, .caption = "Shot 0",
                            .detail = "4 Dec 2026 08:31", .index = 0, .count = 3, .remove = "Delete",
                            .back = "Back"};
    assert(mp_ui_image_viewer_key(&v, MP_UI_KEY_LEFT) == MP_UI_GALLERY_NONE && v.index == 0);
    assert(mp_ui_image_viewer_key(&v, MP_UI_KEY_RIGHT) == MP_UI_GALLERY_MOVED && v.index == 1);
    assert(mp_ui_image_viewer_key(&v, MP_UI_KEY_RIGHT) == MP_UI_GALLERY_MOVED && v.index == 2);
    assert(mp_ui_image_viewer_key(&v, MP_UI_KEY_RIGHT) == MP_UI_GALLERY_NONE && v.index == 2);
    assert(mp_ui_image_viewer_key(&v, MP_UI_KEY_TOGGLE) == MP_UI_GALLERY_DELETE);
    assert(mp_ui_image_viewer_key(&v, MP_UI_KEY_BACK) == MP_UI_GALLERY_BACK);
    assert(mp_ui_image_viewer_key(&v, MP_UI_KEY_ACCEPT) == MP_UI_GALLERY_NONE);
    mp_ui_image_viewer_draw(&v, &surface, &theme);
    assert(pixels[360 * W + 480] == photo[360 * W + 480]); /* 1:1 in the middle */
    assert(pixels[10 * W + 900] != photo[10 * W + 900]);   /* top strip */
    assert(mp_ui_image_viewer_key(&v, MP_UI_KEY_MENU) == MP_UI_GALLERY_CHANGED && v.hide_details);
    mp_ui_image_viewer_draw(&v, &surface, &theme);
    assert(!memcmp(pixels, photo, sizeof pixels)); /* details hidden: the screenshot exactly */
    v.hide_details = 0;
    v.image = (mp_ui_image){.state = MP_UI_IMAGE_LOADING};
    v.preview = (mp_ui_image){small, 4, 3, 4, MP_UI_IMAGE_READY};
    mp_ui_image_viewer_draw(&v, &surface, &theme);
    assert(pixels[360 * W + 480] == 0x445566);
    v.preview.state = MP_UI_IMAGE_LOADING;
    v.image.state = MP_UI_IMAGE_FAILED;
    mp_ui_image_viewer_draw(&v, &surface, &theme);
    assert(pixels[200 * W + 480] == theme.background);
    v.count = 0;
    assert(mp_ui_image_viewer_key(&v, MP_UI_KEY_TOGGLE) == MP_UI_GALLERY_NONE);
    mp_ui_image_viewer_draw(NULL, &surface, &theme);
    mp_ui_gallery_draw(&g, NULL, &theme);
    puts("gallery ok");
    return 0;
}
