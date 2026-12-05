/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_PICKER_H
#define MINPOCKET_PICKER_H
#include "minpocket-ui.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mp_ui_picker mp_ui_picker;
enum mp_ui_picker_kind { MP_UI_PICK_FILE, MP_UI_PICK_FOLDER };
enum mp_ui_picker_access { MP_UI_PICK_READ, MP_UI_PICK_WRITE };
enum mp_ui_picker_result { MP_UI_PICK_PENDING, MP_UI_PICK_SELECTED, MP_UI_PICK_CANCELLED };

typedef struct {
    const char *title;
    enum mp_ui_picker_kind kind;
    enum mp_ui_picker_access access;
} mp_ui_picker_config;

/* Opens on primary Data, with SD2 available in Places. The title is copied. */
mp_ui_picker *mp_ui_picker_open(const mp_ui_picker_config *);
void mp_ui_picker_close(mp_ui_picker *);
/* MENU opens Places; TOGGLE selects the current folder. */
enum mp_ui_picker_result mp_ui_picker_key(mp_ui_picker *,enum mp_ui_input_key);
/* On the MP1, SEL opens Places and Start selects the current folder. */
enum mp_ui_picker_result mp_ui_picker_input(mp_ui_picker *,const mp_event *);
void mp_ui_picker_draw(mp_ui_picker *,const mp_ui_surface *,const mp_ui_theme *);
/* The selected path is available until close. The descriptor is owned by the
 * picker unless taken. A write file opens an existing file without truncation.
 * For folders, use the descriptor as a base for openat-style operations. */
const char *mp_ui_picker_path(const mp_ui_picker *);
int mp_ui_picker_take_fd(mp_ui_picker *);

#ifdef __cplusplus
}
#endif
#endif
