/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_AUDIO_POLICY_H
#define MP_AUDIO_POLICY_H
#include "protocol.h"
#include <limits.h>
static inline int mp_audio_allowed(unsigned slot,int foreground,unsigned mask,int policy)
{return policy!=MP_AUDIO_MUTED&&((int)slot==foreground||(policy==MP_AUDIO_MIX&&(mask&(1u<<slot))));}
static inline int16_t mp_audio_clip(int sample)
{return (int16_t)(sample>INT16_MAX?INT16_MAX:sample<INT16_MIN?INT16_MIN:sample);}
#endif
