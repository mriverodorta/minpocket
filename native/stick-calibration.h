// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_STICK_CALIBRATION_H
#define MP_STICK_CALIBRATION_H

#include <fcntl.h>
#include <stdint.h>
#include <sys/stat.h>
#include <unistd.h>

#define MP_INPUT_PLUS_ID "org.minpocket.input-plus"
#define MP_STICK_FILE "mp1-stick-v1"
#define MP_STICK_PROFILE "/var/lib/minpocket/applications/user/" MP_INPUT_PLUS_ID "/config/" MP_STICK_FILE

enum { MP_STICK_AXES = 2, MP_STICK_MIN_TRAVEL = 50, MP_STICK_MAX_DEADZONE = 36 };
static const int mp_stick_min[MP_STICK_AXES] = {540, 536};
static const int mp_stick_max[MP_STICK_AXES] = {900, 896};

struct mp_stick_axis {
    int32_t min, center, max, deadzone;
};
struct mp_stick_profile {
    struct mp_stick_axis axis[MP_STICK_AXES];
};

static inline struct mp_stick_profile mp_stick_defaults(void)
{
    return (struct mp_stick_profile){.axis = {{540,720,900,0}, {536,716,896,0}}};
}

static inline int mp_stick_valid(const struct mp_stick_profile *profile)
{
    for (unsigned i = 0; i < MP_STICK_AXES; ++i) {
        const struct mp_stick_axis *a = &profile->axis[i];
        if (a->min < 0 || a->max > 4095 || a->center < 0 || a->center > 4095 ||
            a->center - a->min < MP_STICK_MIN_TRAVEL || a->max - a->center < MP_STICK_MIN_TRAVEL ||
            a->deadzone < 0 || a->deadzone > MP_STICK_MAX_DEADZONE)
            return 0;
    }
    return 1;
}

static inline int mp_stick_read(int dir, const char *path, struct mp_stick_profile *profile)
{
    int fd = openat(dir, path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0)
        return 0;
    struct stat st;
    struct mp_stick_profile value;
    int ok = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size == sizeof value &&
             read(fd, &value, sizeof value) == sizeof value && mp_stick_valid(&value);
    close(fd);
    if (ok)
        *profile = value;
    return ok;
}

/* Keep the established evdev coordinates and axis orientation for existing apps. */
static inline int mp_stick_correct(const struct mp_stick_profile *profile, unsigned axis, int raw)
{
    const struct mp_stick_axis *a = &profile->axis[axis];
    const int half = (mp_stick_max[axis] - mp_stick_min[axis]) / 2;
    const int center = mp_stick_min[axis] + half;
    if (raw <= a->min)
        return mp_stick_min[axis];
    if (raw >= a->max)
        return mp_stick_max[axis];
    const int delta = raw - a->center;
    if (delta < -a->deadzone)
        return center + (delta + a->deadzone) * half / (a->center - a->min - a->deadzone);
    if (delta > a->deadzone)
        return center + (delta - a->deadzone) * half / (a->max - a->center - a->deadzone);
    return center;
}
#endif
