// SPDX-License-Identifier: GPL-2.0-only
#ifndef MINPOCKET_POWER_HOLD_H
#define MINPOCKET_POWER_HOLD_H
#include <stdint.h>

struct mp1_display;
struct mp1_frame;

/* Power-chip start hold (T131, owner 2026-12-06). The RK817 MFD binds at ~0.12 s, before /init; the SD card and the
 * battery depend on it. When it did not bind, the launcher's first frame is a charging screen instead of Home (no
 * Home that only looks working), nothing else starts, and every 30 s the driver is asked to bind again. Once the chip
 * answers and the battery reads at least MP_POWER_HOLD_START_UV, the device restarts into a normal boot. */
#define MP_POWER_HOLD_START_UV 3600000
#define MP_POWER_HOLD_CHECK_MS 30000

/* Needs sysfs mounted. One readlink; true when the power chip's driver is not bound. */
int mp_power_hold_needed(void);
/* Paints the hold screen into a frame (used for the first boot frame). */
void mp_power_hold_paint(struct mp1_frame *frame, uint64_t elapsed_ms, unsigned next_check_s);
/* Never returns: holds until the chip is back, then restarts. The display must already show a frame. */
void mp_power_hold_run(struct mp1_display *display) __attribute__((noreturn));
/* T131 (second case): the driver bound but the power bus logged errors during boot (seen on 2026-12-06: no clock,
 * no codec, lost gauge counter). Shows the same screen at once, reads the battery monitor's samples from battery_fd,
 * and calls finish(0) (restart) once the bus has been quiet for 30 s with >= MP_POWER_HOLD_START_UV on the charger.
 * Without the charger the battery is near empty: finish(1) powers off cleanly at the first check. */
#define MP_POWER_HOLD_QUIET_MS 30000
void mp_power_hold_bus(struct mp1_display *display, int battery_fd, void (*finish)(int power_off)) __attribute__((noreturn));
#endif
