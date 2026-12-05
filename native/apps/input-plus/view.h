// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_INPUT_PLUS_VIEW_H
#define MP_INPUT_PLUS_VIEW_H
#include "model.h"

struct input_view_context;
struct input_view_context *input_view_open(void);
void input_view_close(struct input_view_context *);
int input_draw(struct input_view_context *, const struct input_state *, uint32_t *pixels);
#endif
