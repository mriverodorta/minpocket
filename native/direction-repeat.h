// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_DIRECTION_REPEAT_H
#define MP_DIRECTION_REPEAT_H
#include <stdint.h>
#include <limits.h>
#include "sdk/include/minpocket-controls.h"

enum { MP_DIRECTION_DELAY_MS=400, MP_DIRECTION_INTERVAL_MS=80 };
/* The owner supplies only directional key codes. Zero means no held key. */
struct mp_direction_repeat { unsigned code; uint64_t next_ms; };
static inline void mp_direction_repeat_cancel(struct mp_direction_repeat *r)
{r->code=0;r->next_ms=0;}
static inline int mp_direction_repeat_input(struct mp_direction_repeat *r,unsigned code,int value,uint64_t now)
{
 if(!value){if(r->code==code)mp_direction_repeat_cancel(r);return 0;}
 /* Ignore duplicate downs and hardware repeats; this timer owns repetition. */
 if(value!=1||!code||r->code==code)return 0;
 r->code=code;r->next_ms=now+mp_ui_controls_policy().delay_ms;return 1;
}
static inline unsigned mp_direction_repeat_wait(const struct mp_direction_repeat *r,uint64_t now)
{
 if(!r->code)return UINT_MAX;
 uint64_t wait=r->next_ms>now?r->next_ms-now:0;
 return wait>UINT_MAX?UINT_MAX:(unsigned)wait;
}
static inline unsigned mp_direction_repeat_take(struct mp_direction_repeat *r,uint64_t now)
{
 if(!r->code||now<r->next_ms)return 0;
 /* A delayed frame produces one movement, never a burst of overdue steps. */
 unsigned interval=mp_ui_controls_policy().interval_ms;
 r->next_ms+=interval;if(r->next_ms<=now)r->next_ms=now+interval;return r->code;
}
#endif
