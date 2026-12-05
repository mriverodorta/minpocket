/* SPDX-License-Identifier: GPL-2.0-only */
#include "../include/minpocket-document.h"
#include <stdio.h>
#include <string.h>
static void rect(const mp_ui_canvas *c, int x, int y, int w, int h,
                 uint32_t color) {
  mp_ui_panel_paint(c, (mp_ui_bounds){x, y, w, h}, color, 0);
}
static void text(const mp_ui_canvas *c, int x, int y, unsigned h,
                 const char *value, unsigned width, uint32_t color) {
  char buffer[1024];
  snprintf(buffer, sizeof buffer, "%s", value ? value : "");
  size_t n = strlen(buffer);
  if(mp_font_width_px(buffer,h)>width){
    do {
      if(!n){buffer[0]=0;break;}
      do {n--;} while(n&&((unsigned char)buffer[n]&0xc0)==0x80);
      buffer[n]=0;
      if(n+4<sizeof buffer)strcpy(buffer+n,"...");
    } while(mp_font_width_px(buffer,h)>width);
  }
  struct mp_font_surface s = {c->pixels, c->width, c->height, c->x_stride,
                              c->y_stride};
  mp_font_draw_px(&s, x, y, h, buffer, color);
}
static void outline(const mp_ui_canvas *c, int x, int y, int w, int h,
                    uint32_t color) {
  rect(c, x, y, w, 1, color);
  rect(c, x, y + h - 1, w, 1, color);
  rect(c, x, y, 1, h, color);
  rect(c, x + w - 1, y, 1, h, color);
}
void mp_ui_form_paint(const mp_ui_canvas *c, mp_ui_bounds b,
                      const mp_ui_form_item *i) {
  if (!c || !i || b.width < 48 || b.height < 1)
    return;
  const uint32_t *colors = mp_theme_get()->colors;
  int x = b.x, y = b.y, w = b.width, h = b.height;
  unsigned size = i->kind == MP_UI_FORM_TITLE  ? 28
                  : i->kind == MP_UI_FORM_NOTE ? 14
                                               : 21;
  int ink_y = y + (h - (int)size) / 2;
  const char *value = i->value ? i->value : "", *label = i->text ? i->text : "";
  if (i->kind == MP_UI_FORM_TITLE) {
    text(c, x, y + 10, size, label, (unsigned)w, colors[MP_TC_ACCENT]);
    return;
  }
  if (i->kind == MP_UI_FORM_NOTE) {
    text(c, x, y + 6, size, label, (unsigned)w,
         colors[i->disabled ? MP_TC_DANGER : MP_TC_MUTED]);
    return;
  }
  if (i->kind == MP_UI_FORM_PROGRESS) {
    unsigned p = 0;
    (void)sscanf(value, "%u", &p);
    if (p > 100)
      p = 100;
    rect(c, x, y, w, h, colors[MP_TC_TRACK]);
    rect(c, x, y, w * (int)p / 100, h, colors[MP_TC_ACCENT]);
    return;
  }
  if (i->kind == MP_UI_FORM_ACTION) {
    if (i->checked)
      mp_ui_panel_paint(c, b, colors[MP_TC_TRACK],
                        mp_theme_metric(MP_TM_CORNER));
  } else
    rect(c, x, y + h - 1, w, 1, colors[MP_TC_BORDER]);
  uint32_t ink = colors[i->disabled ? MP_TC_DISABLED : MP_TC_TEXT];
  if (i->focused && i->kind != MP_UI_FORM_FIELD) {
    mp_ui_panel_paint(c, b, colors[MP_TC_SELECTED],
                      mp_theme_metric(MP_TM_CORNER));
    outline(c, x, y, w, h, colors[MP_TC_ACCENT]);
  }
  if (i->kind == MP_UI_FORM_FIELD) {
    int label_width = w / 4, left = x + label_width;
    mp_ui_panel_paint(c, (mp_ui_bounds){left, y + 4, w - label_width, h - 8},
                      colors[i->focused ? MP_TC_SELECTED : MP_TC_INPUT_BG],
                      mp_theme_metric(MP_TM_CORNER));
    if (i->focused)
      outline(c, left, y + 4, w - label_width, h - 8, colors[MP_TC_ACCENT]);
    text(c, x, ink_y, 21, label, (unsigned)label_width - 16,
         colors[MP_TC_TEXT]);
    text(c, left + 16, ink_y, 21, value, (unsigned)(w - label_width - 32), ink);
    return;
  }
  if (i->kind == MP_UI_FORM_SWITCH) {
    int sx = x + w - 64, sy = y + (h - 24) / 2;
    mp_ui_panel_paint(c, (mp_ui_bounds){sx, sy, 48, 24}, colors[MP_TC_TRACK],
                      mp_theme_metric(MP_TM_CORNER));
    rect(c, sx + (i->checked ? 27 : 3), sy + 3, 18, 18,
         colors[i->checked ? MP_TC_ACCENT : MP_TC_MUTED]);
    text(c, x + 16, ink_y, 21, label, (unsigned)(w - 104), ink);
    return;
  }
  if (i->kind == MP_UI_FORM_CHECK || i->kind == MP_UI_FORM_RADIO) {
    int cx = x + w - 48, cy = y + (h - 32) / 2;
    outline(c, cx + 4, cy + 4, 24, 24, colors[MP_TC_ACCENT]);
    if (i->checked) {
      for (int p = 0; p < 5; p++)
        rect(c, cx + 8 + p, cy + 16 + p, 2, 2, colors[MP_TC_ACCENT]);
      for (int p = 0; p < 11; p++)
        rect(c, cx + 12 + p, cy + 20 - p, 2, 2, colors[MP_TC_ACCENT]);
    }
    text(c, x + 16, ink_y, 21, label, (unsigned)(w - 260), ink);
    unsigned width = mp_font_width_px(value, 14);
    if (width > 180)
      width = 180;
    text(c, cx - 24 - (int)width, y + (h - 14) / 2, 14, value, width,
         colors[MP_TC_MUTED]);
    return;
  }
  unsigned width = mp_font_width_px(value, 21);
  if (width > (unsigned)w / 2)
    width = (unsigned)w / 2;
  if (*value)
    text(c, x + w - 16 - (int)width, ink_y, 21, value, width,
         colors[i->focused ? MP_TC_TEXT : MP_TC_MUTED]);
  text(c, x + 16, ink_y, size, label,
       (unsigned)w - 32 - (*value ? width + 24 : 0), ink);
}
