/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <sound/asound.h>
#include <sys/ioctl.h>
static const int16_t *expected;static unsigned done,calls,scenario;
static int mock_ioctl(int fd,unsigned long request,...)
{
 assert(fd==7&&request==SNDRV_PCM_IOCTL_WRITEI_FRAMES);
 va_list ap;va_start(ap,request);struct snd_xferi *x=va_arg(ap,struct snd_xferi *);va_end(ap);
 assert(x->buf==expected+done*2&&x->frames==8-done);calls++;
 if(scenario==1&&calls==1){errno=EINTR;return -1;}
 if(scenario==2){errno=EPIPE;return -1;}
 if(scenario==3){x->result=0;return 0;}
 if(scenario==4){x->result=(long)x->frames+1;return 0;}
 if(scenario==5){x->result=-EIO;return 0;}
 if(scenario==6&&calls==2){errno=EPIPE;return -1;}
 unsigned count=x->frames>3?3:(unsigned)x->frames;x->result=count;done+=count;return 0;
}
#define ioctl mock_ioctl
#include "session/audio-pcm.h"
#undef ioctl
int main(void)
{
 int16_t samples[16]={0};expected=samples;
 for(scenario=0;scenario<=6;scenario++){
  done=calls=0;int r=mp_audio_pcm_write(7,samples,8);
  if(scenario<=1)assert(r==8&&done==8&&calls==(scenario==1?4u:3u));
  else if(scenario==2)assert(r==-EPIPE&&calls==1&&done==0);
  else if(scenario==6)assert(r==-EPIPE&&calls==2&&done==3);
  else assert(r==-EIO&&calls==1&&done==0);
 }
 puts("PCM transfer: partial writes preserve stereo position, EINTR retries safely, errors never restart or rewind playback.");return 0;
}
