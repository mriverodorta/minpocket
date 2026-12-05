/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <stdio.h>
#include "session/audio-path.h"
int main(void)
{
 const unsigned cold=MP_AUDIO_COLD_PREROLL_FRAMES;
 /* 200 ms of 48 kHz silence in whole mixer chunks; MP1 hardware needed more than 125 ms. */
 assert(cold==9600u&&cold%MP_AUDIO_FRAMES==0);
 /* Unknown path state after service start or a failed open is cold. */
 assert(mp_audio_preroll_frames(5000,0)==cold);
 /* A burst reopens on the path ASoC still holds powered: no added latency. */
 assert(mp_audio_preroll_frames(10000,10000)==0);
 assert(mp_audio_preroll_frames(10300,10000)==0);
 assert(mp_audio_preroll_frames(10000+MP_AUDIO_PATH_HOLD_MS-MP_AUDIO_PATH_GUARD_MS-1,10000)==0);
 /* Near or after power-down, assume the amplifier and headphone stage restart. */
 assert(mp_audio_preroll_frames(10000+MP_AUDIO_PATH_HOLD_MS-MP_AUDIO_PATH_GUARD_MS,10000)==cold);
 assert(mp_audio_preroll_frames(10000+MP_AUDIO_PATH_HOLD_MS,10000)==cold);
 assert(mp_audio_preroll_frames(60000,10000)==cold);
 /* A clock that appears to run backwards never skips the pre-roll. */
 assert(mp_audio_preroll_frames(9000,10000)==cold);
 /* Idle-powered hiss window is far shorter than the 5000 ms ASoC default, still longer than the guard. */
 assert(MP_AUDIO_PATH_HOLD_MS==500u&&MP_AUDIO_PATH_HOLD_MS>MP_AUDIO_PATH_GUARD_MS);
 puts("Audio path: cold opens play 200 ms of silence before the first tone, warm reopens add none, the idle-powered window is 500 ms.");return 0;
}
