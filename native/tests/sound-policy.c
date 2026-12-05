/* SPDX-License-Identifier: GPL-2.0-only */
#include "session/sound-policy.h"
#include "session/protocol.h"
#include "session/navigation-samples.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
 for(int jack=0;jack<=1;jack++){assert(mp_sound_speaker(MP_SOUND_AUTO,jack)==!jack);assert(mp_sound_speaker(MP_SOUND_SPEAKERS,jack));assert(!mp_sound_speaker(MP_SOUND_HEADPHONES,jack));}
 assert(mp_sound_route(1,1)==MP_SOUND_ROUTE_BOTH&&mp_sound_route(0,0)==MP_SOUND_ROUTE_SILENT&&mp_sound_route(-1,1)==MP_SOUND_ROUTE_UNKNOWN);
 for(unsigned effect=0;effect<3;effect++)for(int direct=0;direct<2;direct++)for(int muted=0;muted<2;muted++)for(int enabled=0;enabled<2;enabled++)assert(mp_sound_effect_allowed(effect,enabled,enabled,direct,muted)==(enabled&&!direct&&!muted));
 assert(mp_sound_rate_ready(MP_SOUND_NAV,1000,1045)&&!mp_sound_rate_ready(MP_SOUND_NAV,1000,1044)&&!mp_sound_rate_ready(MP_SOUND_NAV,1000,999));assert(mp_sound_rate_ready(MP_SOUND_NOTICE,1000,1300)&&!mp_sound_rate_ready(MP_SOUND_NOTICE,1000,1299));
 assert(!mp_sound_effect_allowed(MP_SOUND_NAV,0,1,0,0));assert(mp_sound_effect_allowed(MP_SOUND_NOTICE,0,1,0,0));
 int16_t samples[MP_AUDIO_SAMPLES*8];for(unsigned effect=0;effect<3;effect++){unsigned n=mp_sound_samples(effect,samples,sizeof samples/sizeof *samples);assert(n&&n<=sizeof samples/sizeof *samples&&n%MP_AUDIO_SAMPLES==0);assert(samples[0]==0&&samples[n-1]>-100&&samples[n-1]<100);int peak=0;for(unsigned i=0;i<n;i+=2){assert(samples[i]==samples[i+1]);int v=abs(samples[i]);assert(v<=5500);if(v>peak)peak=v;}assert(peak>1000);assert(!mp_sound_samples(effect,samples,2));}
 for(int volume=0;volume<=100;volume+=5){assert(mp_navigation_volume(volume)==volume);struct mp_navigation_mix mix={1,volume};assert(mp_navigation_mix_volume(&mix)==volume);for(int sample=-32768;sample<=32767;sample+=257)assert(mp_navigation_scale((int16_t)sample,volume)==sample*volume/100);}
 assert(mp_navigation_volume(-1)==100&&mp_navigation_volume(101)==100&&mp_navigation_volume(99)==100);struct mp_navigation_mix legacy={0,0};assert(mp_navigation_mix_volume(&legacy)==100);
 assert(MP_NAV_SOUND_DEFAULT==9&&MP_NAV_SOUND_COUNT==10);
 for(int id=0;id<MP_NAV_SOUND_COUNT;id++){unsigned n=mp_navigation_samples(id,samples,sizeof samples/sizeof *samples);assert(n&&n%MP_AUDIO_SAMPLES==0&&n<=5760&&samples[0]==0&&samples[n-1]==0);assert(mp_navigation_sound_name(id)[0]);for(unsigned j=0;j<n;j+=2)assert(samples[j]==samples[j+1]&&abs(samples[j])<8192);assert(!mp_navigation_samples(id,samples,n-1));}
 int16_t other[5760];unsigned n=mp_navigation_samples(MP_NAV_SOUND_DEFAULT,samples,sizeof samples/sizeof *samples);assert(mp_navigation_samples(-1,other,5760)==n);assert(!memcmp(samples,other,n*sizeof *samples));assert(mp_navigation_samples(99,other,5760)==n&&!memcmp(samples,other,n*sizeof *samples));
 assert(!mp_sound_samples(99,samples,sizeof samples/sizeof *samples));puts("Sound policy: jack routing, shared output reporting, mute/direct suppression, bounded stereo waveforms and full-block queue lengths passed.");return 0;
}
