/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_ACTION_DIALOG_H
#define MP_ACTION_DIALOG_H
#include "../include/minpocket-ui.h"
#include "../../font.h"

/* Use the same dialog directly on a rotated display surface. */
void mp_action_dialog_draw(const mp_ui_action_dialog *dialog,
                           const struct mp_font_surface *surface, const mp_ui_theme *theme,
                           unsigned blur_radius);
void mp_action_blur_backdrop(const struct mp_font_surface *surface, unsigned radius);
#endif
