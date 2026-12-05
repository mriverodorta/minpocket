/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_AUDIO_PATH_H
#define MP_AUDIO_PATH_H
#include <stdint.h>
#include "protocol.h"

/* After the last PCM close, ASoC keeps the RK817 headphone stage and the
 * external speaker amplifier powered for the link's pmdown_time (5000 ms by
 * default) with the DAC muted. The MP1 has no analog playback gain, so that
 * window is audible amplifier hiss. The audio service sets a short window
 * that keeps a quick navigation burst on a powered path; the owner chose
 * 500 ms over 1500 ms by ear (shorter hiss, more delayed first tones). */
#define MP_AUDIO_PATH_HOLD_MS 500u
/* Opening a cold path powers the headphone stage and raises the amplifier
 * enable GPIO at PCM prepare. Their analog start-up swallowed the whole first
 * 40 ms navigation tone. Listening on MP1 hardware: 100 and 125 ms of silence
 * still lost it, 175 ms and longer played it fully. 200 ms keeps a margin. */
#define MP_AUDIO_COLD_PREROLL_FRAMES (MP_AUDIO_FRAMES*20u)
/* Treat a path that is about to power down as cold. Extra silence is harmless;
 * a lost tone is not. */
#define MP_AUDIO_PATH_GUARD_MS 50u
_Static_assert(MP_AUDIO_COLD_PREROLL_FRAMES%MP_AUDIO_FRAMES==0,"Pre-roll is written in whole mixer chunks");

/* closed_at is the monotonic time of the service's last PCM close, 0 if the
 * service has not closed one yet (path state unknown, assume cold). */
static inline unsigned mp_audio_preroll_frames(uint64_t now,uint64_t closed_at)
{
 if(!closed_at||now<closed_at||now-closed_at+MP_AUDIO_PATH_GUARD_MS>=MP_AUDIO_PATH_HOLD_MS)return MP_AUDIO_COLD_PREROLL_FRAMES;
 return 0;
}
#endif
