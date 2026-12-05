/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SOUND_POLICY_H
#define MP_SOUND_POLICY_H
#include <stdint.h>
#include <stddef.h>
#include "navigation-sounds.h"
#include "notification-sounds.h"
struct mp_interface_mix {uint32_t version;int32_t navigation_volume,notification_tone,notification_volume;};
struct mp_navigation_mix {uint32_t version;int32_t volume;};
static inline int mp_navigation_volume(int value){return value>=0&&value<=100&&value%5==0?value:100;}
static inline int mp_navigation_mix_volume(const struct mp_navigation_mix *mix){return (mix->version==1||mix->version==2)?mp_navigation_volume(mix->volume):100;}
static inline int16_t mp_navigation_scale(int16_t sample,int volume){return (int16_t)((int)sample*mp_navigation_volume(volume)/100);}
static inline struct mp_interface_mix mp_interface_mix_decode(const struct mp_interface_mix *mix)
{
 int current=mix->version==2,legacy=mix->version==1;
 return (struct mp_interface_mix){2,current||legacy?mp_navigation_volume(mix->navigation_volume):100,current?mp_notification_sound_id(mix->notification_tone):MP_NOTIFICATION_SOUND_DEFAULT,current?mp_navigation_volume(mix->notification_volume):100};
}
enum mp_sound_output {MP_SOUND_AUTO,MP_SOUND_SPEAKERS,MP_SOUND_HEADPHONES};
enum mp_sound_effect {MP_SOUND_NAV,MP_SOUND_NOTICE,MP_SOUND_ALERT};
enum mp_sound_route {MP_SOUND_ROUTE_UNKNOWN,MP_SOUND_ROUTE_SPEAKERS,MP_SOUND_ROUTE_HEADPHONES,MP_SOUND_ROUTE_BOTH,MP_SOUND_ROUTE_SILENT};
struct mp_audio_state {uint32_t version;int32_t output,headphones,speaker,codec_level,pcm_open,direct,volume;uint32_t accepted,discarded,frames,errors,underruns,effects;int32_t route_error;};
_Static_assert(sizeof(struct mp_audio_state)<=64,"Audio report fits the private packet header payload");
static inline int mp_sound_speaker(int output,int headphones){return output==MP_SOUND_SPEAKERS||(output==MP_SOUND_AUTO&&!headphones);}
static inline int mp_sound_route(int headphones,int speaker){return headphones<0||speaker<0?MP_SOUND_ROUTE_UNKNOWN:speaker?(headphones?MP_SOUND_ROUTE_BOTH:MP_SOUND_ROUTE_SPEAKERS):headphones?MP_SOUND_ROUTE_HEADPHONES:MP_SOUND_ROUTE_SILENT;}
static inline const char *mp_sound_route_name(int route){switch(route){case MP_SOUND_ROUTE_SPEAKERS:return "Speakers";case MP_SOUND_ROUTE_HEADPHONES:return "Headphones";case MP_SOUND_ROUTE_BOTH:return "Speakers + headphones";case MP_SOUND_ROUTE_SILENT:return "No connected output";default:return "Unavailable";}}
static inline int mp_sound_effect_allowed(unsigned effect,int nav,int notices,int direct,int muted){return effect<=MP_SOUND_ALERT&&!direct&&!muted&&(effect==MP_SOUND_NAV?nav:notices);}
static inline int mp_sound_rate_ready(unsigned effect,uint64_t previous,uint64_t now){return effect<=MP_SOUND_ALERT&&(!previous||(now>=previous&&now-previous>=(effect==MP_SOUND_NAV?45u:300u)));}
/* Stereo 48kHz, short triangle tones with click-free attack/release. */
static inline unsigned mp_sound_samples(unsigned effect,int16_t *out,unsigned capacity)
{
 unsigned frames=effect==MP_SOUND_NAV?480:effect==MP_SOUND_ALERT?2880:2400;if(effect>MP_SOUND_ALERT||capacity<frames*2)return 0;
 unsigned phase_acc=0;
 for(unsigned i=0;i<frames;i++){unsigned hz=effect==MP_SOUND_NAV?1200:effect==MP_SOUND_ALERT?660:880;if(effect!=MP_SOUND_NAV&&i>frames/2)hz=hz*3/2;phase_acc=(phase_acc+hz)%48000;int phase=(int)phase_acc;int wave=phase<24000?phase*2-24000:72000-phase*2;int gain=effect==MP_SOUND_NAV?3500:5500;if(i<96)gain=gain*(int)i/96;if(frames-i<192)gain=gain*(int)(frames-i)/192;int16_t sample=(int16_t)(wave*gain/24000);out[2*i]=out[2*i+1]=sample;}
 return frames*2;
}
#endif
