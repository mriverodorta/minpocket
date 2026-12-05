/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "minpocket.h"
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
int main(int argc,char **argv)
{
 int service=argc>1&&!strcmp(argv[1],"--service");mp_client *app=mp_client_open(service);if(!app)return 1;
 mp_client_subscribe(app,"system.*");mp_client_watch(app,1,MP_SCOPE_APP,".");mp_client_interval(app,1,60);mp_client_cron(app,2,"* * * * *");mp_client_open_file(app,10,MP_SCOPE_APP,"state.log",MP_OPEN_APPEND);
 unsigned events=0,timers=0,last_tray=~0u;char last[80]="Application ready";int dirty=1;
 for(;;){
  mp_event p;int rc=mp_client_poll(app,&p,250);if(rc<0)break;
  if(rc){
   if(p.type==MP_EVENT_QUIT)break;
   if(p.type==MP_EVENT_FOCUS)dirty=1;
   if(p.type==MP_EVENT_INPUT&&p.a==EV_KEY&&p.c==1&&p.b==BTN_SOUTH)mp_client_home(app);
   if(p.type==MP_EVENT_SYSTEM){events++;snprintf(last,sizeof last,"Event: %.63s",p.text);dirty=1;}
   if(p.type==MP_EVENT_TIMER){timers++;snprintf(last,sizeof last,"Scheduled job %d",p.a);dirty=1;mp_client_open_file(app,10,MP_SCOPE_APP,"state.log",MP_OPEN_APPEND);}
   if(p.type==MP_EVENT_FILE&&p.a==10){int fd=mp_client_take_fd(app);if(fd>=0){char line[96];int n=snprintf(line,sizeof line,"events=%u timers=%u\n",events,timers);ssize_t ignored=write(fd,line,(size_t)n);(void)ignored;fsync(fd);close(fd);}}
  }
  if(last_tray!=timers){char tray[16];snprintf(tray,sizeof tray,"%u",timers);mp_client_tray_text(app,MP_INDICATOR_TASK,tray,1);last_tray=timers;}
  uint32_t *pixels=dirty?mp_client_begin_frame(app):NULL;if(pixels){mp_client_clear(app,0x24283b);mp_client_text(app,60,110,36,"MinPocket SDK example",0xc0caf5);mp_client_text(app,60,210,22,"Controller, events, files and scheduled jobs",0x7dcfff);mp_client_text(app,60,280,19,last,0xc0caf5);char counts[96];snprintf(counts,sizeof counts,"%u events / %u scheduled jobs",events,timers);mp_client_text(app,60,340,22,counts,0xc0caf5);mp_client_text(app,60,440,19,"B returns Home. Work continues in the background.",0x7aa2f7);if(!mp_client_present(app))dirty=0;}
 }
 mp_client_tray_text(app,MP_INDICATOR_TASK,"",0);mp_client_close(app);return 0;
}
