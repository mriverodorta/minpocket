/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_LAYOUT_H
#define MINPOCKET_LAYOUT_H
#include "minpocket-ui.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Layout runs on the calling UI thread. The bounded Clay arena is allocated
 * lazily; no layout work or allocation occurs merely by linking this library. */
enum mp_ui_layout_axis { MP_UI_LAYOUT_ROW, MP_UI_LAYOUT_COLUMN };
enum mp_ui_layout_align { MP_UI_LAYOUT_START, MP_UI_LAYOUT_MIDDLE, MP_UI_LAYOUT_END };
enum mp_ui_layout_snap { MP_UI_LAYOUT_FLOOR, MP_UI_LAYOUT_NEAREST };
typedef struct {
 unsigned size; /* Main-axis fixed pixels. Zero may use a positive grow weight. */
 unsigned weight; /* Positive weights share remaining space; zero stays fixed. */
 unsigned cross; /* Zero fills the cross axis. */
} mp_ui_layout_item;
typedef struct {
 size_t arena_bytes;
 uint64_t layouts, failures;
} mp_ui_layout_metrics;
/* At most 64 children. Bounds may have a negative origin for clipped motion.
 * Fixed sizes and weights are constraints; Clay owns the resulting positions.
 * Returns -1 for invalid constraints or a Clay failure; no fallback layout. */
int mp_ui_layout_arrange(mp_ui_bounds bounds,enum mp_ui_layout_axis axis,
 unsigned gap,enum mp_ui_layout_align main_align,enum mp_ui_layout_align cross_align,
 enum mp_ui_layout_snap snap,const mp_ui_layout_item *items,unsigned count,mp_ui_bounds *result);
mp_ui_layout_metrics mp_ui_layout_get_metrics(void);
void mp_ui_layout_release(void); /* Release this thread's arena after its last UI. */
#ifdef __cplusplus
}
#endif
#endif
