/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_KEYBOARD_INTERNAL_H
#define MP_KEYBOARD_INTERNAL_H
#include "../include/minpocket-keyboard.h"
#include "../include/minpocket-keyboard-settings.h"
struct field {
 char label[48],value[MP_KEYBOARD_MAX+1];
 unsigned cursor;
 enum mp_keyboard_field_type type;
 bool select_all;
};
struct mp_keyboard {
 mp_keyboard_settings settings;
 uint32_t *strided_frame;
 struct field fields[MP_KEYBOARD_FIELDS];
 char title[48],confirm[24],error[96],clipboard[MP_KEYBOARD_MAX+1];
 unsigned count,field,layout,row,col,anchor,word_origin,picker_index;
 int help,suggestion,last_direction,repeat;
 char predicted[4],pending;
 const char *picker;
 uint64_t deadlines[MP_KB_KEY_COUNT],word_at,suggested_at;
 bool text_focus,selecting,reveal,collapse,held[MP_KB_KEY_COUNT];
 mp_keyboard_accept_fn accept;
 mp_keyboard_notice_fn notice;
 void *context;
 mp_keyboard_clipboard_fn shared_clipboard;
 void *clipboard_context;
 bool paste_pending;
 unsigned paste_start,paste_end;
 void *binding;
 void (*unbind)(void *);
};
#endif
