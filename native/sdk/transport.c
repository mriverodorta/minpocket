/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "transport.h"
#include "include/minpocket.h"
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#ifndef MADV_POPULATE_WRITE
#define MADV_POPULATE_WRITE 23 /* Linux 5.14 */
#endif
uint64_t mp_transport_now_ms(void)
{struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;}
static int send_packet(struct mp_transport *app,struct mp_packet *p,size_t bytes)
{p->magic=MP_SESSION_MAGIC;p->version=MP_SESSION_VERSION;return send(app->fd,p,bytes,MSG_DONTWAIT|MSG_NOSIGNAL)==(ssize_t)bytes?0:-1;}
static int init(struct mp_transport *app,int service)
{
 memset(app,0,sizeof *app);app->fd=3;app->received_fd=-1;
 if(!service){app->surface=mmap(NULL,sizeof *app->surface,PROT_READ|PROT_WRITE,MAP_SHARED,4,0);if(app->surface==MAP_FAILED){app->surface=NULL;close(4);return -1;}}close(4);
 struct mp_packet p={.type=MP_APP_HELLO,.a=service?MP_HELLO_SERVICE:MP_HELLO_UI};return send_packet(app,&p,MP_PACKET_HEADER);
}
int mp_transport_init(struct mp_transport *app){return init(app,0);}
int mp_transport_service_init(struct mp_transport *app){return init(app,1);}
static void clear_system_data(struct mp_transport *app)
{
 volatile unsigned char *p=app->system_data;
 for(unsigned i=0;i<app->system_size;i++)p[i]=0;
 app->system_size=0;
}
void mp_transport_close(struct mp_transport *app)
{clear_system_data(app);if(app->surface)munmap(app->surface,sizeof *app->surface);if(app->received_fd>=0)close(app->received_fd);close(app->fd);}
int mp_transport_poll(struct mp_transport *app,struct mp_packet *event,int timeout_ms)
{
 uint64_t now=mp_transport_now_ms();
 if(now>=app->next_heartbeat){struct mp_packet p={.type=MP_APP_HEARTBEAT};send_packet(app,&p,MP_PACKET_HEADER);app->next_heartbeat=now+1000;}
 if(timeout_ms>250)timeout_ms=250;
 struct pollfd fd={app->fd,POLLIN,0};int rc=poll(&fd,1,timeout_ms);
 if(rc<0)return errno==EINTR?0:-1;
 if(!rc)return 0;
 if(app->received_fd>=0){close(app->received_fd);app->received_fd=-1;}
 char control[CMSG_SPACE(sizeof(int)*4)];struct iovec iov={event,sizeof *event};struct msghdr message={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control,.msg_controllen=sizeof control};
 ssize_t n=recvmsg(app->fd,&message,MSG_DONTWAIT|MSG_TRUNC|MSG_CMSG_CLOEXEC);
 if(n<0)return -1;
 int valid=n>=(ssize_t)MP_PACKET_HEADER&&n<=(ssize_t)sizeof *event&&event->magic==MP_SESSION_MAGIC&&event->version==MP_SESSION_VERSION&&!(message.msg_flags&MSG_CTRUNC);
 for(struct cmsghdr *c=CMSG_FIRSTHDR(&message);c;c=CMSG_NXTHDR(&message,c))if(c->cmsg_level==SOL_SOCKET&&c->cmsg_type==SCM_RIGHTS){size_t count=(c->cmsg_len-CMSG_LEN(0))/sizeof(int);int *fds=(int *)CMSG_DATA(c);for(size_t i=0;i<count;i++){if(valid&&app->received_fd<0&&event->type==MP_APP_FILE_RESULT)app->received_fd=fds[i];else close(fds[i]);}}
 if(!valid)return -1;
 clear_system_data(app);
 if(event->type==MP_APP_SYSTEM_REPLY){
  size_t at=offsetof(struct mp_packet,text);
  if(event->c<0||event->c>MP_SYSTEM_DATA_MAX||
     (size_t)n!=(at+(size_t)event->c<MP_PACKET_HEADER?MP_PACKET_HEADER:at+(size_t)event->c)){
   errno=EPROTO;return -1;
  }
  app->system_size=(unsigned)event->c;
  memcpy(app->system_data,(unsigned char *)event+at,app->system_size);
  volatile unsigned char *payload=(unsigned char *)event+at;
  for(unsigned i=0;i<app->system_size;i++)payload[i]=0;
 }
 if(event->type==MP_APP_FOCUS){app->foreground=event->a;app->frame_pending=0;}
 if(event->type==MP_APP_ACK&&event->serial==app->serial)app->frame_pending=0;
 return 1;
}
static int command(struct mp_transport *app,unsigned type,int a,int b,int c,const char *text)
{struct mp_packet p={.type=type,.a=a,.b=b,.c=c};if(text&&strlen(text)>=sizeof p.text)return -1;snprintf(p.text,sizeof p.text,"%s",text?text:"");return send_packet(app,&p,MP_PACKET_HEADER);}
int mp_transport_subscribe(struct mp_transport *a,const char *t){return command(a,MP_APP_SUBSCRIBE,0,0,0,t);}
int mp_transport_unsubscribe(struct mp_transport *a,const char *t){return command(a,MP_APP_UNSUBSCRIBE,0,0,0,t);}
int mp_transport_publish(struct mp_transport *a,const char *t,int value){return command(a,MP_APP_PUBLISH,value,0,0,t);}
static int path_command(struct mp_transport *app,unsigned type,unsigned id,unsigned scope,const char *path,unsigned mode)
{if(!path||strlen(path)>MP_SERVICE_PATH_MAX)return -1;size_t n=strlen(path)+1;struct mp_packet p={.type=type,.serial=(unsigned)n,.a=(int)id,.b=(int)scope,.c=(int)mode};memcpy((char *)&p+offsetof(struct mp_packet,text),path,n);size_t bytes=MP_PACKET_HEADER+(n>sizeof p.text?n-sizeof p.text:0);return send_packet(app,&p,bytes);}
int mp_transport_watch(struct mp_transport *a,unsigned id,unsigned scope,const char *path){return path_command(a,MP_APP_WATCH,id,scope,path,0);}
int mp_transport_unwatch(struct mp_transport *a,unsigned id){return command(a,MP_APP_UNWATCH,(int)id,0,0,NULL);}
int mp_transport_cron(struct mp_transport *a,unsigned id,const char *s){return command(a,MP_APP_CRON,(int)id,0,0,s);}
int mp_transport_interval(struct mp_transport *a,unsigned id,unsigned seconds){return command(a,MP_APP_INTERVAL,(int)id,(int)seconds,0,NULL);}
int mp_transport_open_file(struct mp_transport *a,unsigned id,unsigned scope,const char *path,unsigned mode){return path_command(a,MP_APP_FILE_OPEN,id,scope,path,mode);}
int mp_transport_take_fd(struct mp_transport *a){int fd=a->received_fd;a->received_fd=-1;return fd;}
int mp_transport_tray_text(struct mp_transport *a,int icon,const char *text,int visible){return command(a,MP_APP_TRAY_TEXT,visible?MP_TRAY_INDETERMINATE:MP_TRAY_HIDDEN,icon,0,text);}
int mp_transport_notify(struct mp_transport *app,int type,const char *message,const uint8_t *icon)
{
    if ((unsigned)type > MP_NOTIFICATION_ERROR || !message) { errno=EINVAL; return -1; }
    size_t length=strnlen(message,MP_NOTIFICATION_TEXT_MAX+1);
    if (!length || length>MP_NOTIFICATION_TEXT_MAX) { errno=EINVAL; return -1; }
    struct mp_packet packet={.type=MP_APP_NOTIFY,.a=type,.b=(int)length,.c=icon!=NULL};
    const size_t offset=offsetof(struct mp_packet,text);
    const size_t icon_bytes=MP_NOTIFICATION_ICON_SIZE*MP_NOTIFICATION_ICON_SIZE;
    _Static_assert(offsetof(struct mp_packet,text)+MP_NOTIFICATION_TEXT_MAX+1+
                   MP_NOTIFICATION_ICON_SIZE*MP_NOTIFICATION_ICON_SIZE<=sizeof(struct mp_packet),
                   "notification exceeds the packet");
    uint8_t *payload=(uint8_t *)&packet+offset;
    memcpy(payload,message,length+1);
    if (icon) memcpy(payload+length+1,icon,icon_bytes);
    size_t bytes=offset+length+1+(icon?icon_bytes:0);
    return send_packet(app,&packet,bytes<MP_PACKET_HEADER?MP_PACKET_HEADER:bytes);
}
uint32_t *mp_transport_begin_frame(struct mp_transport *app)
{return app->surface&&app->foreground&&!app->frame_pending?app->surface->pixels[app->buffer]:NULL;}
int mp_transport_present(struct mp_transport *app){return mp_transport_present_frame(app,0,NULL,0);}
int mp_transport_present_frame(struct mp_transport *app,unsigned flags,const struct mp_frame_rect *rects,int count)
{
 if(!app->foreground||app->frame_pending)return -1;
 if(count<0||count>MP_FRAME_MAX_RECTS||(count&&!rects)||(flags&~(unsigned)(MP_FRAME_PORTRAIT|MP_FRAME_DAMAGE)))return -1;
 struct mp_packet p={.type=MP_APP_FRAME,.a=app->buffer,.b=(int32_t)flags,.c=(flags&MP_FRAME_DAMAGE)?count:0,.serial=++app->serial};
 if(flags&MP_FRAME_DAMAGE)memcpy(p.text,rects,(size_t)count*sizeof *rects);
 if(send_packet(app,&p,MP_PACKET_HEADER))return -1;
 app->frame_pending=1;app->buffer^=1;
 /* The first write to each fresh 2.7 MB buffer page-faults it in (~3.5 ms on the MP1), which landed on the first
  * animation frame. After the first present, while the system shows that frame, fault the other buffer in at once.
  * Best effort: an older kernel without MADV_POPULATE_WRITE leaves it to the first write, as before. */
 if(!app->populated&&app->surface){app->populated=1;(void)madvise(app->surface->pixels[app->buffer],sizeof app->surface->pixels[0],MADV_POPULATE_WRITE);}
 return 0;
}
int mp_transport_tray(struct mp_transport *app,int icon,int percent,const char *label)
{struct mp_packet p={.type=MP_APP_PROGRESS,.a=percent,.b=icon};snprintf(p.text,sizeof p.text,"%s",label?label:"");return send_packet(app,&p,MP_PACKET_HEADER);}
int mp_transport_progress(struct mp_transport *app,int percent,const char *label)
{return mp_transport_tray(app,MP_TRAY_TASK,percent,label);}
int mp_transport_audio(struct mp_transport *app,const int16_t stereo[MP_AUDIO_SAMPLES])
{struct mp_packet p={.type=MP_APP_PCM};memcpy(p.audio,stereo,sizeof p.audio);return send_packet(app,&p,sizeof p);}

