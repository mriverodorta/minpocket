// SPDX-License-Identifier: GPL-2.0-only
#include "status-scale-preview.h"
#include <stdlib.h>
#include <string.h>

unsigned mp_status_preview_step(unsigned tenths, int direction)
{
    if (tenths < 5) tenths = 5;
    if (tenths > 20) tenths = 20;
    if (direction > 0 && tenths < 20) ++tenths;
    if (direction < 0 && tenths > 5) --tenths;
    return tenths;
}
static int rounded(int value, unsigned tenths, unsigned denominator)
{
    int numerator = value * (int)tenths;
    return numerator < 0 ? -((-numerator + (int)denominator / 2) / (int)denominator) :
        (numerator + (int)denominator / 2) / (int)denominator;
}
static int anchored(int position, unsigned size, unsigned viewport, unsigned scaled_size,
                     enum mp_alignment anchor, unsigned tenths)
{
    if (anchor == MP_ALIGN_END)
        return (int)viewport - (int)scaled_size - rounded((int)viewport - position - (int)size, tenths, 10);
    if (anchor == MP_ALIGN_CENTER)
        return ((int)viewport - (int)scaled_size) / 2 +
            rounded(2 * position + (int)size - (int)viewport, tenths, 20);
    return rounded(position, tenths, 10);
}
struct mp_ui_rect mp_status_preview_bounds(const struct mp_status_bar *bar, unsigned tenths)
{
    if (tenths < 5 || tenths > 20) return (struct mp_ui_rect){0};
    struct mp_ui_rect box = bar->bounds;
    unsigned width = (box.width * tenths + 5) / 10, height = (box.height * tenths + 5) / 10;
    return (struct mp_ui_rect){
        anchored(box.x, box.width, bar->viewport_width, width, bar->theme.status.layout.anchor_x, tenths),
        anchored(box.y, box.height, bar->viewport_height, height, bar->theme.status.layout.anchor_y, tenths),
        width, height};
}
static int build(struct mp_status_preview *preview, struct mp_status_bar *bar)
{
    if (preview->generation == bar->generation) return 0;
    struct mp_ui_rect saved = bar->bounds;
    size_t size = (size_t)saved.width * saved.height;
    if (size > MP_STATUS_MAX_WIDTH * MP_STATUS_MAX_HEIGHT) return MP_STATUS_OVERFLOW;
    if (size > preview->capacity) {
        size_t capacity = preview->capacity ? preview->capacity : 1024;
        while (capacity < size) capacity *= 2;
        uint32_t *samples = realloc(preview->samples, capacity * 2 * sizeof *samples);
        if (!samples) return MP_STATUS_NOMEM;
        preview->samples = samples; preview->capacity = capacity;
    }
    if (size) {
        /* Two opaque backdrops identify transparent pixels without reserving
         * a magic palette color. The supported preview style is opaque. */
        memset(preview->samples, 0, size * sizeof *preview->samples);
        for (size_t i = 0; i < size; ++i) preview->samples[preview->capacity + i] = 0xffffff;
        bar->bounds.x = 0; bar->bounds.y = 0;
        for (unsigned i = 0; i < 2; ++i) {
            struct mp_font_surface local = {preview->samples + i * preview->capacity,
                saved.width, saved.height, 1, saved.width};
            preview->native[i].valid = 0;
            int result = mp_status_bar_paint(bar, &local, &preview->native[i]);
            if (result < 0) { bar->bounds = saved; return result; }
        }
        bar->bounds = saved;
    }
    preview->width = saved.width; preview->height = saved.height;
    preview->generation = bar->generation;
    return 0;
}
int mp_status_preview_paint(struct mp_status_preview *preview, struct mp_status_bar *bar,
    const struct mp_font_surface *surface, struct mp_status_preview_cache *cache, unsigned tenths)
{
    if (tenths < 5 || tenths > 20 || bar->theme.status.pixel_scale > 1 ||
        !mp_box_can_index_paint(&bar->theme.status.box)) return MP_STATUS_INVALID;
    if (!bar->generation || (cache->valid && cache->generation == bar->generation && cache->tenths == tenths)) return 0;
    int result = build(preview, bar);
    if (result) return result;
    struct mp_ui_rect box = mp_status_preview_bounds(bar, tenths);
    if (mp_box_cache_prepare(&cache->box, surface, box, cache->valid)) return MP_STATUS_NOMEM;
    mp_box_cache_restore(&cache->box, surface);
    const struct mp_ui_rect clipped = cache->box.bounds;
    for (unsigned y = 0; y < clipped.height; ++y) for (unsigned x = 0; x < clipped.width; ++x) {
        int dx = clipped.x + (int)x, dy = clipped.y + (int)y;
        unsigned sx = (unsigned)(dx - box.x) * 10 / tenths;
        unsigned sy = (unsigned)(dy - box.y) * 10 / tenths;
        if (sx >= preview->width) sx = preview->width - 1;
        if (sy >= preview->height) sy = preview->height - 1;
        size_t index = (size_t)sy * preview->width + sx;
        uint32_t pixel = preview->samples[index];
        if (pixel == preview->samples[preview->capacity + index])
            surface->pixels[(ptrdiff_t)dx * surface->x_stride + (ptrdiff_t)dy * surface->y_stride] = pixel;
    }
    cache->valid = 1; cache->generation = bar->generation; cache->tenths = tenths;
    return 1;
}
void mp_status_preview_dispose(struct mp_status_preview *preview)
{
    for (unsigned i = 0; i < 2; ++i) mp_status_bar_cache_dispose(&preview->native[i]);
    free(preview->samples); memset(preview, 0, sizeof *preview);
}
void mp_status_preview_cache_dispose(struct mp_status_preview_cache *cache)
{ mp_box_cache_dispose(&cache->box); memset(cache, 0, sizeof *cache); }
