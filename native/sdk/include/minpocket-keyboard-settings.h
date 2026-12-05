/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_KEYBOARD_SETTINGS_H
#define MINPOCKET_KEYBOARD_SETTINGS_H
#include "minpocket-keyboard.h"
#ifdef __cplusplus
extern "C" {
#endif
#define MP_KEYBOARD_SETTINGS_PATH "/run/minpocket-keyboard-settings"
enum mp_keyboard_shortcut { MP_KS_DELETE,MP_KS_CUT,MP_KS_PREVIOUS_LAYOUT,MP_KS_NEXT_LAYOUT,MP_KS_TEXT,MP_KS_SPACE,MP_KS_ACCEPT,MP_KS_COUNT };
#define MP_KEYBOARD_BINDINGS_DEFAULT 800667
/* A permutation of X,Y,L,R,L2,R2,Start. Directions, global A/B and SEL remain available. */
typedef struct { unsigned button[MP_KS_COUNT]; } mp_keyboard_settings;
int mp_keyboard_settings_decode(unsigned,mp_keyboard_settings *);
unsigned mp_keyboard_settings_encode(const mp_keyboard_settings *);
unsigned mp_keyboard_settings_swap(unsigned packed,unsigned action,unsigned button);
mp_keyboard_settings mp_keyboard_settings_read(void);
void mp_keyboard_settings_configure(unsigned packed);
const char *mp_keyboard_shortcut_name(unsigned action);
const char *mp_keyboard_shortcut_label(const mp_keyboard_settings *,unsigned action);
const uint8_t *mp_keyboard_shortcut_glyph(const mp_keyboard_settings *,unsigned action);
int mp_keyboard_settings_key(const mp_keyboard_settings *,int physical_key);
#ifdef __cplusplus
}
#endif
#endif
