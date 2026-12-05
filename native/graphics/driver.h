/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_GRAPHICS_DRIVER_H
#define MP_GRAPHICS_DRIVER_H
#include <stdint.h>
/* The GPU userspace driver comes from the active cache slot when it can.
 *
 * Once the application store is mounted, Root's worker binds the cache slot's
 * graphics lib directory (EROFS-LZ4, read-only) at /run/minpocket-graphics/<release>, so the
 * compositor and RetroArch map the same lazily loaded, evictable pages.
 * No slot, stale slot or failure: every client uses the runtime's installed
 * file (apps:/runtimes/minpocket-graphics/<abi>/<release>/lib/libmali.so.1). */
enum {MP_GRAPHICS_DRIVER_ABSENT,MP_GRAPHICS_DRIVER_RUNNING,MP_GRAPHICS_DRIVER_READY,MP_GRAPHICS_DRIVER_FAILED};
/* Starts the bind worker once the graphics runtime is installed, reaps it, returns the state.
 * Cheap and idempotent; Root calls it from the session and the graphics service. */
int mp_graphics_driver_tick(uint64_t now_ms);
/* Worker process entry (launcher --graphics-driver-worker). */
int mp_graphics_driver_worker(void);
#endif
