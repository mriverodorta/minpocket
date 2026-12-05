// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_DISPLAY_IDLE_H
#define MP_DISPLAY_IDLE_H
#include <stdint.h>
#include <string.h>
#include <limits.h>
enum mp_display_idle_phase { MP_DISPLAY_AWAKE,MP_DISPLAY_DIM,MP_DISPLAY_OFF };
enum { MP_DISPLAY_IDLE_KEYS=768 };
struct mp_display_idle {
 uint64_t last_ms;unsigned timeout_seconds;int dim,configured;
 enum mp_display_idle_phase phase;
 uint64_t keys[MP_DISPLAY_IDLE_KEYS/64];unsigned held;int wake_barrier;
};
static inline void mp_display_idle_activity(struct mp_display_idle *s,uint64_t now)
{s->last_ms=now;s->phase=MP_DISPLAY_AWAKE;}
static inline void mp_display_idle_lost(struct mp_display_idle *s,uint64_t now)
{memset(s->keys,0,sizeof s->keys);s->held=0;s->wake_barrier=0;mp_display_idle_activity(s,now);}
/* Observe all physical keys. Only a screen-waking press/chord is consumed. */
static inline int mp_display_idle_input(struct mp_display_idle *s,unsigned code,int value,uint64_t now)
{
 if(value<0||value>2||code>=MP_DISPLAY_IDLE_KEYS)return 0;
 int consume=s->wake_barrier||(s->phase==MP_DISPLAY_OFF&&value>0);
 if(consume)s->wake_barrier=1;
 uint64_t bit=UINT64_C(1)<<(code%64),*word=&s->keys[code/64];
 if(value>0&&!(*word&bit)){*word|=bit;s->held++;}
 if(!value&&(*word&bit)){*word&=~bit;if(s->held)s->held--;}
 mp_display_idle_activity(s,now);
 if(!s->held)s->wake_barrier=0;
 return consume;
}
static inline int mp_display_idle_tick(struct mp_display_idle *s,uint64_t now,unsigned seconds,int dim,int inhibited)
{
 enum mp_display_idle_phase previous=s->phase;
 if(!s->configured||s->timeout_seconds!=seconds||s->dim!=!!dim||now<s->last_ms){s->configured=1;s->timeout_seconds=seconds;s->dim=!!dim;mp_display_idle_activity(s,now);}
 if(!seconds||inhibited||s->held)mp_display_idle_activity(s,now);
 else{
  uint64_t elapsed=now-s->last_ms,off=(uint64_t)seconds*1000;
  s->phase=elapsed>=off?MP_DISPLAY_OFF:dim&&off>10000&&elapsed>=off-10000?MP_DISPLAY_DIM:MP_DISPLAY_AWAKE;
 }
 return previous!=s->phase;
}
static inline int mp_display_idle_level(const struct mp_display_idle *s,int preferred)
{return s->phase==MP_DISPLAY_OFF?0:s->phase==MP_DISPLAY_DIM?(preferred/4>0?preferred/4:1):preferred;}
static inline unsigned mp_display_idle_wait(const struct mp_display_idle *s,uint64_t now)
{
 if(!s->configured||!s->timeout_seconds||s->held||s->phase==MP_DISPLAY_OFF)return UINT_MAX;
 uint64_t delay=(uint64_t)s->timeout_seconds*1000;
 if(s->phase==MP_DISPLAY_AWAKE&&s->dim&&delay>10000)delay-=10000;
 uint64_t due=s->last_ms+delay;if(now>=due)return 0;
 return due-now>UINT_MAX?UINT_MAX:(unsigned)(due-now);
}
#endif
