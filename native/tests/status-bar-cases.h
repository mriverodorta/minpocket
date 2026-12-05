/* SPDX-License-Identifier: GPL-2.0-only */
/* Frozen fixture order shared by the pre-refactor oracle and current renderer. */
static const int status_levels[] = {-1, 0, 1, 9, 10, 63, 75, 99, 100};
static const unsigned status_times[] = {0, 400, 1200, 2800, 3599};
static const unsigned status_motion_times[] = {0, 50, 100, 250, 400, 800, 1200};
enum { STATUS_GOLDEN_BYTES = 155 * 28 * 4, STATUS_GOLDEN_FRAMES = 9 * 2 * 7 * 5 + 14 };
