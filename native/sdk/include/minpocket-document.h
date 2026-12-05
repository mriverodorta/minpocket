/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_DOCUMENT_H
#define MINPOCKET_DOCUMENT_H
#include "minpocket-clay.h"
#include "minpocket-components.h"
#include "minpocket-font.h"
#include "minpocket-theme.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mp_ui_document mp_ui_document;
typedef void (*mp_ui_custom_painter)(const mp_ui_canvas *, mp_ui_bounds,
                                     void *payload, uint32_t color,
                                     void *context);
mp_ui_document *mp_ui_document_create(unsigned elements, unsigned text_words);
void mp_ui_document_destroy(mp_ui_document *);
int mp_ui_document_begin(mp_ui_document *, unsigned width, unsigned height);
int mp_ui_document_end(mp_ui_document *, const mp_ui_canvas *,
                       mp_ui_custom_painter, void *);
const char *mp_ui_document_error(const mp_ui_document *);
int mp_ui_document_bounds(mp_ui_document *,uint32_t clay_id,mp_ui_bounds *);
Clay_Color mp_ui_clay_color(enum mp_theme_role);
void mp_ui_document_mask(const mp_ui_canvas *, mp_ui_bounds, void *, uint32_t,
                         void *);
void mp_ui_panel_paint(const mp_ui_canvas *, mp_ui_bounds, uint32_t color,
                       unsigned radius);
enum mp_ui_form_kind {
  MP_UI_FORM_TITLE,
  MP_UI_FORM_ROW,
  MP_UI_FORM_SWITCH,
  MP_UI_FORM_CHECK,
  MP_UI_FORM_RADIO,
  MP_UI_FORM_FIELD,
  MP_UI_FORM_ACTION,
  MP_UI_FORM_NOTE,
  MP_UI_FORM_PROGRESS
};
typedef struct {
  unsigned kind;
  const char *text, *value;
  unsigned focused, checked, disabled;
} mp_ui_form_item;
void mp_ui_form_paint(const mp_ui_canvas *, mp_ui_bounds,
                      const mp_ui_form_item *);
/* Shared Clay regions and collection navigation for Home and Apps. */
typedef struct {
  mp_ui_bounds navigation, artwork, details, collection;
  unsigned columns, rows, gap;
} mp_ui_home_regions;
int mp_ui_home_arrange(unsigned width, unsigned height, unsigned mode,
                       unsigned expanded, mp_ui_home_regions *);
int mp_ui_collection_bounds(mp_ui_bounds area, unsigned columns, unsigned rows,
                            unsigned gap, unsigned slot, mp_ui_bounds *);
int mp_ui_collection_move(unsigned mode, unsigned columns, unsigned count,
                          unsigned current, int horizontal, int vertical);
#ifdef __cplusplus
}
#endif
#endif
