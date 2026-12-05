/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_AUDIO_TIMING_H
#define MP_AUDIO_TIMING_H
#include <limits.h>
#include <stdint.h>

/* Socket readiness interrupts this wait immediately. Keep the existing active
 * playback cadence, but sleep until real maintenance deadlines when idle. */
static inline int mp_audio_poll_timeout(uint64_t now,uint64_t report_at,
                                       int queued,uint64_t retry_at,
                                       int pcm_open,uint64_t last_audio)
{
 uint64_t deadline=report_at;
 if(queued){
  uint64_t playback=retry_at>now?retry_at:now+5;
  if(playback<deadline)deadline=playback;
 }
 if(pcm_open){
  uint64_t close_at=last_audio+1001;
  if(close_at<deadline)deadline=close_at;
 }
 if(deadline<=now)return 0;
 uint64_t remaining=deadline-now;
 return remaining>INT_MAX?INT_MAX:(int)remaining;
}
#endif
