/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "include/minpocket.h"
#include "transport.h"
#include "modal.h"
#include "../font.h"
#include "include/minpocket-theme.h"
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <poll.h>
#include <limits.h>
#include <linux/input.h>
struct mp_client {
 struct mp_transport app;
 const struct mp_modal_ops *modal;
 void *modal_context;
 int modal_active,modal_dirty,modal_presented;
 unsigned char captured[KEY_CNT];
 uint64_t style_seen,theme_seen;int headless;
};
static void modal_sync(mp_client *c)
{
 int active=c->modal&&c->modal->active(c->modal_context);
 if(active!=c->modal_active){c->modal_active=active;c->modal_dirty=1;}
}
static int modal_redraw(mp_client *c,mp_event *event)
{
 memset(event,0,sizeof *event);event->type=MP_EVENT_MODAL;event->a=c->modal_active;
 c->modal_dirty=0;return 1;
}
int mp_client_modal_set(mp_client *c,const struct mp_modal_ops *ops,void *context)
{
 if(!c||(ops&&(!context||!ops->active||!ops->event||!ops->wait||!ops->tick||!ops->draw||!ops->suspend||!ops->detach))){errno=EINVAL;return -1;}
 if(ops&&c->modal){errno=EBUSY;return -1;}
 if(c->modal){const struct mp_modal_ops *old=c->modal;void *previous=c->modal_context;c->modal=NULL;c->modal_context=NULL;old->detach(previous);}
 c->modal=ops;c->modal_context=context;modal_sync(c);return 0;
}
uint32_t mp_client_abi(void){return MP_SDK_ABI;}
mp_client *mp_client_open(int headless)
{
 int kind=0;socklen_t size=sizeof kind;
 if(getsockopt(3,SOL_SOCKET,SO_TYPE,&kind,&size)||kind!=SOCK_SEQPACKET){errno=ENOTCONN;return NULL;}
 if(!headless){struct stat st;if(fstat(4,&st)||st.st_size!=(off_t)sizeof(struct mp_app_surface)){errno=EINVAL;return NULL;}}
 mp_client *c=calloc(1,sizeof *c);if(!c)return NULL;
 if(headless?mp_transport_service_init(&c->app):mp_transport_init(&c->app)){int error=errno;mp_transport_close(&c->app);free(c);errno=error;return NULL;}
 c->headless=!!headless;c->theme_seen=headless?1:mp_theme_generation();c->style_seen=headless?1:mp_style_get().generation;return c;
}
void mp_client_close(mp_client *c){if(c){mp_client_modal_set(c,NULL,NULL);mp_transport_close(&c->app);free(c);}}
static int client_event(mp_client *c,mp_event *event,struct mp_packet *p)
{
 memset(event,0,sizeof *event);event->type=p->type;event->serial=p->serial;event->a=p->a;event->b=p->b;event->c=p->c;memcpy(event->text,p->text,sizeof event->text);event->text[sizeof event->text-1]=0;
 uint64_t now=mp_transport_now_ms();modal_sync(c);
 if(c->modal&&event->type==MP_EVENT_FOCUS)c->modal->suspend(c->modal_context);
 if(event->type==MP_EVENT_INPUT){
  int key=event->a==EV_KEY&&event->b>=0&&event->b<KEY_CNT;
  int captured=key&&c->captured[event->b];
  if(c->modal_active){
   if(key&&event->c==1)c->captured[event->b]=1;
   c->modal->event(c->modal_context,event,now);
   if(key&&event->c==0)c->captured[event->b]=0;
   modal_sync(c);return modal_redraw(c,event);
  }
  if(captured){if(event->c==0)c->captured[event->b]=0;return modal_redraw(c,event);}
 }
 if(c->modal&&event->type!=MP_EVENT_INPUT&&c->modal->event(c->modal_context,event,now)){
  modal_sync(c);return modal_redraw(c,event);
 }
 return 1;
}
int mp_client_poll(mp_client *c,mp_event *event,int timeout)
{
 if(!c||!event||timeout<0){errno=EINVAL;return -1;}
 mp_style_selection style=c->headless?(mp_style_selection){0,0,c->style_seen}:mp_style_get();
 if(c->style_seen!=style.generation){c->style_seen=style.generation;memset(event,0,sizeof *event);event->type=MP_EVENT_STYLE;event->a=(int)style.font;event->b=(int)style.icons;return 1;}
 uint64_t theme=c->headless?c->theme_seen:mp_theme_generation();
 if(c->theme_seen!=theme){c->theme_seen=theme;memset(event,0,sizeof *event);event->type=MP_EVENT_THEME;event->a=(int)mp_theme_get()->id;return 1;}
 modal_sync(c);if(c->modal_dirty)return modal_redraw(c,event);
 if(c->modal_active&&c->app.foreground){int wait=c->modal->wait(c->modal_context,mp_transport_now_ms());if(wait>=0&&wait<timeout)timeout=wait;}
 struct mp_packet p={0};int rc=mp_transport_poll(&c->app,&p,timeout);
 if(rc==1)return client_event(c,event,&p);
 memset(event,0,sizeof *event);if(rc<0)return rc;
 /* A release queued at the deadline always wins over repeat/long-press work. */
 rc=mp_transport_poll(&c->app,&p,0);if(rc==1)return client_event(c,event,&p);if(rc<0)return rc;
 if(c->modal_active&&c->app.foreground&&c->modal->tick(c->modal_context,mp_transport_now_ms())){
  modal_sync(c);return modal_redraw(c,event);
 }
 return 0;
}
int mp_client_focused(const mp_client *c){return c&&c->app.foreground;}
uint32_t *mp_client_begin_frame(mp_client *c){return c?mp_transport_begin_frame(&c->app):NULL;}
int mp_client_present(mp_client *c)
{
 uint32_t *pixels=c?mp_transport_begin_frame(&c->app):NULL;if(!pixels)return -1;
 modal_sync(c);if(c->modal_active)c->modal->draw(c->modal_context,pixels);
 c->modal_presented=c->modal_active;
 return mp_transport_present(&c->app);
}
int mp_client_present_damage(mp_client *c,const mp_present_rect *rects,int count,unsigned flags)
{
 if(!c||count<0||(count&&!rects)||(flags&~(unsigned)MP_PRESENT_PORTRAIT)){errno=EINVAL;return -1;}
 uint32_t *pixels=mp_transport_begin_frame(&c->app);if(!pixels)return -1;
 modal_sync(c);
 if(c->modal_active&&(flags&MP_PRESENT_PORTRAIT)){errno=EINVAL;return -1;}
 /* A modal draws over the frame, and closing one uncovers it: both mean the whole frame. */
 int whole=!count||c->modal_active||c->modal_presented;
 if(c->modal_active)c->modal->draw(c->modal_context,pixels);
 c->modal_presented=c->modal_active;
 struct mp_frame_rect out[MP_FRAME_MAX_RECTS];int n=0;
 if(!whole){
  if(count>MP_FRAME_MAX_RECTS){
   int x0=MP_WIDTH,y0=MP_HEIGHT,x1=0,y1=0;
   for(int i=0;i<count;i++){
    const mp_present_rect *r=&rects[i];
    if(r->width<=0||r->height<=0)continue;
    x0=r->x<x0?r->x:x0;
    y0=r->y<y0?r->y:y0;
    x1=r->x+r->width>x1?r->x+r->width:x1;
    y1=r->y+r->height>y1?r->y+r->height:y1;
   }
   if(x1>x0&&y1>y0)out[n++]=(struct mp_frame_rect){(int16_t)x0,(int16_t)y0,(int16_t)(x1-x0),(int16_t)(y1-y0)};
  }else for(int i=0;i<count;i++)if(rects[i].width>0&&rects[i].height>0)
   out[n++]=(struct mp_frame_rect){rects[i].x,rects[i].y,rects[i].width,rects[i].height};
  if(!n)whole=1; /* nothing valid: send the whole frame rather than an empty present */
 }
 unsigned frame_flags=((flags&MP_PRESENT_PORTRAIT)?MP_FRAME_PORTRAIT:0u)|(whole?0u:MP_FRAME_DAMAGE);
 return mp_transport_present_frame(&c->app,frame_flags,out,whole?0:n);
}
int mp_client_rect(mp_client *c,int x,int y,int w,int h,uint32_t color)
{
 uint32_t *pixels=mp_client_begin_frame(c);if(!pixels){errno=EAGAIN;return -1;}
 /* Use wide sums to clip extreme coordinates without signed overflow. */
 int64_t right=(int64_t)x+w,bottom=(int64_t)y+h;
 if(w<=0||h<=0||right<=0||bottom<=0||x>=(int)MP_WIDTH||y>=(int)MP_HEIGHT)return 0;
 int x0=x<0?0:x,y0=y<0?0:y,x1=right>MP_WIDTH?(int)MP_WIDTH:(int)right,y1=bottom>MP_HEIGHT?(int)MP_HEIGHT:(int)bottom;
 for(int row=y0;row<y1;row++)for(int col=x0;col<x1;col++)pixels[(size_t)row*MP_WIDTH+(unsigned)col]=color&0xffffffu;
 return 0;
}
int mp_client_clear(mp_client *c,uint32_t color){return mp_client_rect(c,0,0,MP_WIDTH,MP_HEIGHT,color);}
int mp_client_text(mp_client *c,int x,int y,unsigned height,const char *text,uint32_t color)
{uint32_t *pixels=mp_client_begin_frame(c);if(!pixels||!text||!height||height>112){errno=EINVAL;return -1;}struct mp_font_surface s={pixels,MP_WIDTH,MP_HEIGHT,1,MP_WIDTH};mp_font_draw_px(&s,x,y,height,text,color&0xffffffu);return 0;}
unsigned mp_client_text_width(const char *text,unsigned height){return text?mp_font_width_px(text,height):0;}
int mp_client_home(mp_client *c){return c?mp_transport_return_home(&c->app):-1;}
int mp_client_tray(mp_client *c,int icon,int percent,const char *label){return c?mp_transport_tray(&c->app,icon,percent,label):-1;}
int mp_client_tray_text(mp_client *c,int icon,const char *text,int visible){return c?mp_transport_tray_text(&c->app,icon,text,visible):-1;}
int mp_client_notify(mp_client *c,enum mp_notification_type type,const char *message,const uint8_t *icon)
{if(!c){errno=EINVAL;return -1;}return mp_transport_notify(&c->app,type,message,icon);}
int mp_client_audio(mp_client *c,const int16_t *s,size_t frames){if(!c||!s||frames!=MP_PCM_FRAMES){errno=EINVAL;return -1;}return mp_transport_audio(&c->app,s);}
int mp_client_subscribe(mp_client *c,const char *t){return c?mp_transport_subscribe(&c->app,t):-1;}
int mp_client_unsubscribe(mp_client *c,const char *t){return c?mp_transport_unsubscribe(&c->app,t):-1;}
int mp_client_publish(mp_client *c,const char *t,int v){return c?mp_transport_publish(&c->app,t,v):-1;}
int mp_client_watch(mp_client *c,unsigned id,unsigned scope,const char *p){return c?mp_transport_watch(&c->app,id,scope,p):-1;}
int mp_client_unwatch(mp_client *c,unsigned id){return c?mp_transport_unwatch(&c->app,id):-1;}
int mp_client_cron(mp_client *c,unsigned id,const char *e){return c?mp_transport_cron(&c->app,id,e):-1;}
int mp_client_interval(mp_client *c,unsigned id,unsigned seconds){return c?mp_transport_interval(&c->app,id,seconds):-1;}
int mp_client_open_file(mp_client *c,unsigned id,unsigned scope,const char *p,unsigned mode){return c?mp_transport_open_file(&c->app,id,scope,p,mode):-1;}
int mp_client_open_module(mp_client *c,unsigned id,const char *key){
 if(!c||!id||id>INT32_MAX||!key||!*key||strlen(key)>40||!strcmp(key,".")||!strcmp(key,"..")||strspn(key,"abcdefghijklmnopqrstuvwxyz0123456789-_.")!=strlen(key)){errno=EINVAL;return -1;}
 return mp_transport_open_file(&c->app,id,MP_SCOPE_MODULE,key,MP_OPEN_READ);
}
int mp_client_cancel_module(mp_client *c,unsigned id){if(!c||!id||id>INT32_MAX){errno=EINVAL;return -1;}return mp_transport_open_file(&c->app,id,MP_SCOPE_MODULE,"cancel",MP_OPEN_CANCEL);}
int mp_client_take_fd(mp_client *c){return c?mp_transport_take_fd(&c->app):-1;}

