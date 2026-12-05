/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_MOTION_H
#define MINPOCKET_MOTION_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* One monotonic timestamp and earliest deadline for a whole component tree. */
struct mp_ui_clock { uint64_t now_ms, next_ms; int animate; };
enum mp_ui_easing { MP_EASE_OUT_CUBIC, MP_EASE_LINEAR, MP_EASE_IN_OUT_CUBIC };
struct mp_ui_motion { int from, target; uint64_t start_ms; unsigned duration_ms; enum mp_ui_easing easing; };

void mp_ui_clock_begin(struct mp_ui_clock *clock, uint64_t now_ms, int animate);
void mp_ui_clock_request(struct mp_ui_clock *clock, unsigned wait_ms);
unsigned mp_ui_clock_wait(const struct mp_ui_clock *clock, uint64_t now_ms);
int mp_ui_motion_value(const struct mp_ui_motion *motion, const struct mp_ui_clock *clock);
void mp_ui_motion_to(struct mp_ui_motion *motion, int target, unsigned duration_ms,
                     const struct mp_ui_clock *clock);
void mp_ui_motion_schedule(struct mp_ui_motion *motion, struct mp_ui_clock *clock);

#ifdef __cplusplus
}
#endif

#endif
