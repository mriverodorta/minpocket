// SPDX-License-Identifier: GPL-2.0-only
#ifndef MINPOCKET_KEYBOARD_H
#define MINPOCKET_KEYBOARD_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "minpocket.h"

enum { MP_KEYBOARD_MAX = 255, MP_KEYBOARD_FIELDS = 8 };
enum mp_keyboard_field_type { MP_KEYBOARD_TEXT, MP_KEYBOARD_FILENAME, MP_KEYBOARD_PASSWORD, MP_KEYBOARD_PIN };
enum mp_keyboard_key {
    MP_KB_LEFT, MP_KB_RIGHT, MP_KB_UP, MP_KB_DOWN, MP_KB_A, MP_KB_B, MP_KB_X, MP_KB_Y,
    MP_KB_L, MP_KB_R, MP_KB_L2, MP_KB_R2, MP_KB_SELECT, MP_KB_START, MP_KB_KEY_COUNT
};

struct mp_keyboard_field {
    const char *label;
    const char *value;
    enum mp_keyboard_field_type type;
    bool select_all;
};

typedef struct mp_keyboard mp_keyboard;
/* A NULL text requests an asynchronous paste. Complete it with mp_keyboard_paste. */
typedef int (*mp_keyboard_clipboard_fn)(void *,const char *text);
void mp_keyboard_clipboard(mp_keyboard *,mp_keyboard_clipboard_fn,void *);
void mp_keyboard_paste(mp_keyboard *,const char *);
/* Return NULL to accept, or a short error message to keep the keyboard open.
 * The value is owned by PocketKeys and valid only during the callback. */
typedef const char *(*mp_keyboard_accept_fn)(void *, const char *const *, unsigned);
typedef void (*mp_keyboard_notice_fn)(void *, const char *);

mp_keyboard *mp_keyboard_create(void);
void mp_keyboard_destroy(mp_keyboard *);
/* Bind once. The SDK owns modal input, timing, clipboard and overlay painting.
 * Apps redraw on MP_EVENT_MODAL and receive no captured button events. */
int mp_keyboard_attach(mp_keyboard *,mp_client *);
bool mp_keyboard_attached(const mp_keyboard *);
bool mp_keyboard_open(mp_keyboard *, const struct mp_keyboard_field *, unsigned count,
                      const char *title, const char *confirm,
                      mp_keyboard_accept_fn, mp_keyboard_notice_fn, void *);
bool mp_keyboard_active(const mp_keyboard *);
void mp_keyboard_input(mp_keyboard *, enum mp_keyboard_key, bool down, uint64_t ms);
void mp_keyboard_suspend(mp_keyboard *);
/* Return true if a timer changed the UI. Return -1 from wait when no timer is armed. */
bool mp_keyboard_tick(mp_keyboard *, uint64_t ms);
int mp_keyboard_wait(const mp_keyboard *, uint64_t ms);
/* Draw onto a previously rendered 960 × 720 frame. */
void mp_keyboard_draw(const mp_keyboard *, uint32_t *);
/* Standalone OS modal integration. The shared SDK owns physical key mapping,
 * rejects kernel repeat events and applies configured shortcuts/confirm layout.
 * Returns true while the keyboard owns the event, including its closing release. */
bool mp_keyboard_handle_event(mp_keyboard *,const mp_event *,uint64_t ms);
/* Paint a full 960x720 canvas with arbitrary pixel strides, including MP1 scanout.
 * Scratch storage is lazy and erased/released when the modal closes. */
int mp_keyboard_draw_strided(mp_keyboard *,uint32_t *,ptrdiff_t x_stride,ptrdiff_t y_stride);

#endif
