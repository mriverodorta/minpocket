/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SESSION_CLOCK_H
#define MP_SESSION_CLOCK_H
#include <stdint.h>
#include <time.h>
static inline uint64_t mp_session_now_ms(void)
{struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;}
#endif
