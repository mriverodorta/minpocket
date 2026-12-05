// SPDX-License-Identifier: GPL-2.0-only
#define _POSIX_C_SOURCE 200809L
#include "model.h"
#include "../../sdk/include/minpocket-controls.h"
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool has_stick(const struct input_state *s)
{
    return s->seen[0] && s->seen[1];
}

int input_percent(unsigned axis, int raw)
{
    const int half = (mp_stick_max[axis] - mp_stick_min[axis]) / 2;
    return (raw - mp_stick_min[axis] - half) * 100 / half;
}

void input_init(struct input_state *s, int config)
{
    *s = (struct input_state){.focus = true, .saved = mp_stick_defaults()};
    if (config >= 0)
        s->calibrated = mp_stick_read(config, MP_STICK_FILE, &s->saved);
    s->draft = s->saved;
}

void input_focus(struct input_state *s, bool focused)
{
    s->focus = focused;
    if (focused)
        return;
    memset(s->down, 0, sizeof s->down);
    s->capture = s->exit_latch = false;
    if (s->step == CENTER) {
        s->step = REVIEW;
        s->message = "Center capture paused. Try again.";
    }
}

static void update_axis(struct input_state *s, unsigned axis, int value)
{
    if (value < 0 || value > 4095)
        return;
    s->raw[axis] = value;
    s->seen[axis] = true;
    if (!has_stick(s))
        return;
    s->trail[s->trail_next] = (struct input_point){s->raw[0], s->raw[1]};
    s->trail_next = (s->trail_next + 1) % INPUT_TRAIL;
    if (s->trail_count < INPUT_TRAIL)
        ++s->trail_count;
    if (s->step == SWEEP) {
        struct mp_stick_axis *a = &s->draft.axis[axis];
        if (value < a->min)
            a->min = value;
        if (value > a->max)
            a->max = value;
    }
}

void input_tick(struct input_state *s, uint64_t now)
{
    if (!s->focus || s->step != CENTER || now < s->next_sample)
        return;
    s->next_sample = now + 50;
    for (unsigned i = 0; i < MP_STICK_AXES; ++i) {
        int value = s->raw[i];
        if (value < s->sampled_low[i])
            s->sampled_low[i] = value;
        if (value > s->sampled_high[i])
            s->sampled_high[i] = value;
        s->sum[i] += value;
    }
    ++s->sample_count;
    if (now - s->time_start < INPUT_CENTER_MS)
        return;
    for (unsigned i = 0; i < MP_STICK_AXES; ++i) {
        if (s->sample_count < 12 || s->sampled_high[i] - s->sampled_low[i] > 8 ||
            abs(input_percent(i, s->sum[i] / (int)s->sample_count)) > 25) {
            s->step = REVIEW;
            s->message = "Center capture failed. Release the stick and try again.";
            return;
        }
    }
    for (unsigned i = 0; i < MP_STICK_AXES; ++i) {
        int zero = s->sum[i] / (int)s->sample_count;
        int noise = s->sampled_high[i] - s->sampled_low[i];
        s->draft.axis[i] = (struct mp_stick_axis){zero, zero, zero, noise + 4};
    }
    s->step = SWEEP;
    s->message = NULL;
}

static bool save(int dir, const struct mp_stick_profile *profile)
{
    if (dir < 0 || !mp_stick_valid(profile))
        return false;
    char temporary[64];
    snprintf(temporary, sizeof temporary, ".%s.%ld", MP_STICK_FILE, (long)getpid());
    int fd = openat(dir, temporary, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0)
        return false;
    bool ok = write(fd, profile, sizeof *profile) == sizeof *profile && fsync(fd) == 0;
    if (close(fd))
        ok = false;
    if (ok)
        ok = renameat(dir, temporary, dir, MP_STICK_FILE) == 0;
    if (!ok)
        unlinkat(dir, temporary, 0);
    return ok;
}

static void adjust(struct input_state *s, int key, uint64_t now, int config)
{
    if (key == BTN_SOUTH) {
        s->draft = s->saved;
        s->step = REVIEW;
        s->message = NULL;
        s->view = CONTROLLER;
    } else if (key == BTN_NORTH && s->step == REVIEW) {
        s->draft = mp_stick_defaults();
        s->message = "Defaults selected. Press Start to save.";
    } else if (key == BTN_EAST && s->step == REVIEW && has_stick(s)) {
        s->sample_count = 0;
        memset(s->sum, 0, sizeof s->sum);
        for (unsigned i = 0; i < MP_STICK_AXES; ++i) {
            s->sampled_low[i] = INT_MAX;
            s->sampled_high[i] = INT_MIN;
        }
        s->step = CENTER;
        s->next_sample = s->time_start = now;
        s->message = NULL;
    } else if (key == BTN_EAST && s->step == SWEEP) {
        if (mp_stick_valid(&s->draft)) {
            s->step = REVIEW;
            s->message = "Range captured. Test it before saving.";
        } else {
            s->message = "Move the stick fully in all four directions.";
        }
    } else if ((key == KEY_LEFT || key == KEY_RIGHT) && s->step == REVIEW && mp_stick_valid(&s->draft)) {
        for (unsigned i = 0; i < MP_STICK_AXES; ++i) {
            int next = s->draft.axis[i].deadzone + (key == KEY_LEFT ? -1 : 1);
            if (next >= 0 && next <= MP_STICK_MAX_DEADZONE)
                s->draft.axis[i].deadzone = next;
        }
    } else if (key == BTN_START && s->step == REVIEW) {
        const struct mp_stick_profile defaults = mp_stick_defaults();
        bool use_default = !memcmp(&s->draft, &defaults, sizeof defaults);
        bool saved = use_default
            ? config >= 0 && (unlinkat(config, MP_STICK_FILE, 0) == 0 || errno == ENOENT)
            : save(config, &s->draft);
        if (saved) {
            (void)fsync(config);
            s->saved = s->draft;
            s->calibrated = !use_default;
            s->message = "Saved for the next app you open.";
        } else {
            s->message = "Could not save calibration.";
        }
    }
}

bool input_event(struct input_state *s, int type, int code, int value, uint64_t now, int config)
{
    if (type == EV_ABS && (code == ABS_X || code == ABS_Y)) {
        ++s->events;
        update_axis(s, (unsigned)(code - ABS_X), value);
        return false;
    }
    if (type != EV_KEY || code < 0 || code >= KEY_CNT || (value != 0 && value != 1))
        return false;
    ++s->events;
    s->down[code] = value != 0;
    if (s->capture) {
        if (s->down[BTN_SELECT] && s->down[BTN_START]) {
            s->capture = false;
            s->exit_latch = true;
        }
        return false;
    }
    if (s->exit_latch) {
        if (!s->down[BTN_SELECT] && !s->down[BTN_START])
            s->exit_latch = false;
        return false;
    }
    if (!value || !s->focus)
        return false;
    code=(int)mp_ui_controls_code((unsigned)code);
    if (s->view == ADJUST) {
        adjust(s, code, now, config);
        return false;
    }
    if (code == BTN_SOUTH)
        return true;
    if (code == BTN_EAST)
        s->capture = true;
    else if (code == BTN_WEST) {
        s->view = ADJUST;
        s->message = NULL;
    } else if (code == BTN_NORTH) {
        s->trail_count = s->trail_next = 0;
    }
    return false;
}
