/* SPDX-License-Identifier: GPL-2.0-only */
#include "../include/minpocket-document.h"
#include <string.h>
int mp_ui_home_arrange(unsigned width, unsigned height, unsigned mode,
                       unsigned expanded, mp_ui_home_regions *out) {
  if (!out || width < 480 || height < 320 || mode > 3)
    return -1;
  memset(out, 0, sizeof *out);
  unsigned rail = expanded ? mp_theme_metric(MP_TM_WORKSPACE_MENU)
                           : mp_theme_metric(MP_TM_WORKSPACE_RAIL),
           inset = mp_theme_metric(MP_TM_CONTENT_INSET);
  if (rail + inset * 2 >= width)
    return -1;
  out->navigation = (mp_ui_bounds){0, 64, (int)rail, (int)height - 80};
  mp_ui_bounds area = {(int)(rail + inset), 80, (int)(width - rail - inset * 2),
                       (int)height - 104};
  mp_ui_layout_item rows[2];
  mp_ui_bounds split[2];
  out->gap = mp_theme_metric(MP_TM_CARD_GAP);
  if (mode == MP_THEME_COVERS) {
    rows[0] = (mp_ui_layout_item){(unsigned)area.height * 54 / 100, 0, 0};
    rows[1] = (mp_ui_layout_item){0, 1, 0};
    if (mp_ui_layout_arrange(area, MP_UI_LAYOUT_COLUMN, 24, MP_UI_LAYOUT_START,
                             MP_UI_LAYOUT_START, MP_UI_LAYOUT_NEAREST, rows, 2,
                             split))
      return -1;
    mp_ui_layout_item cols[] = {{(unsigned)area.width * 43 / 100, 0, 0},
                                {0, 1, 0}};
    mp_ui_bounds top[2];
    if (mp_ui_layout_arrange(split[0], MP_UI_LAYOUT_ROW, 32, MP_UI_LAYOUT_START,
                             MP_UI_LAYOUT_START, MP_UI_LAYOUT_NEAREST, cols, 2,
                             top))
      return -1;
    out->artwork = top[0];
    out->details = top[1];
    out->collection = split[1];
    out->columns = 4;
    out->rows = 1;
  } else if (mode == MP_THEME_LIST) {
    mp_ui_layout_item cols[] = {{(unsigned)area.width * 52 / 100, 0, 0},
                                {0, 1, 0}};
    mp_ui_bounds sides[2];
    if (mp_ui_layout_arrange(area, MP_UI_LAYOUT_ROW, 24, MP_UI_LAYOUT_START,
                             MP_UI_LAYOUT_START, MP_UI_LAYOUT_NEAREST, cols, 2,
                             sides))
      return -1;
    out->collection = sides[0];
    rows[0] = (mp_ui_layout_item){(unsigned)area.height * 46 / 100, 0, 0};
    rows[1] = (mp_ui_layout_item){0, 1, 0};
    if (mp_ui_layout_arrange(sides[1], MP_UI_LAYOUT_COLUMN, 24,
                             MP_UI_LAYOUT_START, MP_UI_LAYOUT_START,
                             MP_UI_LAYOUT_NEAREST, rows, 2, split))
      return -1;
    out->artwork = split[0];
    out->details = split[1];
    out->columns = 1;
    out->rows = 7;
    out->gap = 8;
  } else {
    rows[0] = (mp_ui_layout_item){mode == MP_THEME_GRID ? 156u : 250u, 0, 0};
    rows[1] = (mp_ui_layout_item){0, 1, 0};
    if (mp_ui_layout_arrange(area, MP_UI_LAYOUT_COLUMN, 24, MP_UI_LAYOUT_START,
                             MP_UI_LAYOUT_START, MP_UI_LAYOUT_NEAREST, rows, 2,
                             split))
      return -1;
    out->details = split[0];
    out->artwork =
        (mp_ui_bounds){split[0].x + (int)split[0].width / 2, split[0].y,
                       split[0].width / 2, split[0].height};
    out->collection = split[1];
    out->columns = mp_theme_metric(MP_TM_HOME_COLUMNS);
    out->rows = mode == MP_THEME_GRID ? 2 : 1;
  }
  return 0;
}
int mp_ui_collection_bounds(mp_ui_bounds area, unsigned columns, unsigned rows,
                            unsigned gap, unsigned slot, mp_ui_bounds *out) {
  if (!out || !columns || columns > 8 || !rows || rows > 12 ||
      slot >= columns * rows)
    return -1;
  mp_ui_layout_item items[12];
  mp_ui_bounds row[12], col[12];
  for (unsigned i = 0; i < rows; i++)
    items[i] = (mp_ui_layout_item){0, 1, 0};
  if (mp_ui_layout_arrange(area, MP_UI_LAYOUT_COLUMN, gap, MP_UI_LAYOUT_START,
                           MP_UI_LAYOUT_START, MP_UI_LAYOUT_NEAREST, items,
                           rows, row))
    return -1;
  for (unsigned i = 0; i < columns; i++)
    items[i] = (mp_ui_layout_item){0, 1, 0};
  if (mp_ui_layout_arrange(row[slot / columns], MP_UI_LAYOUT_ROW, gap,
                           MP_UI_LAYOUT_START, MP_UI_LAYOUT_START,
                           MP_UI_LAYOUT_NEAREST, items, columns, col))
    return -1;
  *out = col[slot % columns];
  return 0;
}
int mp_ui_collection_move(unsigned mode, unsigned columns, unsigned count,
                          unsigned current, int horizontal, int vertical) {
  if (!count)
    return -1;
  if (current >= count)
    current = count - 1;
  int delta = horizontal;
  if (vertical)
    delta = vertical * (int)(mode == MP_THEME_LIST ? 1 : columns);
  int64_t n = (int64_t)current + delta;
  return n < 0 || n >= (int64_t)count ? -1 : (int)n;
}
