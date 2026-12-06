#include "sdk/include/minpocket-theme.h"
/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "system-settings.h"
#include "battery.h"
#include "keyboard-policy.h"
#include "session/navigation-sounds.h"
#include "session/notification-sounds.h"
#include "library-paths.h"
#include "sdk/include/minpocket-controls.h"
#include "sdk/include/minpocket-appearance.h"
#include "sdk/include/minpocket-style.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static const char *const names[]={"audio-volume","display-brightness","display-refresh-hz",
                                "audio-policy","wifi-enabled","ssh-enabled","display-screen-off-seconds","display-dim-before-off","power-critical-percent","wifi-sleep-enabled","controls-confirm-b","controls-repeat-delay-ms","controls-repeat-interval-ms","keyboard-shortcuts","sound-output","sound-navigation","sound-notifications","sound-navigation-tone","sound-navigation-volume","sound-notification-tone","sound-notification-volume","appearance-animations","appearance-motion","appearance-button-hints","appearance-battery-percent","appearance-wifi-indicator","appearance-task-indicators","appearance-art-transitions","clock-mode","appearance-typeface","appearance-icons","appearance-theme","home-video-delay-seconds","home-video-audio"};
_Static_assert(MP_SETTING_COUNT<=64,"Settings mask width");
_Static_assert(sizeof names/sizeof *names==MP_SETTING_COUNT,"Setting names");
static int managed(enum mp_setting_key key)
{return (key>=0&&key<MP_SETTING_NATIVE_COUNT)||key==MP_SETTING_SCREEN_OFF||key==MP_SETTING_DIM_BEFORE_OFF||key==MP_SETTING_BATTERY_CRITICAL||key==MP_SETTING_CONFIRM_B||key==MP_SETTING_REPEAT_DELAY||key==MP_SETTING_REPEAT_INTERVAL||key==MP_SETTING_KEYBOARD_BINDINGS||key==MP_SETTING_SOUND_OUTPUT||key==MP_SETTING_NAV_SOUND||key==MP_SETTING_NOTIFICATION_SOUND||key==MP_SETTING_NAV_TONE||key==MP_SETTING_NAV_VOLUME||key==MP_SETTING_NOTIFICATION_TONE||key==MP_SETTING_NOTIFICATION_VOLUME||(key>=MP_SETTING_ANIMATIONS&&key<MP_SETTING_COUNT);}
const char *mp_setting_name(enum mp_setting_key key)
{return key>=0&&key<MP_SETTING_COUNT?names[key]:NULL;}
static int valid(enum mp_setting_key key,int value)
{
 switch(key){
 case MP_SETTING_VOLUME:return value>=0&&value<=100&&value%5==0;
 case MP_SETTING_BRIGHTNESS:return value>=1&&value<=65535;
 case MP_SETTING_REFRESH:return value==60||value==120;
 case MP_SETTING_AUDIO_POLICY:return value>=0&&value<=2;
 case MP_SETTING_WIFI:case MP_SETTING_SSH:case MP_SETTING_WIFI_SLEEP:return value==0||value==1;
 case MP_SETTING_SCREEN_OFF:return value==0||value==30||value==60||value==120||value==300||value==600||value==1200||value==1800;
 case MP_SETTING_DIM_BEFORE_OFF:return value==0||value==1;
 case MP_SETTING_BATTERY_CRITICAL:return value==mp_battery_critical_percent(value);
 case MP_SETTING_NOTIFICATION_TONE:return mp_notification_sound_valid(value);
 case MP_SETTING_NOTIFICATION_VOLUME:case MP_SETTING_NAV_VOLUME:return value>=0&&value<=100&&value%5==0;
 case MP_SETTING_NAV_TONE:return mp_navigation_sound_valid(value);
 case MP_SETTING_SOUND_OUTPUT:return value>=0&&value<=2;
 case MP_SETTING_NAV_SOUND:case MP_SETTING_NOTIFICATION_SOUND:return value==0||value==1;
 case MP_SETTING_CLOCK_MODE:return value>=0&&value<=2;
 case MP_SETTING_PREVIEW_DELAY:return value==0||value==1||value==2||value==3||value==5||value==10;
 case MP_SETTING_PREVIEW_AUDIO:return value==0||value==1;
 case MP_SETTING_THEME:return value>=0&&value<(int)MP_THEME_MAX;
 case MP_SETTING_TYPEFACE:return value>=0&&value<MP_STYLE_FONT_MAX;
 case MP_SETTING_ICONS:return value>=0&&value<MP_STYLE_ICON_MAX;
 case MP_SETTING_ANIMATIONS:case MP_SETTING_MOTION:case MP_SETTING_BUTTON_HINTS:case MP_SETTING_BATTERY_PERCENT:case MP_SETTING_WIFI_INDICATOR:case MP_SETTING_TASK_INDICATORS:case MP_SETTING_ART_TRANSITIONS:
 case MP_SETTING_CONFIRM_B:return value==0||value==1;
 case MP_SETTING_KEYBOARD_BINDINGS:return mp_keyboard_policy_valid(value);
 case MP_SETTING_REPEAT_DELAY:return value>=400&&value<=1000&&value%100==0;
 case MP_SETTING_REPEAT_INTERVAL:return value>=50&&value<=150&&value%10==0;
 default:return 0;
 }
}
int mp_setting_read(const char *directory,enum mp_setting_key key,int *value)
{
 const char *name=mp_setting_name(key);if(!name||!value){errno=EINVAL;return -1;}
 int parent=open(directory,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(parent<0)return -1;
 int fd=openat(parent,name,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);close(parent);if(fd<0)return -1;
 char text[32];struct stat st;ssize_t n=read(fd,text,sizeof text-1);int regular=!fstat(fd,&st)&&S_ISREG(st.st_mode);close(fd);
 if(!regular||n<=0||n>16||st.st_size!=n){errno=EINVAL;return -1;}text[n]=0;
 errno=0;char *end;long number=strtol(text,&end,10);
 if(end==text||errno||number<0||number>INT_MAX||
    !((end==text+n)||(end==text+n-1&&*end=='\n'))||!valid(key,(int)number)){errno=EINVAL;return -1;}
 *value=(int)number;return 0;
}
int mp_setting_write(const char *directory,enum mp_setting_key key,int value)
{
 const char *name=mp_setting_name(key);if(!name||!valid(key,value)){errno=EINVAL;return -1;}
 int parent=open(directory,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(parent<0)return -1;
 static atomic_uint sequence;
 char temporary[100];int fd=-1;
 for(unsigned attempt=0;attempt<64;attempt++){
  snprintf(temporary,sizeof temporary,".%s.%ld.%u",name,(long)getpid(),atomic_fetch_add(&sequence,1));
  fd=openat(parent,temporary,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
  if(fd>=0||errno!=EEXIST)break;
 }
 if(fd<0){close(parent);return -1;}
 char text[32];int length=snprintf(text,sizeof text,"%d\n",value);
 int rc=write(fd,text,(size_t)length)==length&&!fsync(fd)?0:-1;
 int saved=errno;if(close(fd)&&!rc){rc=-1;saved=errno;}
 if(!rc&&renameat(parent,temporary,parent,name)){rc=-1;saved=errno;}
 if(!rc&&fsync(parent)){rc=-1;saved=errno;}
 if(rc)unlinkat(parent,temporary,0);
 close(parent);errno=saved;return rc;
}

struct mp_settings {
 pthread_mutex_t mutex;pthread_cond_t changed;pthread_t worker;
 char directory[PATH_MAX],ready_path[PATH_MAX];
 int value[MP_SETTING_COUNT],loaded,stop;
 uint64_t pending;unsigned generation[MP_SETTING_COUNT];
 unsigned long long due;
};
static unsigned long long milliseconds(void)
{struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (unsigned long long)t.tv_sec*1000+t.tv_nsec/1000000;}
/* Timed waits run on CLOCK_MONOTONIC (the condition variable is created with it): a wall clock set back or forward,
 * as when the MP1 RTC time is corrected, must neither stall the worker nor cut a flush short. */
static struct timespec deadline(unsigned ms)
{
 struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);t.tv_sec+=ms/1000;t.tv_nsec+=(long)(ms%1000)*1000000;
 if(t.tv_nsec>=1000000000){t.tv_sec++;t.tv_nsec-=1000000000;}return t;
}
static void *settings_worker(void *context)
{
 struct mp_settings *s=context;pthread_mutex_lock(&s->mutex);
 while(!s->stop){
  if(!s->loaded){
   pthread_mutex_unlock(&s->mutex);
   int available=!s->ready_path[0]||!access(s->ready_path,F_OK),values[MP_SETTING_COUNT],found[MP_SETTING_COUNT]={0};
   if(available){
    int dir=open(s->directory,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(dir<0)available=0;else close(dir);
   }
   if(available)for(int i=0;i<MP_SETTING_COUNT;i++)if(managed(i))found[i]=!mp_setting_read(s->directory,i,&values[i]);
   pthread_mutex_lock(&s->mutex);
   if(!available){struct timespec until=deadline(100);pthread_cond_timedwait(&s->changed,&s->mutex,&until);continue;}
   for(unsigned i=0;i<MP_SETTING_COUNT;i++){
    if(!managed(i))continue;
    if(s->pending&((uint64_t)1<<i))continue;
    if(found[i])s->value[i]=values[i];else s->pending|=(uint64_t)1<<i;
   }
   s->loaded=1;pthread_cond_broadcast(&s->changed);
   if(!strcmp(s->directory,MP_DATA_ROOT MP_DATA_SETTINGS))s->pending|=((uint64_t)1<<MP_SETTING_THEME)|((uint64_t)1<<MP_SETTING_TYPEFACE)|((uint64_t)1<<MP_SETTING_ICONS)|((uint64_t)1<<MP_SETTING_ANIMATIONS)|((uint64_t)1<<MP_SETTING_MOTION)|((uint64_t)1<<MP_SETTING_BUTTON_HINTS)|((uint64_t)1<<MP_SETTING_KEYBOARD_BINDINGS)|((uint64_t)1<<MP_SETTING_CONFIRM_B)|((uint64_t)1<<MP_SETTING_REPEAT_DELAY)|((uint64_t)1<<MP_SETTING_REPEAT_INTERVAL);
  }
  if(!s->pending){pthread_cond_wait(&s->changed,&s->mutex);continue;}
  unsigned long long now=milliseconds();
  if(s->due>now){struct timespec until=deadline((unsigned)(s->due-now));pthread_cond_timedwait(&s->changed,&s->mutex,&until);continue;}
  int values[MP_SETTING_COUNT];unsigned generation[MP_SETTING_COUNT];uint64_t mask=s->pending;
  memcpy(values,s->value,sizeof values);memcpy(generation,s->generation,sizeof generation);
  pthread_mutex_unlock(&s->mutex);uint64_t saved=0;
  for(unsigned i=0;i<MP_SETTING_COUNT;i++)if((mask&((uint64_t)1<<i))&&!mp_setting_write(s->directory,i,values[i]))saved|=(uint64_t)1<<i;
  uint64_t controls=((uint64_t)1<<MP_SETTING_CONFIRM_B)|((uint64_t)1<<MP_SETTING_REPEAT_DELAY)|((uint64_t)1<<MP_SETTING_REPEAT_INTERVAL);
  if((saved&controls)&&!strcmp(s->directory,MP_DATA_ROOT MP_DATA_SETTINGS)){
   char path[]=MP_UI_CONTROLS_PATH ".XXXXXXXX",text[64];int fd=mkstemp(path);
   int length=snprintf(text,sizeof text,"1 %d %d %d\n",values[MP_SETTING_CONFIRM_B],values[MP_SETTING_REPEAT_DELAY],values[MP_SETTING_REPEAT_INTERVAL]);
   int ok=fd>=0&&fchmod(fd,0644)==0&&write(fd,text,(size_t)length)==length;
   if(fd>=0&&close(fd))ok=0;
   if(ok)ok=!rename(path,MP_UI_CONTROLS_PATH);
   if(!ok){unlink(path);saved&=~controls;}
  }
  if((saved&((uint64_t)1<<MP_SETTING_KEYBOARD_BINDINGS))&&!strcmp(s->directory,MP_DATA_ROOT MP_DATA_SETTINGS)){
   char path[]="/run/minpocket-keyboard-settings.XXXXXXXX",text[64];int fd=mkstemp(path);
   int length=snprintf(text,sizeof text,"1 %d\n",values[MP_SETTING_KEYBOARD_BINDINGS]);
   int ok=fd>=0&&fchmod(fd,0644)==0&&write(fd,text,(size_t)length)==length;
   if(fd>=0&&close(fd))ok=0;
   if(ok)ok=!rename(path,"/run/minpocket-keyboard-settings");
   if(!ok){unlink(path);saved&=~((uint64_t)1<<MP_SETTING_KEYBOARD_BINDINGS);}
  }
  uint64_t appearance=((uint64_t)1<<MP_SETTING_ANIMATIONS)|((uint64_t)1<<MP_SETTING_MOTION)|((uint64_t)1<<MP_SETTING_BUTTON_HINTS);
  if((saved&appearance)&&!strcmp(s->directory,MP_DATA_ROOT MP_DATA_SETTINGS)){
   char path[]=MP_UI_APPEARANCE_PATH ".XXXXXXXX",text[64];int fd=mkstemp(path);
   int length=snprintf(text,sizeof text,"1 %d %d %d\n",values[MP_SETTING_ANIMATIONS],values[MP_SETTING_MOTION],values[MP_SETTING_BUTTON_HINTS]);
   int ok=fd>=0&&fchmod(fd,0644)==0&&write(fd,text,(size_t)length)==length;
   if(fd>=0&&close(fd))ok=0;
   if(ok)ok=!rename(path,MP_UI_APPEARANCE_PATH);
   if(!ok){unlink(path);saved&=~appearance;}
  }
  if((saved&((uint64_t)1<<MP_SETTING_THEME))&&!strcmp(s->directory,MP_DATA_ROOT MP_DATA_SETTINGS)){
   char path[]=MP_THEME_POLICY_PATH ".XXXXXXXX",text[64];int fd=mkstemp(path);int length=snprintf(text,sizeof text,"1 %d\n",values[MP_SETTING_THEME]);
   int ok=fd>=0&&fchmod(fd,0644)==0&&write(fd,text,(size_t)length)==length;if(fd>=0&&close(fd))ok=0;if(ok)ok=!rename(path,MP_THEME_POLICY_PATH);if(!ok){unlink(path);saved&=~((uint64_t)1<<MP_SETTING_THEME);}
  }
  uint64_t style=((uint64_t)1<<MP_SETTING_TYPEFACE)|((uint64_t)1<<MP_SETTING_ICONS);
  if((saved&style)&&!strcmp(s->directory,MP_DATA_ROOT MP_DATA_SETTINGS)){
   char path[]=MP_STYLE_PATH ".XXXXXXXX",text[64];int fd=mkstemp(path);
   int length=snprintf(text,sizeof text,"1 %d %d\n",values[MP_SETTING_TYPEFACE],values[MP_SETTING_ICONS]);
   int ok=fd>=0&&fchmod(fd,0644)==0&&write(fd,text,(size_t)length)==length;
   if(fd>=0&&close(fd))ok=0;
   if(ok)ok=!rename(path,MP_STYLE_PATH);
   if(!ok){unlink(path);saved&=~style;}
  }
  pthread_mutex_lock(&s->mutex);
  for(unsigned i=0;i<MP_SETTING_COUNT;i++)if((saved&((uint64_t)1<<i))&&generation[i]==s->generation[i])s->pending&=~((uint64_t)1<<i);
  if(saved!=mask)s->due=milliseconds()+500;
  pthread_cond_broadcast(&s->changed);
 }
 pthread_mutex_unlock(&s->mutex);return NULL;
}
struct mp_settings *mp_settings_open(const char *directory,const char *ready_path,const int defaults[MP_SETTING_NATIVE_COUNT])
{
 if(!directory||strlen(directory)>=PATH_MAX||(ready_path&&strlen(ready_path)>=PATH_MAX))return NULL;
 for(int i=0;i<MP_SETTING_NATIVE_COUNT;i++)if(!valid(i,defaults[i]))return NULL;
 struct mp_settings *s=calloc(1,sizeof *s);if(!s)return NULL;
 strcpy(s->directory,directory);if(ready_path)strcpy(s->ready_path,ready_path);memcpy(s->value,defaults,MP_SETTING_NATIVE_COUNT*sizeof *defaults);
 s->value[MP_SETTING_NAV_TONE]=MP_NAV_SOUND_DEFAULT;s->value[MP_SETTING_NAV_VOLUME]=100;s->value[MP_SETTING_NOTIFICATION_TONE]=MP_NOTIFICATION_SOUND_DEFAULT;s->value[MP_SETTING_NOTIFICATION_VOLUME]=100;
 s->value[MP_SETTING_ANIMATIONS]=s->value[MP_SETTING_BUTTON_HINTS]=s->value[MP_SETTING_BATTERY_PERCENT]=s->value[MP_SETTING_WIFI_INDICATOR]=s->value[MP_SETTING_TASK_INDICATORS]=1;s->value[MP_SETTING_CLOCK_MODE]=2;
 s->value[MP_SETTING_SCREEN_OFF]=0;s->value[MP_SETTING_DIM_BEFORE_OFF]=1;s->value[MP_SETTING_BATTERY_CRITICAL]=5;
 s->value[MP_SETTING_KEYBOARD_BINDINGS]=MP_KEYBOARD_POLICY_DEFAULT;
 s->value[MP_SETTING_REPEAT_DELAY]=400;s->value[MP_SETTING_REPEAT_INTERVAL]=80;
 s->value[MP_SETTING_PREVIEW_DELAY]=3;s->value[MP_SETTING_PREVIEW_AUDIO]=0;
 if(pthread_mutex_init(&s->mutex,NULL)){free(s);return NULL;}
 pthread_condattr_t monotonic;int cond_error=pthread_condattr_init(&monotonic);
 if(!cond_error)cond_error=pthread_condattr_setclock(&monotonic,CLOCK_MONOTONIC);
 if(!cond_error){cond_error=pthread_cond_init(&s->changed,&monotonic);pthread_condattr_destroy(&monotonic);}
 if(cond_error){pthread_mutex_destroy(&s->mutex);free(s);return NULL;}
 pthread_attr_t attributes;pthread_attr_init(&attributes);pthread_attr_setstacksize(&attributes,128*1024);
 int rc=pthread_create(&s->worker,&attributes,settings_worker,s);pthread_attr_destroy(&attributes);
 if(rc){pthread_cond_destroy(&s->changed);pthread_mutex_destroy(&s->mutex);free(s);return NULL;}return s;
}
int mp_settings_get(struct mp_settings *s,enum mp_setting_key key,int *value)
{
 if(!s||!value||!managed(key))return -1;
 pthread_mutex_lock(&s->mutex);int ready=s->loaded;if(ready)*value=s->value[key];pthread_mutex_unlock(&s->mutex);return ready?0:-1;
}
void mp_settings_set(struct mp_settings *s,enum mp_setting_key key,int value)
{
 if(!s||!managed(key)||!valid(key,value))return;
 pthread_mutex_lock(&s->mutex);
 if(!s->loaded||s->value[key]!=value){s->value[key]=value;s->generation[key]++;s->pending|=(uint64_t)1<<key;s->due=milliseconds()+200;pthread_cond_signal(&s->changed);}
 pthread_mutex_unlock(&s->mutex);
}
int mp_settings_flush(struct mp_settings *s)
{
 if(!s)return 0;
 struct timespec until=deadline(3000);pthread_mutex_lock(&s->mutex);s->due=0;pthread_cond_signal(&s->changed);int error=0;
 while((!s->loaded||s->pending)&&!error)error=pthread_cond_timedwait(&s->changed,&s->mutex,&until);
 pthread_mutex_unlock(&s->mutex);return error?-1:0;
}
void mp_settings_request_flush(struct mp_settings *s)
{if(s){pthread_mutex_lock(&s->mutex);s->due=0;pthread_cond_signal(&s->changed);pthread_mutex_unlock(&s->mutex);}}
int mp_settings_pending(struct mp_settings *s)
{if(!s)return 0;pthread_mutex_lock(&s->mutex);int pending=!s->loaded||s->pending;pthread_mutex_unlock(&s->mutex);return pending;}
void mp_settings_close(struct mp_settings *s)
{
 if(!s)return;
 (void)mp_settings_flush(s);pthread_mutex_lock(&s->mutex);s->stop=1;pthread_cond_signal(&s->changed);pthread_mutex_unlock(&s->mutex);
 pthread_join(s->worker,NULL);pthread_cond_destroy(&s->changed);pthread_mutex_destroy(&s->mutex);free(s);
}
#ifdef MP_SETTINGS_TOOL
#include "library-paths.h"
int main(int argc,char **argv)
{
 if(argc!=4)return 2;enum mp_setting_key key=MP_SETTING_COUNT;
 for(int i=0;i<MP_SETTING_COUNT;i++)if(!strcmp(argv[2],names[i]))key=i;
 char *end;errno=0;long number=strtol(argv[3],&end,10);
 if(key==MP_SETTING_COUNT||!*argv[3]||*end||errno||number<0||number>INT_MAX||!valid(key,(int)number))return 2;
 const char *directory=MP_DATA_ROOT MP_DATA_SETTINGS;
 if(!strcmp(argv[1],"get")){int value=(int)number;(void)mp_setting_read(directory,key,&value);printf("%d\n",value);return 0;}
 if(strcmp(argv[1],"set")||geteuid())return 2;
 return mp_setting_write(directory,key,(int)number)?1:0;
}
#endif
