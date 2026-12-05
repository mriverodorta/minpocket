/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "../session/session.c"
#include <assert.h>
#include "module-consumer.h"

static void dispatch(struct mp_session *m)
{
 struct mp_packet packet;
 for(;;){
  struct pollfd wait={m->apps[1].fd,POLLIN,0};assert(poll(&wait,1,1000)==1);
  ssize_t bytes=recv(wait.fd,&packet,sizeof packet,0);assert(bytes>0);
  if(packet.type==MP_APP_HEARTBEAT)continue;
  assert(packet.magic==MP_SESSION_MAGIC&&packet.version==MP_SESSION_VERSION&&packet.type==MP_APP_FILE_OPEN);
  assert(mp_services_packet(m->services,1,&packet,(size_t)bytes));return;
 }
}
static void finish(struct mp_session *m,mp_client *client,unsigned request,int error)
{
 uint64_t deadline=mp_session_now_ms()+4000;
 while(m->module_job.pending){
  assert(mp_session_now_ms()<deadline);
  struct pollfd p={m->module_job.channel,POLLIN,0};assert(poll(&p,1,100)>=0);
  module_job_tick(m,mp_session_now_ms());
 }
 mp_event event;assert(mp_client_poll(client,&event,0)==1&&event.type==MP_EVENT_FILE&&(unsigned)event.a==request&&event.b==error);
 int fd=mp_client_take_fd(client);
 if(error)assert(fd<0);
 else{char data[3];assert(fd>=0&&fcntl(fd,F_GET_SEALS)==15&&pread(fd,data,3,0)==3&&!memcmp(data,"abc",3));module_consumer_check(fd);close(fd);}
 int status;pid_t child=m->module_job.pid;assert(child>0&&waitpid(child,&status,0)==child);
 assert(mp_session_child(m,child,status)&&!m->module_job.pid);
}
int main(int argc,char **argv)
{
 assert(geteuid()==0&&argc==3); /* Two disposable fixture paths, never device data. */
 struct mp_session *m=calloc(1,sizeof *m);assert(m);m->count=2;m->foreground=1;
 int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair));
 int channel=fcntl(pair[0],F_DUPFD_CLOEXEC,10),peer=fcntl(pair[1],F_DUPFD_CLOEXEC,10);assert(channel>=0&&peer>=0);
 close(pair[0]);close(pair[1]);assert(dup2(channel,3)==3);close(channel);
 mp_client *client=mp_client_open(1);assert(client);struct mp_packet hello;
 assert(recv(peer,&hello,sizeof hello,0)==(ssize_t)MP_PACKET_HEADER&&hello.type==MP_APP_HELLO);
 m->apps[1].pid=getpid();m->apps[1].installed=1;m->apps[1].fd=peer;
 strcpy(m->apps[1].package.id,"org.example.module");strcpy(m->apps[1].package.version,"1.0.0");
 m->apps[1].descriptor.id=m->apps[1].package.id;
 struct mp_service_host host={.context=m,.owner=service_owner,.permissions=service_permissions,.send=service_send,.module=service_module};
 m->services=mp_services_open(host,argv[1]);assert(m->services);
 assert(!mp_client_open_file(client,81,MP_SCOPE_MODULE,"menu-xmb",MP_OPEN_READ));dispatch(m);
 assert(m->module_job.pid>0&&m->module_job.pending);finish(m,client,81,0);
 int file=open(argv[2],O_WRONLY|O_NOFOLLOW|O_CLOEXEC);assert(file>=0&&pwrite(file,"bad",3,0)==3);
 assert(!mp_client_open_file(client,82,MP_SCOPE_MODULE,"menu-xmb",MP_OPEN_READ));dispatch(m);finish(m,client,82,EBADMSG);
 assert(pwrite(file,"abc",3,0)==3);close(file);
 assert(!mp_client_open_file(client,83,MP_SCOPE_MODULE,"menu-xmb",MP_OPEN_READ));dispatch(m);
 assert(!mp_client_open_file(client,83,MP_SCOPE_MODULE,"cancel",MP_OPEN_CANCEL));dispatch(m);finish(m,client,83,ECANCELED);
 mp_services_close(m->services);close(peer);mp_client_close(client);free(m);
 puts("SDK/session/actual appctl worker integration: exact sealed bytes, corrupted content, active-generation isolation and cancellation passed.");
 return 0;
}
