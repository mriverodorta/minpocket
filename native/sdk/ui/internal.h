/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_UI_INTERNAL_H
#define MINPOCKET_UI_INTERNAL_H
#include "../include/minpocket-ui.h"
#include "../include/minpocket-layout.h"
#include "../../text-wrap.h"

enum { UI_BODY = 19, UI_SMALL = 16, UI_TITLE = 26, UI_PAD = 20, UI_MENU_ROW = 44 };
int ui_min(int a, int b);
int ui_max(int a, int b);
int ui_surface_valid(const mp_ui_surface *surface);
mp_ui_bounds ui_intersect(mp_ui_bounds a, mp_ui_bounds b);
mp_ui_bounds ui_viewport(const mp_ui_surface *surface);
mp_ui_result ui_result(enum mp_ui_result_kind kind);
void ui_fill(const mp_ui_surface *surface, mp_ui_bounds bounds, uint32_t color);
void ui_dim(const mp_ui_surface *surface);
void ui_outline(const mp_ui_surface *surface, mp_ui_bounds bounds, uint32_t color);
void ui_text(const mp_ui_surface *surface, mp_ui_bounds bounds, mp_ui_bounds clip,
             unsigned size, const char *text, enum mp_ui_alignment align, uint32_t color);
void ui_mask(const mp_ui_surface *surface, mp_ui_bounds bounds, mp_ui_bounds clip,
             const mp_ui_cell *cell, enum mp_ui_alignment align, uint32_t color);

#endif