int mp_transport_return_home(struct mp_transport *app)
{struct mp_packet p={.type=MP_APP_RETURN_HOME};return send_packet(app,&p,MP_PACKET_HEADER);}

int mp_transport_system_request(struct mp_transport *app,unsigned id,int operation,int argument,
                                const void *data,size_t size)
{
 if(size>MP_SYSTEM_DATA_MAX||(!data&&size)){errno=EINVAL;return -1;}
 struct mp_packet p={.type=MP_APP_SYSTEM_REQUEST,.serial=id,.a=operation,.b=argument,.c=(int)size};
 size_t at=offsetof(struct mp_packet,text);
 if(size)memcpy((unsigned char *)&p+at,data,size);
 int status=send_packet(app,&p,at+size<MP_PACKET_HEADER?MP_PACKET_HEADER:at+size);
 volatile unsigned char *payload=(unsigned char *)&p+at;
 for(size_t i=0;i<size;i++)payload[i]=0;
 return status;
}

int mp_transport_system_data(struct mp_transport *app,void *out,size_t capacity)
{
 if(app->system_size>capacity||(!out&&app->system_size)){errno=ENOSPC;return -1;}
 unsigned size=app->system_size;
 if(size)memcpy(out,app->system_data,size);
 clear_system_data(app);
 return (int)size;
}
