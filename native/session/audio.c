/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "protocol.h"
#include "audio-policy.h"
#include "audio-timing.h"
#include "audio-pcm.h"
#include "audio-path.h"
#include "sound-policy.h"
#include "navigation-samples.h"
#include "notification-playback.h"
#include <tinyalsa/asoundlib.h>
#include <errno.h>
#include <fcntl.h>
#include <sound/asound.h>
#include <sys/ioctl.h>
#include <dirent.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#define RING (MP_AUDIO_SAMPLES*8)
struct stream {int16_t samples[RING];unsigned read,count;};
/* Home preview sound arrives paced by the decoder's clock; a deeper ring and a short pre-fill absorb the launcher's
 * scheduling jitter. It starts (and restarts after running dry) only with HOME_START samples queued. */
#define HOME_RING (MP_AUDIO_SAMPLES*32)
#define HOME_START (MP_AUDIO_SAMPLES*4)
struct home_stream {int16_t samples[HOME_RING];unsigned read,count;int playing;};
static uint64_t now_ms(void)
{struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;}
struct output_route {
 struct mixer *mixer;
 int events,plugged,speaker,level,error;
};

static void open_output(struct output_route *route)
{
 if(!route->mixer)route->mixer=mixer_open(0);
 if(route->events>=0)return;
 int fd=open("/dev/snd/controlC0",O_RDONLY|O_NONBLOCK|O_CLOEXEC);
 int subscribe=1;
 if(fd>=0){
  if(!ioctl(fd,SNDRV_CTL_IOCTL_SUBSCRIBE_EVENTS,&subscribe))route->events=fd;
  else close(fd);
 }
}

static void update_output(struct output_route *route,int direct,int volume,int mode)
{
 route->error=0;if(!route->mixer){route->error=1;return;}
 struct mixer_ctl *jack=mixer_get_ctl_by_name(route->mixer,"Headphones Jack");
 struct mixer_ctl *output=mixer_get_ctl_by_name(route->mixer,"Playback Mux");
 struct mixer_ctl *speaker=mixer_get_ctl_by_name(route->mixer,"Internal Speakers Switch");
 struct mixer_ctl *gain=mixer_get_ctl_by_name(route->mixer,"Master Playback Volume");
 int plugged=jack?mixer_ctl_get_value(jack,0):-1;
 if(plugged>=0&&output){
  int selected=mixer_ctl_get_value(output,0);
  const char *current=selected>=0?mixer_ctl_get_enum_string(output,(unsigned)selected):NULL;
  const char *choice=speaker||plugged?"HP":"SPK";
  int want_speaker=mp_sound_speaker(mode,plugged);
  if(speaker&&!want_speaker&&mixer_ctl_get_value(speaker,0)==1)if(mixer_ctl_set_value(speaker,0,0))route->error=1;
  if(current&&strcmp(current,choice))if(mixer_ctl_set_enum_by_string(output,choice))route->error=1;
  if(speaker&&want_speaker&&mixer_ctl_get_value(speaker,0)==0)if(mixer_ctl_set_value(speaker,0,1))route->error=1;
  route->plugged=plugged;
  route->speaker=speaker?mixer_ctl_get_value(speaker,0):!plugged;
  if(speaker&&route->speaker!=want_speaker)route->error=1;
 }
 if(gain){
  /* Reserve codec headroom for direct playback. RK817 gain steps are 0.375 dB. */
  static const unsigned direct_gain[21]={0,153,169,178,185,190,194,198,201,204,206,
                                     208,210,212,214,215,217,218,220,221,222};
  int level=direct?(int)direct_gain[volume/5]:255;
  for(unsigned channel=0;channel<2;channel++)
   if(mixer_ctl_get_value(gain,channel)!=level)mixer_ctl_set_value(gain,channel,level);
  route->level=mixer_ctl_get_value(gain,0);
 }
}
/* The service owns how long ASoC keeps the codec and speaker amplifier powered
 * after a close. The card may register after this service starts, so callers
 * retry until a link accepts the value. */
