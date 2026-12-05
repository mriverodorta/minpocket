/* SPDX-License-Identifier: GPL-2.0-only */
#include "../include/minpocket-ui.h"
#include "../include/minpocket-theme.h"

mp_ui_theme mp_ui_default_theme(void)
{
    const mp_theme_profile *p=mp_theme_get();const uint32_t *c=p->colors;
    return (mp_ui_theme){.background=c[MP_TC_BACKGROUND],.panel=c[MP_TC_PANEL],.text=c[MP_TC_TEXT],.muted=c[MP_TC_MUTED],.disabled=c[MP_TC_DISABLED],.focus=c[MP_TC_ACCENT],.focused_row=c[MP_TC_SELECTED],.divider=c[MP_TC_BORDER],.danger=c[MP_TC_DANGER]};
}
