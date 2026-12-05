/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_TASK_SWITCHER_H
#define MP_TASK_SWITCHER_H
#include "../include/minpocket-ui.h"
#include "../../font.h"

/* The same task switcher directly on a rotated display surface (OS session). */
void mp_task_switcher_draw(const mp_ui_task_switcher *switcher, const struct mp_font_surface *surface,
                           const mp_ui_theme *theme);
/* The task manager (status line, Y and SELECT+X) directly on a display surface. */
void mp_task_manager_draw(const mp_ui_task_manager *manager, const struct mp_font_surface *surface,
                          const mp_ui_theme *theme);
/* The panel the switcher occupies on a width x height surface; -1 when it does not fit. */
int mp_task_switcher_bounds(const mp_ui_task_switcher *switcher, unsigned width, unsigned height,
                            mp_ui_bounds *panel);
#endif
