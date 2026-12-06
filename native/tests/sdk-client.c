/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "sdk/include/minpocket.h"
#include "session/protocol.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
static void send_event(int fd,unsigned type,int a,unsigned serial)
{struct mp_packet p={.magic=MP_SESSION_MAGIC,.version=1,.type=type,.a=a,.serial=serial};assert(send(fd,&p,MP_PACKET_HEADER,0)==MP_PACKET_HEADER);}
static struct mp_packet receive(int fd,unsigned type)
{struct mp_packet p;do{ssize_t n=recv(fd,&p,sizeof p,0);assert(n>=(ssize_t)MP_PACKET_HEADER&&p.magic==MP_SESSION_MAGIC);}while(p.type==MP_APP_HEARTBEAT);assert(p.type==type);return p;}
int main(void)
{
 assert(mp_client_abi()==1&&sizeof(mp_event)==84);int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));int surface=memfd_create("sdk-test",MFD_CLOEXEC);assert(surface>=0);assert(!ftruncate(surface,sizeof(struct mp_app_surface)));
 struct mp_app_surface *memory=mmap(NULL,sizeof *memory,PROT_READ|PROT_WRITE,MAP_SHARED,surface,0);assert(memory!=MAP_FAILED);
 int channel=fcntl(pair[1],F_DUPFD_CLOEXEC,10),buffer=fcntl(surface,F_DUPFD_CLOEXEC,10);assert(channel>=0&&buffer>=0);pid_t child=fork();assert(child>=0);
 if(!child){assert(dup2(channel,3)==3&&dup2(buffer,4)==4);for(int fd=5;fd<64;fd++)close(fd);mp_client *c=mp_client_open(0);assert(c);mp_event e;
  assert(!mp_client_begin_frame(c));assert(mp_client_poll(c,&e,1000)==1&&e.type==MP_EVENT_FOCUS&&e.a==1);assert(mp_client_begin_frame(c));
  assert(!mp_client_clear(c,0x24283b));assert(!mp_client_rect(c,-2,-2,4,4,0x7dcfff));assert(!mp_client_rect(c,INT_MAX,INT_MAX,INT_MAX,INT_MAX,0));assert(!mp_client_rect(c,INT_MIN,0,INT_MAX,INT_MAX,0));
  assert(!mp_client_present(c));assert(!mp_client_begin_frame(c));assert(mp_client_poll(c,&e,1000)==1&&e.type==MP_EVENT_FRAME_DONE);assert(mp_client_begin_frame(c));
  /* SDK 1.14.0: damage-aware presents. */
  const mp_present_rect two[2]={{10,20,30,40},{0,0,0,5}},nine[9]={{100,100,10,10},{5,6,1,1},{0,0,1,1},{0,0,1,1},{0,0,1,1},{0,0,1,1},{0,0,1,1},{0,0,1,1},{500,700,20,20}};
  assert(mp_client_present_damage(c,two,1,4)==-1&&errno==EINVAL);assert(mp_client_present_damage(c,NULL,2,0)==-1&&errno==EINVAL);
  assert(!mp_client_present_damage(c,two,2,MP_PRESENT_PORTRAIT));assert(mp_client_poll(c,&e,1000)==1&&e.type==MP_EVENT_FRAME_DONE);
  assert(!mp_client_present_damage(c,nine,9,0));assert(mp_client_poll(c,&e,1000)==1&&e.type==MP_EVENT_FRAME_DONE);
  assert(!mp_client_present_damage(c,NULL,0,0));assert(mp_client_poll(c,&e,1000)==1&&e.type==MP_EVENT_FRAME_DONE);
  assert(mp_client_audio(c,NULL,480)==-1);int16_t audio[960]={0};assert(mp_client_audio(c,audio,479)==-1);assert(!mp_client_audio(c,audio,480));assert(!mp_client_tray_text(c,0,"SDK",1));
  assert(!mp_client_progress(c,45,"Progress"));
  assert(mp_client_notify(c,MP_NOTIFICATION_ERROR,"",NULL)==-1 && errno==EINVAL);
  assert(!mp_client_notify(c,MP_NOTIFICATION_INFO,"Copied",NULL));
  uint8_t mask[MP_NOTIFICATION_ICON_SIZE*MP_NOTIFICATION_ICON_SIZE]={0};mask[0]=255;
  assert(!mp_client_notify(c,MP_NOTIFICATION_WARNING,"Wait",mask));
  assert(!mp_client_system_request(c,77,MP_SYSTEM_CLIPBOARD_GET,0,NULL,0));
  assert(mp_client_poll(c,&e,1000)==1&&e.type==MP_EVENT_SYSTEM_REPLY&&e.serial==77&&e.c==100);
  unsigned char text[100];
  assert(e.text[0]==0&&mp_client_system_data(c,text,99)==-1&&errno==ENOSPC);
  assert(mp_client_system_data(c,text,sizeof text)==100&&text[0]=='a'&&text[99]=='a');
  assert(mp_client_system_data(c,text,sizeof text)==0);
  assert(!mp_client_home(c));mp_client_close(c);_exit(0);
 }
 close(pair[1]);close(channel);close(buffer);receive(pair[0],MP_APP_HELLO);send_event(pair[0],MP_APP_FOCUS,1,0);struct mp_packet p=receive(pair[0],MP_APP_FRAME);
 /* SDK 1.14.0-r2: after its first present the client faults the other buffer in while it waits for the ack, so
  * the first animation frame does not pay for it. The memfd's pages become resident without the app writing. */
 {long page=sysconf(_SC_PAGESIZE);size_t pages=(sizeof memory->pixels[1]+(size_t)page-1)/(size_t)page;unsigned char *resident=malloc(pages);assert(resident);size_t in=0;
  for(int tries=0;tries<200&&in<pages;tries++){if(tries)usleep(5000);assert(!mincore(memory->pixels[1],sizeof memory->pixels[1],resident));in=0;for(size_t i=0;i<pages;i++)in+=resident[i]&1;}
  assert(in==pages);free(resident);}
 assert(memory->pixels[0][0]==0x7dcfff&&memory->pixels[0][2]==0x24283b&&memory->pixels[0][MP_APP_PIXELS-1]==0x24283b);send_event(pair[0],MP_APP_ACK,0,p.serial);
 /* Damage: the empty rectangle is dropped; nine are merged into one bounding box; none means the whole frame. */
 p=receive(pair[0],MP_APP_FRAME);assert(p.a==1&&p.b==(MP_FRAME_PORTRAIT|MP_FRAME_DAMAGE)&&p.c==1);
 {struct mp_frame_rect r;memcpy(&r,p.text,sizeof r);assert(r.x==10&&r.y==20&&r.width==30&&r.height==40);}send_event(pair[0],MP_APP_ACK,0,p.serial);
 p=receive(pair[0],MP_APP_FRAME);assert(p.a==0&&p.b==MP_FRAME_DAMAGE&&p.c==1);
 {struct mp_frame_rect r;memcpy(&r,p.text,sizeof r);assert(r.x==0&&r.y==0&&r.width==520&&r.height==720);}send_event(pair[0],MP_APP_ACK,0,p.serial);
 p=receive(pair[0],MP_APP_FRAME);assert(p.a==1&&p.b==0&&p.c==0);send_event(pair[0],MP_APP_ACK,0,p.serial);
 receive(pair[0],MP_APP_PCM);receive(pair[0],MP_APP_TRAY_TEXT);receive(pair[0],MP_APP_PROGRESS);
 p=receive(pair[0],MP_APP_NOTIFY);assert(p.a==MP_NOTIFICATION_INFO&&p.b==6&&!p.c&&!strcmp(p.text,"Copied"));
 p=receive(pair[0],MP_APP_NOTIFY);assert(p.a==MP_NOTIFICATION_WARNING&&p.b==4&&p.c&&!strcmp(p.text,"Wait")&&(uint8_t)p.text[5]==255);
 p=receive(pair[0],MP_APP_SYSTEM_REQUEST);assert(p.serial==77&&p.a==MP_SYSTEM_CLIPBOARD_GET&&p.c==0);
 struct mp_packet response={.magic=MP_SESSION_MAGIC,.version=1,.type=MP_APP_SYSTEM_REPLY,
                            .serial=p.serial,.b=p.a,.c=100};
 size_t payload=offsetof(struct mp_packet,text);
 memset((char *)&response+payload,'a',100);
 assert(send(pair[0],&response,payload+100,0)==(ssize_t)(payload+100));
 receive(pair[0],MP_APP_RETURN_HOME);
 int status;assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&!WEXITSTATUS(status));close(pair[0]);close(surface);munmap(memory,sizeof *memory);puts("Shared SDK: opaque context, focus, clipped drawing, acknowledged buffers, PCM sizing and tray passed.");return 0;
}
