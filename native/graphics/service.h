/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_GRAPHICS_SERVICE_H
#define MP_GRAPHICS_SERVICE_H
#include <stdint.h>
/* Root calls this only after both confirmed display refreshes. No timer/thread. */
int mp_graphics_tick(uint64_t now_ms);
#endif