static int set_path_hold(unsigned ms)
{
 DIR *dir=opendir("/sys/class/sound/card0/device");if(!dir)return 0;
 char value[16];int length=snprintf(value,sizeof value,"%u",ms),set=0;struct dirent *entry;
 while((entry=readdir(dir))){
  if(entry->d_name[0]=='.')continue;
  char path[PATH_MAX];if(snprintf(path,sizeof path,"/sys/class/sound/card0/device/%s/pmdown_time",entry->d_name)>=(int)sizeof path)continue;
  int fd=open(path,O_WRONLY|O_CLOEXEC);if(fd<0)continue;
  if(write(fd,value,(size_t)length)==length)set=1;close(fd);
 }
 closedir(dir);return set;
}
static void close_pcm(struct pcm **pcm,uint64_t *closed_at)
{pcm_close(*pcm);*pcm=NULL;*closed_at=now_ms();}
static int drain_ui_pcm(struct pcm *pcm)
{
 int fd=pcm_get_file_descriptor(pcm),flags=fcntl(fd,F_GETFL);if(flags<0||fcntl(fd,F_SETFL,flags|O_NONBLOCK)<0)return -1;
 int result=ioctl(fd,SNDRV_PCM_IOCTL_DRAIN);if(!result)return 0;if(errno!=EAGAIN&&errno!=EINTR)return -1;
 uint64_t deadline=now_ms()+100;
 do{struct snd_pcm_status status={0};if(ioctl(fd,SNDRV_PCM_IOCTL_STATUS,&status)<0)return -1;if(status.state==SNDRV_PCM_STATE_SETUP)return 0;if(status.state!=SNDRV_PCM_STATE_DRAINING&&status.state!=SNDRV_PCM_STATE_RUNNING)return -1;struct timespec delay={0,2000000};nanosleep(&delay,NULL);}while(now_ms()<deadline);
 return -1;
}
int main(void)
{
 if(syscall(SYS_close_range,4u,~0u,0)&&errno==ENOSYS)for(int i=4;i<1024;i++)close(i);
 struct stream streams[MP_SESSION_MAX]={0};static struct home_stream home;struct pcm *pcm=NULL;struct mp_notification_playback notifications={0};
 struct output_route route={.events=-1,.plugged=-1,.speaker=-1,.level=-1};
 int mode=MP_SOUND_AUTO,nav=0,tone=MP_NAV_SOUND_DEFAULT,nav_volume=100,notices=0,notification_tone=MP_NOTIFICATION_SOUND_DEFAULT,notification_volume=100;unsigned effects=0,underruns=0,previews=0;uint64_t last_effect[3]={0},last_preview[3]={0};int preview_effect=-1,preview_sound=-1;
 int ui_only=0,direct=0,foreground=0,policy=MP_AUDIO_EXCLUSIVE,volume=100;unsigned background=0,accepted=0,discarded=0,written=0,errors=0;
 uint64_t report_at=0,retry_at=0,last_audio=0,closed_at=0;unsigned preroll=0,prerolls=0;int path_hold=0;
 for(;;){
  struct pollfd channels[]={{3,POLLIN,0},{route.events,POLLIN,0}};int active=notifications.count>0;for(unsigned i=0;i<MP_SESSION_MAX;i++)if(streams[i].count>=MP_AUDIO_SAMPLES)active=1;if(home.count>=HOME_START||(home.playing&&home.count))active=1;
  int timeout=mp_audio_poll_timeout(now_ms(),report_at,active,retry_at,pcm!=NULL,last_audio);
  int rc=poll(channels,2,timeout);if(rc<0&&errno!=EINTR)return 1;
  if(channels[0].revents&(POLLHUP|POLLERR))break;
  int output_changed=0;
  if(channels[1].revents&POLLIN){
   struct snd_ctl_event event;
   for(unsigned i=0;i<32&&read(route.events,&event,sizeof event)==sizeof event;i++)
    if(event.type==SNDRV_CTL_EVENT_ELEM&&(!strcmp((const char *)event.data.elem.id.name,"Headphones Jack")||
       !strcmp((const char *)event.data.elem.id.name,"Internal Speakers Switch")))output_changed=1;
  }
  if(channels[1].revents&(POLLHUP|POLLERR)){close(route.events);route.events=-1;}
  for(unsigned turn=0;turn<64;turn++){
   struct mp_packet p;ssize_t n=recv(3,&p,sizeof p,MSG_DONTWAIT|MSG_TRUNC);if(n<0)break;if(!n)goto done;
   if(n<(ssize_t)MP_PACKET_HEADER||n>(ssize_t)sizeof p||p.magic!=MP_SESSION_MAGIC||p.version!=MP_SESSION_VERSION)continue;
   if(p.type==MP_AUDIO_POLICY){
    foreground=p.a;policy=p.b;background=(unsigned)p.c;direct=p.serial!=0;output_changed=1;
    /* Discard old samples on every ownership/policy transition. */
    memset(streams,0,sizeof streams);home.count=0;home.playing=0;mp_notification_clear(&notifications);
    if(pcm)close_pcm(&pcm,&closed_at);
   }else if(p.type==MP_AUDIO_SETTINGS&&n==(ssize_t)MP_PACKET_HEADER){
    if(p.a>=MP_SOUND_AUTO&&p.a<=MP_SOUND_HEADPHONES){mode=p.a;nav=p.b==1;notices=p.c==1;tone=mp_navigation_sound_id((int)p.serial);struct mp_interface_mix raw;memcpy(&raw,p.text,sizeof raw);struct mp_interface_mix mix=mp_interface_mix_decode(&raw);nav_volume=mix.navigation_volume;notification_tone=mix.notification_tone;notification_volume=mix.notification_volume;if((!notices||!notification_volume)&&notifications.count){mp_notification_clear(&notifications);if(pcm&&ui_only&&!streams[0].count){close_pcm(&pcm,&closed_at);ui_only=0;}}output_changed=1;}
   }else if((p.type==MP_AUDIO_EFFECT||p.type==MP_AUDIO_PREVIEW)&&n==(ssize_t)MP_PACKET_HEADER){
    unsigned effect=(unsigned)p.a;uint64_t now=now_ms();int audition=p.type==MP_AUDIO_PREVIEW;
    if(audition&&((effect!=MP_SOUND_NAV&&effect!=MP_SOUND_NOTICE)||(effect==MP_SOUND_NAV?!mp_navigation_sound_valid(p.b):!mp_notification_sound_valid(p.b))))continue;
    int selected=audition?p.b:effect==MP_SOUND_NAV?tone:notification_tone;
    int gain=effect==MP_SOUND_NAV?nav_volume:notification_volume;
    if(gain>0&&mp_sound_effect_allowed(effect,nav,notices,direct,policy==MP_AUDIO_MUTED)&&mp_sound_rate_ready(effect,audition?last_preview[effect]:last_effect[effect],now)){
     int queued=0;
     if(effect==MP_SOUND_NAV){
      struct stream *s=&streams[0];int16_t samples[RING];unsigned count=mp_navigation_samples(selected,samples,RING);
      if(count&&s->count+count<=RING){for(unsigned j=0;j<count;j++)s->samples[(s->read+s->count+j)%RING]=mp_navigation_scale(samples[j],nav_volume);s->count+=count;queued=1;}
     }else queued=mp_notification_enqueue(&notifications,selected,notification_volume);
     if(queued){last_audio=now;if(audition){last_preview[effect]=now;previews++;preview_effect=(int)effect;preview_sound=selected;}else last_effect[effect]=now;effects++;}
    }
   }else if(p.type==MP_AUDIO_VOLUME&&n==(ssize_t)MP_PACKET_HEADER){
    if(p.a>=0&&p.a<=100){volume=p.a;output_changed=1;}
   }else if(p.type==MP_AUDIO_HOME_PCM&&n==(ssize_t)MP_PACKET_HEADER&&p.a==1){
    home.count=0;home.playing=0;
   }else if(p.type==MP_AUDIO_HOME_PCM&&n==(ssize_t)sizeof p){
    if(direct||policy==MP_AUDIO_MUTED||home.count+MP_AUDIO_SAMPLES>HOME_RING){++discarded;continue;}
    for(unsigned i=0;i<MP_AUDIO_SAMPLES;i++)home.samples[(home.read+home.count+i)%HOME_RING]=p.audio[i];
    home.count+=MP_AUDIO_SAMPLES;++accepted;last_audio=now_ms();
   }else if(p.type==MP_APP_PCM&&n==(ssize_t)sizeof p&&p.a>0&&p.a<MP_SESSION_MAX){
    ui_only=0;unsigned slot=(unsigned)p.a;struct stream *s=&streams[slot];
    if(direct||!mp_audio_allowed(slot,foreground,background,policy)||s->count+MP_AUDIO_SAMPLES>RING){++discarded;continue;}
    for(unsigned i=0;i<MP_AUDIO_SAMPLES;i++)s->samples[(s->read+s->count+i)%RING]=p.audio[i];
    s->count+=MP_AUDIO_SAMPLES;++accepted;last_audio=now_ms();
   }
  }
  active=notifications.count>0;for(unsigned i=0;i<MP_SESSION_MAX;i++)if(streams[i].count>=MP_AUDIO_SAMPLES)active=1;
  if(!home.playing&&home.count>=HOME_START)home.playing=1;if(home.playing&&!home.count)home.playing=0;if(home.playing)active=1;
  uint64_t now=now_ms();
  if(now>=report_at&&(!route.mixer||route.events<0))open_output(&route);
  if(now>=report_at&&!path_hold)path_hold=set_path_hold(MP_AUDIO_PATH_HOLD_MS);
  if(output_changed||now>=report_at)update_output(&route,direct,policy==MP_AUDIO_MUTED?0:volume,mode);
  if(active&&now>=retry_at){
   if(!pcm){
    ui_only=streams[0].count>0||notifications.count>0;for(unsigned j=1;j<MP_SESSION_MAX;j++)if(streams[j].count)ui_only=0;if(home.playing)ui_only=0;
    struct pcm_config config={.channels=2,.rate=48000,.period_size=480,.period_count=4,.format=PCM_FORMAT_S16_LE,.start_threshold=MP_AUDIO_FRAMES*3,.stop_threshold=MP_AUDIO_FRAMES*4};
    pcm=pcm_open(0,0,PCM_OUT|PCM_NORESTART,&config);
    if(pcm&&pcm_is_ready(pcm)){preroll=mp_audio_preroll_frames(now,closed_at);if(preroll)prerolls++;}
    if(!pcm||!pcm_is_ready(pcm)||pcm_prepare(pcm)<0){if(pcm)pcm_close(pcm);pcm=NULL;closed_at=0;++errors;retry_at=now+1000;memset(streams,0,sizeof streams);mp_notification_clear(&notifications);}
   }
   if(pcm){
    int16_t mixed[MP_AUDIO_SAMPLES],notification_sample=0;
    /* Cold-path silence plays before any queued sample is consumed. */
    if(preroll){memset(mixed,0,sizeof mixed);preroll-=MP_AUDIO_FRAMES;}
    else for(unsigned i=0;i<MP_AUDIO_SAMPLES;i++){
     if(!(i&1))notification_sample=mp_notification_next(&notifications);
     int sum=notification_sample;for(unsigned j=0;j<MP_SESSION_MAX;j++){
      struct stream *s=&streams[j];if(s->count&&(j?mp_audio_allowed(j,foreground,background,policy):!direct&&policy!=MP_AUDIO_MUTED)){sum+=s->samples[s->read];s->read=(s->read+1)%RING;--s->count;}
     }
     if(home.playing&&home.count&&!direct&&policy!=MP_AUDIO_MUTED){sum+=home.samples[home.read];home.read=(home.read+1)%HOME_RING;--home.count;}
     mixed[i]=mp_audio_clip(sum*volume/100);
    }
    errno=0;int result=mp_audio_pcm_write(pcm_get_file_descriptor(pcm),mixed,MP_AUDIO_FRAMES);
    if(result<0){if(result==-EPIPE||errno==EPIPE)underruns++;++errors;close_pcm(&pcm,&closed_at);retry_at=now+1000;}
    else written+=MP_AUDIO_FRAMES;
    if(pcm&&ui_only){int remaining=notifications.count>0||home.count;for(unsigned j=0;j<MP_SESSION_MAX;j++)if(streams[j].count)remaining=1;
     if(!remaining){if(drain_ui_pcm(pcm)<0)++errors;close_pcm(&pcm,&closed_at);ui_only=0;}
    }
   }
  }
  if(pcm&&now-last_audio>1000)close_pcm(&pcm,&closed_at);
  if(now>=report_at){
   report_at=now+1000;
   struct mp_packet beat={.magic=MP_SESSION_MAGIC,.version=MP_SESSION_VERSION,.type=MP_AUDIO_REPORT};
   struct mp_audio_state state={.version=1,.output=mode,.headphones=route.plugged,.speaker=route.speaker,.codec_level=route.level,.pcm_open=pcm!=NULL,.direct=direct,.volume=volume,.accepted=accepted,.discarded=discarded,.frames=written,.errors=errors,.underruns=underruns,.effects=effects,.route_error=route.error};
   memcpy(beat.text,&state,sizeof state);
   ssize_t ignored=send(3,&beat,MP_PACKET_HEADER,MSG_DONTWAIT|MSG_NOSIGNAL);(void)ignored;
   FILE *f=fopen("/run/minpocket-audio.json.tmp","w");
   if(f){fprintf(f,"{\"policy\":%d,\"foreground\":%d,\"volume\":%d,\"pcm_open\":%s,\"direct\":%s,\"headphones\":%d,\"speaker\":%d,\"codec_level\":%d,\"accepted_packets\":%u,\"discarded_packets\":%u,\"written_frames\":%u,\"errors\":%u,\"underruns\":%u,\"effects\":%u,\"output_mode\":%d,\"route_error\":%d,\"navigation_sound\":%d,\"navigation_volume\":%d,\"notification_sound\":%d,\"notification_volume\":%d,\"notification_frames_left\":%u,\"previews\":%u,\"preview_effect\":%d,\"preview_sound\":%d,\"path_hold_ms\":%d,\"prerolls\":%u}\n",policy,foreground,volume,pcm?"true":"false",direct?"true":"false",route.plugged,route.speaker,route.level,accepted,discarded,written,errors,underruns,effects,mode,route.error,tone,nav_volume,notification_tone,notification_volume,mp_notification_remaining(&notifications),previews,preview_effect,preview_sound,path_hold?(int)MP_AUDIO_PATH_HOLD_MS:-1,prerolls);if(!fclose(f))rename("/run/minpocket-audio.json.tmp","/run/minpocket-audio.json");}
  }
 }
 done:if(pcm)pcm_close(pcm);if(route.events>=0)close(route.events);if(route.mixer)mixer_close(route.mixer);return 0;
}
