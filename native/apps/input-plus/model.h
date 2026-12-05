// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_INPUT_PLUS_MODEL_H
#define MP_INPUT_PLUS_MODEL_H
#include "../../stick-calibration.h"
#include <linux/input.h>
#include <stdbool.h>

enum input_view { CONTROLLER, ADJUST };
enum input_step { REVIEW, CENTER, SWEEP };
enum { INPUT_TRAIL = 80, INPUT_CENTER_MS = 1250 };
struct input_point { int x, y; };
struct input_state {
    enum input_view view;
    enum input_step step;
    struct mp_stick_profile saved, draft;
    bool calibrated, capture, exit_latch, seen[MP_STICK_AXES], focus;
    bool down[KEY_CNT];
    int raw[MP_STICK_AXES];
    int sampled_low[MP_STICK_AXES], sampled_high[MP_STICK_AXES], sum[MP_STICK_AXES];
    unsigned sample_count;
    uint64_t time_start, next_sample;
    unsigned events, trail_count, trail_next;
    struct input_point trail[INPUT_TRAIL];
    const char *message;
};
void input_init(struct input_state *, int config);
void input_focus(struct input_state *, bool focused);
void input_tick(struct input_state *, uint64_t now);
bool input_event(struct input_state *, int type, int code, int value, uint64_t now, int config);
int input_percent(unsigned axis, int raw);
#endif
