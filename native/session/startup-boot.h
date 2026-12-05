/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_STARTUP_BOOT_H
#define MP_STARTUP_BOOT_H
#include "startup-cache.h"
#include <stdint.h>
#include <sys/types.h>
#ifndef MP_STARTUP_CACHE_ROOT
#define MP_STARTUP_CACHE_ROOT "/media/Data/System/Cache/Resume"
#endif
struct mp_startup_boot {
 struct mp_startup_header header;
 int started,done,error,channel,metadata,files[MP_STARTUP_FILES];
 pid_t pid;uint64_t deadline;
};
void mp_startup_boot_init(struct mp_startup_boot *);
void mp_startup_boot_tick(struct mp_startup_boot *,uint64_t);
int mp_startup_boot_matches(const struct mp_startup_boot *,const char *,const char *);
void mp_startup_boot_close(struct mp_startup_boot *);
/* Install the exact generation's sealed capsule in the existing ABI slots.
 * Returns zero or a positive errno. Appctl must still authenticate the files. */
int mp_startup_boot_load_for(const char *app,const char *release);
#endif
