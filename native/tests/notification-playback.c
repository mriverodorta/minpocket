/* SPDX-License-Identifier: GPL-2.0-only */
#include "session/notification-playback.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
 assert(MP_NOTIFICATION_SOUND_DEFAULT==9&&MP_NOTIFICATION_SOUND_COUNT==10);
 struct mp_notification_playback p={0};
 for(int sound=0;sound<MP_NOTIFICATION_SOUND_COUNT;sound++)for(int gain=25;gain<=100;gain+=25){
  unsigned n;const int16_t *pcm=mp_notification_pcm(sound,&n);assert(n%480==0&&n>=8640&&n<=18240&&pcm[0]==0&&pcm[n-1]==0);assert(mp_notification_sound_name(sound)[0]);
  assert(mp_notification_enqueue(&p,sound,gain)&&p.count==1&&mp_notification_remaining(&p)==n);
  for(unsigned i=0;i<n;i++)assert(mp_notification_next(&p)==mp_navigation_scale(pcm[i],gain));
  assert(!p.count&&!mp_notification_remaining(&p)&&mp_notification_next(&p)==0);
 }
 unsigned first_n,second_n;const int16_t *first=mp_notification_pcm(9,&first_n),*second=mp_notification_pcm(4,&second_n);
 assert(mp_notification_enqueue(&p,9,100)&&mp_notification_enqueue(&p,4,25));assert(!mp_notification_enqueue(&p,0,100));assert(mp_notification_remaining(&p)==first_n+second_n);
 for(unsigned i=0;i<first_n;i++)assert(mp_notification_next(&p)==first[i]);
 for(unsigned i=0;i<second_n;i++)assert(mp_notification_next(&p)==second[i]*25/100);
 assert(!p.count&&!mp_notification_enqueue(&p,9,0));assert(mp_notification_enqueue(&p,99,100));assert(mp_notification_remaining(&p)==first_n);mp_notification_clear(&p);assert(!p.count&&!p.head&&!mp_notification_remaining(&p));
 struct mp_interface_mix legacy={1,25,0,0},decoded=mp_interface_mix_decode(&legacy);assert(decoded.navigation_volume==25&&decoded.notification_tone==9&&decoded.notification_volume==100);
 struct mp_interface_mix current={2,50,4,25};decoded=mp_interface_mix_decode(&current);assert(decoded.navigation_volume==50&&decoded.notification_tone==4&&decoded.notification_volume==25);
 current=(struct mp_interface_mix){2,-1,99,99};decoded=mp_interface_mix_decode(&current);assert(decoded.navigation_volume==100&&decoded.notification_tone==9&&decoded.notification_volume==100);
 puts("Notifications: all ten full melodies, independent gain, bounded FIFO, zero gain, cancellation, Arrival fallback and mix compatibility passed.");return 0;
}
