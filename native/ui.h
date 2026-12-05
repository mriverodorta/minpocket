// SPDX-License-Identifier: GPL-2.0-only
#ifndef MINPOCKET_UI_H
#define MINPOCKET_UI_H
#include "font.h"
#include <stdint.h>
#include <limits.h>
#include "pixel.h"

/* Reserved palette-size token: 15 semantic colors plus four-bit coverage.
 * Real 256-entry palettes keep their legacy interpretation. */
#define MP_UI_COVERAGE_PALETTE UINT_MAX
static inline uint8_t mp_ui_coverage_index(unsigned alpha,unsigned color)
{unsigned q=(alpha+8)/17;if(!q||!color||color>=15)return 0;return q>=15?(uint8_t)color:(uint8_t)((q<<4)|color);}
static inline uint32_t mp_ui_index_rgba(unsigned index,const uint32_t *palette,unsigned size)
{
 if(!palette||!index)return 0;
 if(size==MP_UI_COVERAGE_PALETTE){unsigned color=index&15,alpha=index<16?255:(index>>4)*17;if(!color||color>=15)return 0;return (alpha<<24)|(palette[color]&0xffffff);}
 return index<size?UINT32_C(0xff000000)|(palette[index]&0xffffff):0;
}
struct mp_ui_rect { int x, y; unsigned width, height; };
struct mp_ui_row_item { unsigned width, height, gap_before; };
struct mp_ui_index_surface { uint8_t *pixels; unsigned width, height, stride; };
#include "sdk/include/minpocket-motion.h"
void mp_ui_index_mask(struct mp_ui_index_surface *,int,int,unsigned,const uint8_t *,unsigned,unsigned,unsigned);
/* Intrinsic widths and per-item gaps; zero-width items can still allocate a
 * growing gap during insertion. Coordinates are signed and vertically top-aligned. */
int mp_ui_row_right(const struct mp_ui_row_item *items, unsigned count,
                    int right, int top, struct mp_ui_rect *boxes);
struct mp_ui_rect mp_ui_rect_union(struct mp_ui_rect a, struct mp_ui_rect b);
void mp_ui_index_sprite(struct mp_ui_index_surface *surface, int x, int y,
                        const uint8_t *pixels, unsigned width, unsigned height, unsigned stride);
/* Draw palette-indexed text through the canonical font renderer. Index zero
 * stays transparent. Fixed-size bands bound scratch space for any label. */
void mp_ui_index_text_px(struct mp_ui_index_surface *,int x,int y,unsigned height,
                         const char *text,uint8_t color);
void mp_ui_fill(const struct mp_font_surface *surface, struct mp_ui_rect box, uint32_t color);
void mp_ui_palette_paint(const struct mp_font_surface *surface, int x, int y,
                         const struct mp_ui_index_surface *source, const uint32_t *palette,
                         unsigned palette_size, uint32_t background);
#endif
