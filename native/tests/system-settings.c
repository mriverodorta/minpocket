/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "../system-settings.h"
#include "../sdk/include/minpocket-style.h"
#include "../session/navigation-sounds.h"
#include "../session/notification-sounds.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void raw_file(const char *directory,const char *name,const void *data,size_t length)
{
 char path[512];snprintf(path,sizeof path,"%s/%s",directory,name);
 int fd=open(path,O_WRONLY|O_TRUNC|O_CREAT,0600);assert(fd>=0);
 assert(write(fd,data,length)==(ssize_t)length);assert(!close(fd));
}
int main(void)
{
 char directory[]="/tmp/minpocket-settings-test.XXXXXX";assert(mkdtemp(directory));
 char ready[512];snprintf(ready,sizeof ready,"%s/ready",directory);
 const int defaults[MP_SETTING_NATIVE_COUNT]={100,8,60,0};int value;
 assert(!mp_setting_write(directory,MP_SETTING_VOLUME,75));
 assert(!mp_setting_write(directory,MP_SETTING_BRIGHTNESS,7));
 assert(!mp_setting_write(directory,MP_SETTING_REFRESH,60));
 struct mp_settings *s=mp_settings_open(directory,ready,defaults);assert(s);
 assert(mp_settings_get(s,MP_SETTING_VOLUME,&value));
 /* Input before Data readiness wins over an older stored value. */
 mp_settings_set(s,MP_SETTING_VOLUME,20);
 assert(!mp_setting_read(directory,MP_SETTING_VOLUME,&value)&&value==75);
 int fd=open(ready,O_CREAT|O_WRONLY,0600);assert(fd>=0);close(fd);
 assert(!mp_settings_flush(s));
 assert(!mp_settings_get(s,MP_SETTING_VOLUME,&value)&&value==20);
 assert(!mp_settings_get(s,MP_SETTING_BRIGHTNESS,&value)&&value==7);
 assert(!mp_setting_read(directory,MP_SETTING_AUDIO_POLICY,&value)&&value==0);
 assert(!mp_settings_get(s,MP_SETTING_SCREEN_OFF,&value)&&value==0);
 assert(!mp_settings_get(s,MP_SETTING_DIM_BEFORE_OFF,&value)&&value==1);
 assert(!mp_settings_get(s,MP_SETTING_BATTERY_CRITICAL,&value)&&value==5);
 assert(!mp_settings_get(s,MP_SETTING_CONFIRM_B,&value)&&value==0);
 assert(!mp_settings_get(s,MP_SETTING_REPEAT_DELAY,&value)&&value==400);
 assert(!mp_settings_get(s,MP_SETTING_REPEAT_INTERVAL,&value)&&value==80);
 assert(!mp_settings_get(s,MP_SETTING_KEYBOARD_BINDINGS,&value)&&value==800667);
 mp_settings_set(s,MP_SETTING_SCREEN_OFF,120);mp_settings_set(s,MP_SETTING_DIM_BEFORE_OFF,0);
 /* Coalesced changes must retain the final value, including changes while saving. */
 for(int i=0;i<200;i++){
  mp_settings_set(s,MP_SETTING_VOLUME,(i%21)*5);
  mp_settings_set(s,MP_SETTING_BRIGHTNESS,1+i%10);
 }
 mp_settings_set(s,MP_SETTING_VOLUME,5);mp_settings_set(s,MP_SETTING_BRIGHTNESS,9);
 assert(!mp_settings_flush(s));
 assert(!mp_setting_read(directory,MP_SETTING_VOLUME,&value)&&value==5);
 assert(!mp_setting_read(directory,MP_SETTING_BRIGHTNESS,&value)&&value==9);
 assert(!mp_setting_write(directory,MP_SETTING_WIFI,0));
 assert(!mp_setting_write(directory,MP_SETTING_SSH,1));
 assert(!mp_setting_write(directory,MP_SETTING_WIFI_SLEEP,1));
 mp_settings_close(s);
 /* Long screen-off durations survive service restarts without changing other preferences. */
 const int long_timeouts[]={600,1200,1800};
 for(unsigned i=0;i<sizeof long_timeouts/sizeof long_timeouts[0];i++){
  s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));
  mp_settings_set(s,MP_SETTING_SCREEN_OFF,long_timeouts[i]);assert(!mp_settings_flush(s));mp_settings_close(s);
  s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));
  assert(!mp_settings_get(s,MP_SETTING_SCREEN_OFF,&value)&&value==long_timeouts[i]);
  assert(!mp_setting_read(directory,MP_SETTING_SCREEN_OFF,&value)&&value==long_timeouts[i]);
  assert(!mp_settings_get(s,MP_SETTING_BRIGHTNESS,&value)&&value==9);
  assert(!mp_settings_get(s,MP_SETTING_DIM_BEFORE_OFF,&value)&&value==0);
  assert(!mp_setting_read(directory,MP_SETTING_WIFI,&value)&&value==0);
  assert(!mp_setting_read(directory,MP_SETTING_SSH,&value)&&value==1);mp_settings_close(s);
 }
 assert(mp_setting_write(directory,MP_SETTING_SCREEN_OFF,601));
 assert(mp_setting_write(directory,MP_SETTING_SCREEN_OFF,1801));
 assert(!mp_setting_write(directory,MP_SETTING_SCREEN_OFF,120));
 /* Critical indication is independently durable, with no network/display changes. */
 const int thresholds[]={5,10,15,20};
 for(unsigned i=0;i<4;i++){
  s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));
  mp_settings_set(s,MP_SETTING_BATTERY_CRITICAL,thresholds[i]);assert(!mp_settings_flush(s));mp_settings_close(s);
  s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));
  assert(!mp_settings_get(s,MP_SETTING_BATTERY_CRITICAL,&value)&&value==thresholds[i]);
  assert(!mp_setting_read(directory,MP_SETTING_BATTERY_CRITICAL,&value)&&value==thresholds[i]);
  assert(!mp_settings_get(s,MP_SETTING_SCREEN_OFF,&value)&&value==120);
  assert(!mp_settings_get(s,MP_SETTING_BRIGHTNESS,&value)&&value==9);
  assert(!mp_setting_read(directory,MP_SETTING_WIFI,&value)&&value==0);mp_settings_close(s);
 }
 for(int invalid=0;invalid<=100;invalid++)if(invalid!=5&&invalid!=10&&invalid!=15&&invalid!=20)
  assert(mp_setting_write(directory,MP_SETTING_BATTERY_CRITICAL,invalid));
 /* Control defaults and both endpoint profiles survive asynchronous save/restart. */
 for(int layout=0;layout<=1;layout++){
  s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));
  mp_settings_set(s,MP_SETTING_CONFIRM_B,layout);mp_settings_set(s,MP_SETTING_REPEAT_DELAY,layout?1000:400);mp_settings_set(s,MP_SETTING_REPEAT_INTERVAL,layout?150:50);assert(!mp_settings_flush(s));mp_settings_close(s);
  s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));
  assert(!mp_settings_get(s,MP_SETTING_CONFIRM_B,&value)&&value==layout);
  assert(!mp_settings_get(s,MP_SETTING_REPEAT_DELAY,&value)&&value==(layout?1000:400));
  assert(!mp_settings_get(s,MP_SETTING_REPEAT_INTERVAL,&value)&&value==(layout?150:50));mp_settings_close(s);
 }
 for(int delay=0;delay<=1001;delay++)assert(!!mp_setting_write(directory,MP_SETTING_REPEAT_DELAY,delay)==!(delay>=400&&delay<=1000&&delay%100==0));
 for(int interval=0;interval<=151;interval++)assert(!!mp_setting_write(directory,MP_SETTING_REPEAT_INTERVAL,interval)==!(interval>=50&&interval<=150&&interval%10==0));
 assert(mp_setting_write(directory,MP_SETTING_CONFIRM_B,2));
 /* A new service instance must restore saved values instead of startup defaults. */
 s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));
 assert(!mp_settings_get(s,MP_SETTING_VOLUME,&value)&&value==5);
 assert(!mp_settings_get(s,MP_SETTING_BRIGHTNESS,&value)&&value==9);
 assert(!mp_setting_read(directory,MP_SETTING_WIFI,&value)&&value==0);
 assert(!mp_setting_read(directory,MP_SETTING_SSH,&value)&&value==1);
 assert(!mp_settings_get(s,MP_SETTING_SCREEN_OFF,&value)&&value==120);
 assert(!mp_settings_get(s,MP_SETTING_DIM_BEFORE_OFF,&value)&&value==0);
 assert(mp_setting_write(directory,MP_SETTING_SCREEN_OFF,45));
 assert(mp_setting_write(directory,MP_SETTING_DIM_BEFORE_OFF,2));
 assert(mp_setting_write(directory,MP_SETTING_VOLUME,101));
 assert(mp_setting_write(directory,MP_SETTING_REFRESH,90));
 assert(mp_setting_write(directory,MP_SETTING_WIFI,2));
 assert(mp_setting_write(directory,MP_SETTING_WIFI_SLEEP,2));
 assert(!mp_setting_read(directory,MP_SETTING_WIFI_SLEEP,&value)&&value==1);
 assert(mp_settings_get(s,MP_SETTING_WIFI_SLEEP,&value));
 assert(!mp_setting_read(directory,MP_SETTING_VOLUME,&value)&&value==5);
 mp_settings_close(s);
 raw_file(directory,"controls-confirm-b","2\n",2);
 raw_file(directory,"controls-repeat-delay-ms","450\n",4);
 raw_file(directory,"controls-repeat-interval-ms","55\n",3);
 raw_file(directory,"power-critical-percent","99\n",3);
 raw_file(directory,"audio-volume","5\0junk",6);
 assert(mp_setting_read(directory,MP_SETTING_VOLUME,&value));
 raw_file(directory,"display-brightness","not a number\n",13);
 raw_file(directory,"display-refresh-hz","120junk\n",8);
 s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));
 assert(!mp_settings_get(s,MP_SETTING_BATTERY_CRITICAL,&value)&&value==5);
 assert(!mp_settings_get(s,MP_SETTING_CONFIRM_B,&value)&&value==0);
 assert(!mp_settings_get(s,MP_SETTING_REPEAT_DELAY,&value)&&value==400);
 assert(!mp_settings_get(s,MP_SETTING_REPEAT_INTERVAL,&value)&&value==80);
 assert(!mp_settings_get(s,MP_SETTING_KEYBOARD_BINDINGS,&value)&&value==800667);
 assert(!mp_settings_get(s,MP_SETTING_VOLUME,&value)&&value==100);
 assert(!mp_settings_get(s,MP_SETTING_BRIGHTNESS,&value)&&value==8);
 assert(!mp_settings_get(s,MP_SETTING_REFRESH,&value)&&value==60);
 /* Recovering invalid native values must not reset independent network choices. */
 assert(!mp_setting_read(directory,MP_SETTING_WIFI,&value)&&value==0);
 mp_settings_close(s);
 assert(mp_setting_write(directory,MP_SETTING_KEYBOARD_BINDINGS,0));
 assert(mp_setting_write(directory,MP_SETTING_KEYBOARD_BINDINGS,823543));
 s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));
 mp_settings_set(s,MP_SETTING_KEYBOARD_BINDINGS,716637);assert(!mp_settings_flush(s));mp_settings_close(s);
 s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));assert(!mp_settings_get(s,MP_SETTING_KEYBOARD_BINDINGS,&value)&&value==716637);mp_settings_close(s);
 for(int k=MP_SETTING_SOUND_OUTPUT;k<=MP_SETTING_NOTIFICATION_SOUND;k++){int max=k==MP_SETTING_SOUND_OUTPUT?2:1;assert(mp_setting_write(directory,k,max+1));assert(!mp_setting_write(directory,k,max));}
 s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));assert(!mp_settings_get(s,MP_SETTING_SOUND_OUTPUT,&value)&&value==2);assert(!mp_settings_get(s,MP_SETTING_NAV_SOUND,&value)&&value==1);assert(!mp_settings_get(s,MP_SETTING_NOTIFICATION_SOUND,&value)&&value==1);mp_settings_close(s);
 assert(!mp_setting_read(directory,MP_SETTING_NAV_TONE,&value)&&value==MP_NAV_SOUND_DEFAULT);
 assert(mp_setting_write(directory,MP_SETTING_NAV_TONE,-1)&&mp_setting_write(directory,MP_SETTING_NAV_TONE,MP_NAV_SOUND_COUNT));
 for(int id=0;id<MP_NAV_SOUND_COUNT;id++){assert(!mp_setting_write(directory,MP_SETTING_NAV_TONE,id));s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));assert(!mp_settings_get(s,MP_SETTING_NAV_TONE,&value)&&value==id);mp_settings_close(s);}
 raw_file(directory,"sound-navigation-tone","99\n",3);s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));assert(!mp_settings_get(s,MP_SETTING_NAV_TONE,&value)&&value==MP_NAV_SOUND_DEFAULT);mp_settings_close(s);
 assert(!mp_setting_read(directory,MP_SETTING_NAV_VOLUME,&value)&&value==100);
 assert(mp_setting_write(directory,MP_SETTING_NAV_VOLUME,-1)&&mp_setting_write(directory,MP_SETTING_NAV_VOLUME,101)&&mp_setting_write(directory,MP_SETTING_NAV_VOLUME,99));
 for(int level=0;level<=100;level+=5){assert(!mp_setting_write(directory,MP_SETTING_NAV_VOLUME,level));assert(!mp_setting_read(directory,MP_SETTING_NAV_VOLUME,&value)&&value==level);}
 s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));mp_settings_set(s,MP_SETTING_NAV_VOLUME,50);assert(!mp_settings_flush(s));mp_settings_close(s);
 s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));assert(!mp_settings_get(s,MP_SETTING_NAV_VOLUME,&value)&&value==50);mp_settings_close(s);
 raw_file(directory,"sound-navigation-volume","99\n",3);s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));assert(!mp_settings_get(s,MP_SETTING_NAV_VOLUME,&value)&&value==100);mp_settings_close(s);
 assert(!mp_setting_read(directory,MP_SETTING_NOTIFICATION_TONE,&value)&&value==9);assert(!mp_setting_read(directory,MP_SETTING_NOTIFICATION_VOLUME,&value)&&value==100);
 assert(mp_setting_write(directory,MP_SETTING_NOTIFICATION_TONE,-1)&&mp_setting_write(directory,MP_SETTING_NOTIFICATION_TONE,10));assert(mp_setting_write(directory,MP_SETTING_NOTIFICATION_VOLUME,99)&&mp_setting_write(directory,MP_SETTING_NOTIFICATION_VOLUME,101));
 for(int id=0;id<10;id++){assert(!mp_setting_write(directory,MP_SETTING_NOTIFICATION_TONE,id));assert(!mp_setting_read(directory,MP_SETTING_NOTIFICATION_TONE,&value)&&value==id);}
 for(int gain=0;gain<=100;gain+=5){assert(!mp_setting_write(directory,MP_SETTING_NOTIFICATION_VOLUME,gain));assert(!mp_setting_read(directory,MP_SETTING_NOTIFICATION_VOLUME,&value)&&value==gain);}
 s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));mp_settings_set(s,MP_SETTING_NOTIFICATION_TONE,4);mp_settings_set(s,MP_SETTING_NOTIFICATION_VOLUME,50);assert(!mp_settings_flush(s));mp_settings_close(s);
 s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));assert(!mp_settings_get(s,MP_SETTING_NOTIFICATION_TONE,&value)&&value==4);assert(!mp_settings_get(s,MP_SETTING_NOTIFICATION_VOLUME,&value)&&value==50);mp_settings_close(s);
 raw_file(directory,"sound-notification-tone","99\n",3);raw_file(directory,"sound-notification-volume","99\n",3);s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));assert(!mp_settings_get(s,MP_SETTING_NOTIFICATION_TONE,&value)&&value==9);assert(!mp_settings_get(s,MP_SETTING_NOTIFICATION_VOLUME,&value)&&value==100);mp_settings_close(s);
 /* Typeface and icon choices remain independent across service restarts. */
 for(int f=0;f<6;f++)for(int i=0;i<5;i++){
  s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));
  mp_settings_set(s,MP_SETTING_TYPEFACE,f);mp_settings_set(s,MP_SETTING_ICONS,i);
  assert(!mp_settings_flush(s));mp_settings_close(s);
  s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));
  assert(!mp_settings_get(s,MP_SETTING_TYPEFACE,&value)&&value==f);
  assert(!mp_settings_get(s,MP_SETTING_ICONS,&value)&&value==i);mp_settings_close(s);
 }
 assert(mp_setting_write(directory,MP_SETTING_TYPEFACE,MP_STYLE_FONT_MAX)&&mp_setting_write(directory,MP_SETTING_ICONS,MP_STYLE_ICON_MAX));
 raw_file(directory,"appearance-typeface","99\n",3);raw_file(directory,"appearance-icons","99\n",3);
 s=mp_settings_open(directory,ready,defaults);assert(s&&!mp_settings_flush(s));
 assert(!mp_settings_get(s,MP_SETTING_TYPEFACE,&value)&&value==0);
 assert(!mp_settings_get(s,MP_SETTING_ICONS,&value)&&value==0);mp_settings_close(s);
 char path[512];snprintf(path,sizeof path,"%s/audio-volume",directory);assert(!unlink(path));
 assert(!symlink("ready",path));assert(mp_setting_read(directory,MP_SETTING_VOLUME,&value));
 assert(!unlink(path));
 for(int i=1;i<MP_SETTING_COUNT;i++){snprintf(path,sizeof path,"%s/%s",directory,mp_setting_name(i));assert(!unlink(path));}
 assert(!unlink(ready)&&!rmdir(directory));
 puts("Settings: deferred loading, input ordering, durable writes, restart restoration, validation, and independent network choices passed.");
 return 0;
}
