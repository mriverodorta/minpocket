/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "../sdk/include/minpocket-controls.h"
#include "ui.h"
#include "../sdk/include/minpocket-keyboard.h"
#include <errno.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
struct frontend {mp_client *app;struct ss_ui ui;mp_keyboard *keyboard;unsigned editing;};
static int request(struct frontend *f,unsigned command){
 struct mp_scrape_request r=f->ui.request;r.magic=MP_SCRAPER_MAGIC;r.version=MP_SCRAPER_VERSION;if(command){memset(&r,0,sizeof r);r.magic=MP_SCRAPER_MAGIC;r.version=MP_SCRAPER_VERSION;r.command=command;}
 ssize_t n=send(5,&r,sizeof r,MSG_DONTWAIT|MSG_NOSIGNAL);ss_ui_clear(&r,sizeof r);ss_ui_clear(&f->ui.request,sizeof f->ui.request);
 if(n!=(ssize_t)sizeof r){snprintf(f->ui.notice,sizeof f->ui.notice,"The scraper service is unavailable. Reopen the app.");return -1;}return 0;
}
static const char *accepted(void *context,const char *const *values,unsigned count){struct frontend *f=context;if(count!=1)return "Enter a value.";if(strlen(values[0])>255)return "Use at most 255 characters.";snprintf(f->editing?f->ui.password:f->ui.user,256,"%s",values[0]);return NULL;}
static void notice(void *context,const char *message){struct frontend *f=context;mp_client_notify(f->app,MP_NOTIFICATION_INFO,message,NULL);}
int main(void){
 struct frontend f={0};f.app=mp_client_open(0);if(!f.app)return 1;ss_ui_init(&f.ui);
 struct ss_view *view=ss_view_open();f.keyboard=mp_keyboard_create();if(!view||!f.keyboard||mp_keyboard_attach(f.keyboard,f.app)){ss_view_close(view);mp_keyboard_destroy(f.keyboard);mp_client_close(f.app);return 1;}
 int dirty=1,closed=0,old_percent=-999,old_icon=-1,held=-1;uint64_t repeat_at=0;request(&f,MP_SCRAPE_STATUS);
 for(;;){
  for(unsigned i=0;i<8;i++){
   struct mp_scrape_status next={0};ssize_t n=recv(5,&next,sizeof next,MSG_DONTWAIT|MSG_TRUNC);
   if(n<0){if(errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR){fprintf(stderr,"Scraper service receive failed errno=%d\n",errno);closed=2;}break;}if(!n){fprintf(stderr,"Scraper service closed its connection\n");closed=1;break;}
   if(n!=(ssize_t)sizeof next||next.magic!=MP_SCRAPER_MAGIC||next.version!=MP_SCRAPER_VERSION||next.state<MP_SCRAPE_READY||next.state>MP_SCRAPE_TESTING){fprintf(stderr,"Scraper protocol rejected bytes=%zd version=%u state=%u\n",n,next.version,next.state);closed=n==(ssize_t)sizeof next&&next.magic==MP_SCRAPER_MAGIC&&next.version!=MP_SCRAPER_VERSION?4:3;break;}
   ss_ui_status(&f.ui,&next);dirty=1;
  }
  if(closed){mp_client_notify(f.app,MP_NOTIFICATION_ERROR,closed==4?"Scraper app and service versions do not match.":closed==3?"Unexpected scraper service response. Reopen the app.":"Scraper service stopped. See System/Diagnostics/screenscraper.log.",NULL);break;}
  /* The SDK consumes modal keyboard input. Drain remaining app events before
   * ordinary menu-repeat timers. */
  unsigned events;int quit=0;
  for(events=0;events<64;events++){
   mp_event e;int rc=mp_client_poll(f.app,&e,0);if(rc<0){quit=1;break;}if(!rc)break;
   uint64_t event_ms=mp_client_now_ms();
   if(e.type==MP_EVENT_QUIT){quit=1;break;}
   if((e.type==MP_EVENT_THEME||e.type==MP_EVENT_STYLE)||e.type==MP_EVENT_FOCUS||e.type==MP_EVENT_MODAL){held=-1;dirty=1;}
   if(e.type!=MP_EVENT_INPUT||e.a!=EV_KEY||e.c>1)continue;
   if(!e.c&&e.b==held)held=-1;
   if(!e.c)continue;held=-1;enum ss_action action=ss_ui_key(&f.ui,(int)mp_ui_controls_code((unsigned)e.b));dirty=1;
   if(action==SS_REQUEST)request(&f,0);
   else if(action==SS_LAUNCHER){ss_ui_clear(f.ui.password,sizeof f.ui.password);mp_client_home(f.app);}
   else if(action==SS_KEYBOARD_USER||action==SS_KEYBOARD_PASSWORD){f.editing=action==SS_KEYBOARD_PASSWORD;struct mp_keyboard_field field={.label=f.editing?"Password":"Username",.value=f.editing?f.ui.password:f.ui.user,.type=f.editing?MP_KEYBOARD_PASSWORD:MP_KEYBOARD_TEXT,.select_all=1};mp_keyboard_open(f.keyboard,&field,1,"Account","Save",accepted,notice,&f);}
   if(e.b==KEY_UP||e.b==KEY_DOWN){held=e.b;repeat_at=event_ms+mp_ui_controls_policy().delay_ms;}
  }
  if(quit)break;
  uint64_t now=mp_client_now_ms();
  /* A bounded drain keeps rendering responsive without firing a hold while a
   * release may still be behind other queued session messages. */
  if(events<64){
   if(held>=0&&now>=repeat_at){ss_ui_key(&f.ui,held);repeat_at=now+mp_ui_controls_policy().interval_ms;dirty=1;}
  }
  unsigned state=f.ui.status.state;int percent=state==MP_SCRAPE_RUNNING||state==MP_SCRAPE_PAUSED?(f.ui.status.percent>99?99:(int)f.ui.status.percent):MP_PROGRESS_HIDDEN;
  int icon=state==MP_SCRAPE_PAUSED?MP_INDICATOR_WARNING:MP_INDICATOR_DOWNLOAD;
  if(percent!=old_percent||icon!=old_icon){mp_client_tray(f.app,icon,percent,"ScreenScraper");old_percent=percent;old_icon=icon;}
  uint32_t *pixels=dirty?mp_client_begin_frame(f.app):NULL;
  if(pixels){if(ss_view_draw(view,&f.ui,f.app,pixels))break;if(!mp_client_present(f.app))dirty=0;}
  now=mp_client_now_ms();
  int wait=events==64?0:held<0?1000:(repeat_at>now?(int)(repeat_at-now):0);
  if(mp_client_wait(f.app,5,wait)<0)break;
 }
 /* T109: a running or paused scrape is a background job; the worker keeps it going after the app closes. */
 if(f.ui.status.state!=MP_SCRAPE_RUNNING&&f.ui.status.state!=MP_SCRAPE_PAUSED)request(&f,MP_SCRAPE_QUIT);
 ss_ui_clear(&f.ui,sizeof f.ui);mp_keyboard_destroy(f.keyboard);ss_view_close(view);mp_client_close(f.app);close(5);return 0;
}
