/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SCENE_FORMAT_H
#define MP_SCENE_FORMAT_H
#include "../include/minpocket-scene.h"
/* On disk: little-endian, 32-byte header, 24-byte screen records, 192-byte
 * nodes, then a bounded NUL-terminated UTF-8 string pool. CRC covers payload.
 */
#define MP_SCENE_HEADER_BYTES 32u
#define MP_SCENE_NODE_WORDS 48u
#define MP_SCENE_SCREEN_WORDS 6u
#define MP_SCENE_NONE UINT32_C(0xffffffff)
enum mp_scene_kind {
  SC_COLUMN = 1,
  SC_ROW,
  SC_OVERLAY,
  SC_PANEL,
  SC_TEXT,
  SC_IMAGE,
  SC_ICON,
  SC_COLLECTION,
  SC_BUTTON,
  SC_COMPONENT,
  SC_SPACER,
  SC_SLIDER,
  SC_SWITCH,
  SC_FIELD,
  SC_PROGRESS,
  SC_SETTING,
  SC_CAROUSEL,
  SC_SHELF,
  SC_PRELOAD,
  SC_OUTLINE = 100 /* internal paint command, never accepted in files */
};
enum mp_scene_prop {
  SC_KIND,
  SC_ID,
  SC_PARENT,
  SC_BIND,
  SC_TEXT_VALUE,
  SC_ACTION,
  SC_BACK,
  SC_VISIBLE,
  SC_W_MODE,
  SC_W,
  SC_H_MODE,
  SC_H,
  SC_X,
  SC_Y,
  SC_PAD_L,
  SC_PAD_R,
  SC_PAD_T,
  SC_PAD_B,
  SC_GAP,
  SC_ALIGN_X,
  SC_ALIGN_Y,
  SC_BG,
  SC_FG,
  SC_FONT,
  SC_RADIUS,
  SC_COLUMNS,
  SC_ROWS,
  SC_FIT,
  SC_FLAGS,
  SC_UP,
  SC_DOWN,
  SC_LEFT,
  SC_RIGHT,
  SC_ALWAYS,
  SC_LINES,
  SC_FOCUS_W,
  SC_FOCUS_H,
  SC_FOCUS_FG,
  SC_FOCUS_BG,
  SC_BORDER,
  SC_BORDER_WIDTH,
  SC_TEXT_ALIGN,
  SC_EMPTY,
  SC_FADE_L,
  SC_FADE_R,
  SC_FADE_T,
  SC_FADE_B,
  SC_OPACITY
};
/* Carousel nodes use otherwise inapplicable fields without changing the
 * 48-word disk record. Other node kinds retain their original semantics. */
#define SC_CAROUSEL_WIDTH SC_FOCUS_W
#define SC_CAROUSEL_HEIGHT SC_FOCUS_H
#define SC_CAROUSEL_SPACING SC_GAP
#define SC_CAROUSEL_DURATION SC_FONT
#define SC_CAROUSEL_MAX_ITEMS 16u
#define SC_SHELF_WIDTH SC_COLUMNS
#define SC_SHELF_HEIGHT SC_ROWS
#define SC_SHELF_SPACING SC_GAP
#define SC_SHELF_DURATION SC_FONT
#define SC_SHELF_SCALE SC_RADIUS
static inline int sc_is_collection(unsigned kind) {
 return kind==SC_COLLECTION||kind==SC_CAROUSEL||kind==SC_SHELF;
}
enum mp_scene_flags {
  SC_FOCUSABLE = 1,
  SC_WRAP = 2,
  SC_ABSOLUTE = 4,
  SC_CLIP = 8,
  SC_EDIT = 16,
  SC_FOLLOW = 32,
  SC_UNLESS = 64,
  SC_ITEM = 128,
  SC_LAST_LINE = 256,
  SC_FOCUS_BORDER = 512,
  SC_CURVED = 1024,
  SC_OPACITY_BIND = 2048,
  SC_SENTENCE = 4096,
  SC_LAYER = 8192,
  SC_TEXT_CLIP = 16384,
  SC_BOTTOM = 32768,
  SC_BG_ALPHA = 65536,
  SC_BORDER_OUTSIDE = 131072,
  SC_RESERVE_LINES = 262144,
  SC_FIT_ROWS = 524288 /* collection: fixed-height item rows, as many as fit (at most SC_ROWS), scrolling */
};
enum mp_scene_dimension { SC_FIXED, SC_GROW, SC_FIT_CONTENT, SC_PERCENT };
#define SC_LITERAL UINT32_C(0x01000000)
#define SC_TRANSPARENT UINT32_C(0xffffffff)
typedef struct {
  uint32_t word[MP_SCENE_NODE_WORDS];
} mp_scene_node;
typedef struct {
  uint32_t word[MP_SCENE_SCREEN_WORDS];
} mp_scene_screen;
#endif
