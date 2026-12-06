/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_CHARGING_SCREEN_H
#define MP_CHARGING_SCREEN_H
#include "../include/minpocket-ui.h"
#include "../../font.h"

/* The same screen drawn directly on a rotated display surface (the launcher's scanout), landscape logical size.
 * Same return value as mp_ui_charging_screen_draw. */
unsigned mp_charging_screen_draw(const mp_ui_charging_screen *screen, const struct mp_font_surface *surface,
                                 const mp_ui_theme *theme, uint64_t now_ms);
#endif
