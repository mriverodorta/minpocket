/* SPDX-License-Identifier: GPL-2.0-only */
/* Run the actual app and modal SDK against a synthetic session/worker. */
#define _GNU_SOURCE
#include "../scraper/ui.h"
#include "../session/protocol.h"
#include <assert.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#define main scraper_frontend_main
#include "../scraper/app.c"
#undef main
struct scripted_event {unsigned at;struct mp_packet packet;};
static struct {
 struct scripted_event events[256];unsigned count;
 int session,worker,stall;
 uint64_t started;
 char user[256];
} fixture;
struct ss_view {int unused;};
static struct ss_view view;
static void delay(unsigned ms){struct timespec t={ms/1000,(long)(ms%1000)*1000000};while(nanosleep(&t,&t))assert(errno==EINTR);}
struct ss_view *ss_view_open(void){return &view;}
void ss_view_close(struct ss_view *v){assert(v==&view);}
int ss_view_draw(struct ss_view *v,const struct ss_ui *u,mp_client *c,uint32_t *pixels)
{
 assert(v==&view&&pixels&&u->page==SS_ACCOUNT&&u->selected==0);
 snprintf(fixture.user,sizeof fixture.user,"%s",u->user);
 if(fixture.stall&&mp_client_now_ms()-fixture.started>=2000){fixture.stall=0;delay(600);}
 return mp_client_clear(c,0x24283b);
}
static void event(unsigned at,unsigned type,int code,int value)
{
 assert(fixture.count<256);
 if(fixture.count)assert(at>=fixture.events[fixture.count-1].at);
 fixture.events[fixture.count++]=(struct scripted_event){at,{.magic=MP_SESSION_MAGIC,.version=MP_SESSION_VERSION,.type=type,.a=EV_KEY,.b=code,.c=value}};
}
static void tap_at(unsigned at,int code){event(at,MP_APP_INPUT,code,1);event(at+40,MP_APP_INPUT,code,0);}
static void *server(void *unused)
{
 (void)unused;unsigned next=0;
 struct mp_packet focus={.magic=MP_SESSION_MAGIC,.version=MP_SESSION_VERSION,.type=MP_APP_FOCUS,.a=1};
 assert(send(fixture.session,&focus,MP_PACKET_HEADER,0)==MP_PACKET_HEADER);
 struct mp_scrape_status status={.magic=MP_SCRAPER_MAGIC,.version=MP_SCRAPER_VERSION,.state=MP_SCRAPE_READY,.account=MP_SS_ACCOUNT_NONE};
 assert(send(fixture.worker,&status,sizeof status,0)==sizeof status);
 while(next<fixture.count){
  uint64_t elapsed=mp_client_now_ms()-fixture.started;
  while(next<fixture.count&&elapsed>=fixture.events[next].at){
   struct mp_packet *p=&fixture.events[next++].packet;assert(send(fixture.session,p,MP_PACKET_HEADER,0)==MP_PACKET_HEADER);
  }
  if(next==fixture.count)break;
  int wait=(int)(fixture.events[next].at-(mp_client_now_ms()-fixture.started));if(wait<0)wait=0;
  struct pollfd fds[]={{fixture.session,POLLIN,0},{fixture.worker,POLLIN,0}};
  int rc=poll(fds,2,wait);assert(rc>=0||errno==EINTR);
  struct mp_packet packet;ssize_t bytes;
  while((bytes=recv(fixture.session,&packet,sizeof packet,MSG_DONTWAIT))>0){
   if(packet.type==MP_APP_FRAME){packet.type=MP_APP_ACK;assert(send(fixture.session,&packet,MP_PACKET_HEADER,0)==MP_PACKET_HEADER);}
  }
  struct mp_scrape_request request;while(recv(fixture.worker,&request,sizeof request,MSG_DONTWAIT)>0){}
 }
 return NULL;
}
static int pair_at(int descriptor)
{
 int fds[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_NONBLOCK,0,fds));
 int local=fcntl(fds[0],F_DUPFD_CLOEXEC,10),peer=fcntl(fds[1],F_DUPFD_CLOEXEC,10);assert(local>=10&&peer>=10);
 close(fds[0]);close(fds[1]);assert(dup2(local,descriptor)==descriptor);close(local);return peer;
}
static void begin(void){memset(&fixture,0,sizeof fixture);tap_at(1000,BTN_EAST);}
static void run(const char *name,const char *expected)
{
 tap_at(4000,BTN_START);event(4200,MP_APP_QUIT,0,0);
 fixture.session=pair_at(3);fixture.worker=pair_at(5);
 int memory=memfd_create("scraper-input",0);assert(memory>=0&&!ftruncate(memory,sizeof(struct mp_app_surface)));
 if(memory!=4){assert(dup2(memory,4)==4);close(memory);}
 fixture.started=mp_client_now_ms();pthread_t thread;assert(!pthread_create(&thread,NULL,server,NULL));
 assert(!scraper_frontend_main());assert(!pthread_join(thread,NULL));close(fixture.session);close(fixture.worker);
 if(strcmp(fixture.user,expected)){fprintf(stderr,"%s: expected '%s', received '%s'\n",name,expected,fixture.user);assert(0);}
}
int main(void)
{
 begin();tap_at(2000,KEY_RIGHT);tap_at(3000,BTN_EAST);run("idle then short direction","w");
 begin();tap_at(2000,KEY_DOWN);tap_at(3000,BTN_EAST);run("idle then short A","a");
 begin();fixture.stall=1;tap_at(2000,KEY_RIGHT);tap_at(3000,BTN_EAST);run("release during redraw","w");
 begin();fixture.stall=1;event(2000,MP_APP_INPUT,KEY_RIGHT,1);
 for(unsigned i=0;i<100;i++)event(2020,MP_APP_ACK,0,0);
 event(2040,MP_APP_INPUT,KEY_RIGHT,0);tap_at(3000,BTN_EAST);run("release behind acknowledgements","w");
 /* T109 reopen: a first status with a running or paused job opens the progress page; Back goes to the start page. */
 for(unsigned state=0;state<3;state++){
  static struct ss_ui ui;static struct mp_scrape_status status;memset(&status,0,sizeof status);
  ss_ui_init(&ui);status.account=MP_SS_ACCOUNT_CONNECTED;
  status.state=state==0?MP_SCRAPE_RUNNING:state==1?MP_SCRAPE_PAUSED:MP_SCRAPE_READY;
  ss_ui_status(&ui,&status);
  assert(ui.page==(state<2?SS_JOB:SS_HOME));
  if(state<2){ss_ui_status(&ui,&status);assert(ui.page==SS_JOB);assert(ss_ui_key(&ui,BTN_SOUTH)==SS_NOTHING&&ui.page==SS_HOME);}
 }
 puts("Scraper modal input: real frontend/SDK, idle taps, queued releases, delayed redraws, isolated app selection and reopen on the job page passed.");
 return 0;
}
