// SPDX-License-Identifier: GPL-2.0-only
#ifndef MINPOCKET_THEME_H
#define MINPOCKET_THEME_H
#include <stdint.h>
#include "style.h"
#include "sdk/include/minpocket-theme.h"

enum { MP_THEME_ICON_COLORS = 13, MP_THEME_STATUS_TEXT = 13,
       MP_THEME_STATUS_ALERT = 14, MP_THEME_DEBUG_TEXT = MP_THEME_STATUS_ALERT, MP_THEME_COLORS = 15 };
/* Shared Tokyo Night red for critical status and development selection. */
#define MP_THEME_ALERT_RED UINT32_C(0xf7768e)
#define MP_FONT_DEBUG_RED MP_THEME_ALERT_RED
enum { MP_THEME_STATUS_ORDER_LIMIT = 16 };

struct mp_theme {
    struct { uint32_t surface, text, muted, accent, panel, boundary, status_text; } colors;
    struct { unsigned title, page, menu, body, hint; } font_scale;
    struct {
        struct mp_box_style box;
        struct mp_layout_style layout;
        unsigned icon_height, text_height, text_gap, transition_ms;
        unsigned pixel_scale; /* 0/1 = native; 2 = exact 2x for the whole group. */
        const char *indicator_order[MP_THEME_STATUS_ORDER_LIMIT];
        unsigned indicator_order_count;
        enum mp_ui_easing transition_easing;
        int visible, animations, collapse_hidden;
    } status;
    uint32_t icon_palette[MP_THEME_ICON_COLORS];
};
/* Compiled from the theme JSON. No runtime JSON parsing or filesystem reads. */
extern const struct mp_theme mp_theme_default;
/* Native hosts use the identical shared theme profile as SDK applications. */
static inline const struct mp_theme *mp_theme_active(void)
{
 const mp_theme_profile *p=mp_theme_get();if(!p->id)return &mp_theme_default;
 static _Thread_local struct mp_theme active;static _Thread_local uint64_t revision;
 uint64_t g=mp_theme_generation();if(revision==g)return &active;revision=g;active=mp_theme_default;const uint32_t *c=p->colors;
 active.colors.surface=active.status.box.background=c[MP_TC_BACKGROUND];active.colors.panel=c[MP_TC_PANEL];active.colors.text=active.colors.status_text=c[MP_TC_TEXT];active.colors.muted=c[MP_TC_MUTED];active.colors.accent=c[MP_TC_SUCCESS];active.colors.boundary=c[MP_TC_ACCENT];
 active.status.box.border_color=c[MP_TC_ACCENT];active.status.box.frame.highlight=c[MP_TC_ACCENT];active.status.box.frame.light=c[MP_TC_TEXT];active.status.box.frame.mid=c[MP_TC_TITLE];active.status.box.frame.face=c[MP_TC_TRACK];active.status.box.frame.shadow=c[MP_TC_SHADOW];active.status.box.frame.recess=c[MP_TC_RECESS];
 active.icon_palette[0]=c[MP_TC_BACKGROUND];active.icon_palette[1]=c[MP_TC_SURFACE];active.icon_palette[2]=c[MP_TC_PANEL];active.icon_palette[3]=c[MP_TC_BORDER];active.icon_palette[4]=c[MP_TC_TITLE];active.icon_palette[5]=c[MP_TC_ACCENT];active.icon_palette[6]=c[MP_TC_TEXT];
 for(unsigned i=7;i<MP_THEME_ICON_COLORS;i++)active.icon_palette[i]=mp_pixel_blend(c[MP_TC_BORDER],c[MP_TC_ACCENT],(i-6)*255/6);
 return &active;
}
#endif
