/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_TASK_VIEW_H
#define MP_TASK_VIEW_H
/* One task of the task switcher as plain data (T124 M5): the session fills it, the system overlay draws it with the
 * UI 2 task switcher. Free of both UI libraries, whose type names collide. */
#include <stdint.h>

enum mp_task_icon_format { MP_TASK_ICON_XRGB, MP_TASK_ICON_RGBA, MP_TASK_ICON_ARGB }; /* as enum mp_ui_icon_format */

struct mp_task_view {
    const char *title, *status; /* status NULL or shown as "title (status)" */
    const char *accept;         /* NULL: "Switch"; "": no Accept */
    const uint32_t *icon;       /* NULL: the title's initial */
    unsigned icon_width, icon_height, icon_format;
    unsigned closable : 1, can_stop : 1, can_force : 1;
};

#endif
