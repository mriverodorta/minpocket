/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SHUTDOWN_STORAGE_H
#define MP_SHUTDOWN_STORAGE_H
#include <stdint.h>
struct mp_shutdown_storage {int started,ready,fd;uint64_t deadline;};
/* Call only after durable checkpoint/settings publication and app quit.
 * Emergency shutdown returns immediately without spawning or mounting. */
int mp_shutdown_storage_ready(struct mp_shutdown_storage *,uint64_t now,int emergency);
/* Failed reboot/power-off: request restoration without blocking the event loop. */
void mp_shutdown_storage_restore(struct mp_shutdown_storage *);
int mp_shutdown_storage_worker(void);
/* Last step before reboot()/RB_POWER_OFF, after every write (settings, boot cache, diagnostics):
 * remount the user volumes read-only so the exFAT games volume is marked clean and ext4 `data`
 * needs no journal replay at the next boot. A refused remount (busy) keeps sync-only behaviour.
 * Returns a mask for mp_shutdown_storage_unseal() when the reboot/power-off call fails. */
unsigned mp_shutdown_storage_seal(void);
void mp_shutdown_storage_unseal(unsigned sealed);
#endif
