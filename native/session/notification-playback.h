/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_NOTIFICATION_PLAYBACK_H
#define MP_NOTIFICATION_PLAYBACK_H
#include "sound-policy.h"
#include "notification-samples.h"
#include <string.h>
#define MP_NOTIFICATION_VOICES 2
struct mp_notification_voice {const int16_t *pcm;unsigned frames,position;int volume;};
struct mp_notification_playback {struct mp_notification_voice voices[MP_NOTIFICATION_VOICES];unsigned head,count;};
static inline void mp_notification_clear(struct mp_notification_playback *p){memset(p,0,sizeof *p);}
static inline int mp_notification_enqueue(struct mp_notification_playback *p,int sound,int volume)
{
 volume=mp_navigation_volume(volume);if(!volume||p->count==MP_NOTIFICATION_VOICES)return 0;
 struct mp_notification_voice *v=&p->voices[(p->head+p->count)%MP_NOTIFICATION_VOICES];
 v->pcm=mp_notification_pcm(sound,&v->frames);v->position=0;v->volume=volume;p->count++;return 1;
}
/* Produce one mono frame; the mixer uses it for both output channels. */
static inline int16_t mp_notification_next(struct mp_notification_playback *p)
{
 if(!p->count)return 0;struct mp_notification_voice *v=&p->voices[p->head];
 int16_t sample=mp_navigation_scale(v->pcm[v->position++],v->volume);
 if(v->position==v->frames){p->head=(p->head+1)%MP_NOTIFICATION_VOICES;p->count--;}
 return sample;
}
static inline unsigned mp_notification_remaining(const struct mp_notification_playback *p)
{
 unsigned n=0;for(unsigned i=0;i<p->count;i++){const struct mp_notification_voice *v=&p->voices[(p->head+i)%MP_NOTIFICATION_VOICES];n+=v->frames-v->position;}return n;
}
#endif
