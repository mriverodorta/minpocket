// SPDX-License-Identifier: GPL-2.0-only
#ifndef MINPOCKET_STATUS_SCALE_PREVIEW_H
#define MINPOCKET_STATUS_SCALE_PREVIEW_H
#include "status-bar.h"

/* Temporary development size picker. No production asset/theme changes.
 * Input is tenths, 5..20. The native bar must use the opaque indexed style,
 * with pixel_scale=1. All storage is lazy, after the two boot frames. */
struct mp_status_preview {
    uint32_t *samples;
    size_t capacity;
    uint64_t generation;
    unsigned width, height;
    struct mp_status_bar_cache native[2];
};
struct mp_status_preview_cache {
    struct mp_box_cache box;
    uint64_t generation;
    unsigned tenths;
    int valid;
};
unsigned mp_status_preview_step(unsigned tenths, int direction);
struct mp_ui_rect mp_status_preview_bounds(const struct mp_status_bar *bar, unsigned tenths);
int mp_status_preview_paint(struct mp_status_preview *preview, struct mp_status_bar *bar,
    const struct mp_font_surface *surface, struct mp_status_preview_cache *cache, unsigned tenths);
void mp_status_preview_dispose(struct mp_status_preview *preview);
void mp_status_preview_cache_dispose(struct mp_status_preview_cache *cache);
#endif
