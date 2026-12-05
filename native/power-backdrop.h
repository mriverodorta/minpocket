/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_POWER_BACKDROP_H
#define MP_POWER_BACKDROP_H
#include "font.h"

struct mp_power_backdrop;
struct mp_power_backdrop *mp_power_backdrop_start(const struct mp_font_surface *surface);
int mp_power_backdrop_ready(const struct mp_power_backdrop *backdrop);
void mp_power_backdrop_paint(const struct mp_power_backdrop *backdrop,
                             const struct mp_font_surface *surface, unsigned alpha);
void mp_power_backdrop_release(struct mp_power_backdrop *backdrop);
#endif
