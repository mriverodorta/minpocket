/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SESSION_STARTUP_CACHE_H
#define MP_SESSION_STARTUP_CACHE_H
#include "../sdk/include/minpocket-startup-cache.h"
/* Zero or a positive errno. No executable data runs in this component. */
int mp_startup_header_valid(const struct mp_startup_header *);
int mp_startup_decode(int input,struct mp_startup_header *,int output[MP_STARTUP_FILES]);
int mp_startup_seal_metadata(const struct mp_startup_header *);
#endif