uint64_t mp_client_now_ms(void){return mp_transport_now_ms();}
int mp_client_progress(mp_client *c,int percent,const char *label){return mp_client_tray(c,MP_INDICATOR_TASK,percent,label);}
int mp_client_wait(mp_client *c,int extra_fd,int timeout_ms)
{
 if(!c||timeout_ms<0||extra_fd==c->app.fd){errno=EINVAL;return -1;}
 if(!c->headless&&(c->style_seen!=mp_style_get().generation||c->theme_seen!=mp_theme_generation()))return 1;
 modal_sync(c);if(c->modal_dirty)return 0;
 uint64_t now=mp_transport_now_ms();uint64_t remaining=c->app.next_heartbeat>now?c->app.next_heartbeat-now:0;
 if(remaining<(uint64_t)timeout_ms)timeout_ms=(int)remaining;
 if(c->modal_active&&c->app.foreground){int wait=c->modal->wait(c->modal_context,now);if(wait>=0&&wait<timeout_ms)timeout_ms=wait;}
 struct pollfd fds[]={{c->app.fd,POLLIN,0},{extra_fd,POLLIN,0}};int rc=poll(fds,2,timeout_ms);
 if(rc<0)return errno==EINTR?0:-1;
 if(!rc)return 0;
 return (fds[0].revents?1:0)|(fds[1].revents?2:0);
}


int mp_client_system_request(mp_client *c,unsigned id,enum mp_system_operation operation,
                             int argument,const void *data,size_t size)
{if(!c){errno=EINVAL;return -1;}return mp_transport_system_request(&c->app,id,operation,argument,data,size);}
int mp_client_system_data(mp_client *c,void *out,size_t size)
{if(!c){errno=EINVAL;return -1;}return mp_transport_system_data(&c->app,out,size);}
