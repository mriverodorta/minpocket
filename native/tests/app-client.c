/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "sdk/include/minpocket.h"
#include "session/protocol.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
static void deliver(int socket,int fd,int valid,unsigned count)
{
 struct mp_packet p={.magic=valid?MP_SESSION_MAGIC:0,.version=MP_SESSION_VERSION,.type=MP_APP_FILE_RESULT};
 char control[CMSG_SPACE(sizeof(int)*8)]={0};struct iovec iov={&p,MP_PACKET_HEADER};struct msghdr m={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control,.msg_controllen=CMSG_SPACE(sizeof(int)*count)};
 struct cmsghdr *c=CMSG_FIRSTHDR(&m);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(sizeof(int)*count);for(unsigned i=0;i<count;i++)((int *)CMSG_DATA(c))[i]=fd;
 assert(sendmsg(socket,&m,0)==MP_PACKET_HEADER);
}
int main(void)
{
 int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair));int channel=fcntl(pair[0],F_DUPFD_CLOEXEC,10),peer=fcntl(pair[1],F_DUPFD_CLOEXEC,10);assert(channel>=0&&peer>=0);close(pair[0]);close(pair[1]);assert(dup2(channel,3)==3);close(channel);
 mp_client *app=mp_client_open(1);assert(app);struct mp_packet p;assert(recv(peer,&p,sizeof p,0)==(ssize_t)MP_PACKET_HEADER&&p.type==MP_APP_HELLO);mp_event event;
 char path[300];memset(path,'x',sizeof path-1);path[sizeof path-1]=0;assert(!mp_client_open_file(app,7,MP_SCOPE_APP,path,MP_OPEN_READ));ssize_t n=recv(peer,&p,sizeof p,0);assert(n==MP_PACKET_HEADER+300-64&&p.serial==300);assert(!strcmp((char *)&p+offsetof(struct mp_packet,text),path));
 assert(!mp_client_open_module(app,19,"menu-xmb"));assert(recv(peer,&p,sizeof p,0)==(ssize_t)MP_PACKET_HEADER&&p.type==MP_APP_FILE_OPEN&&p.a==19&&p.b==MP_FILE_MODULE&&p.c==MP_FILE_READ&&!strcmp(p.text,"menu-xmb"));
 assert(!mp_client_cancel_module(app,19));assert(recv(peer,&p,sizeof p,0)==(ssize_t)MP_PACKET_HEADER&&p.type==MP_APP_FILE_OPEN&&p.a==19&&p.b==MP_FILE_MODULE&&p.c==MP_FILE_CANCEL);
 assert(mp_client_open_module(app,0,"menu-xmb")<0&&mp_client_open_module(app,0xffffffffu,"menu-xmb")<0&&mp_client_open_module(app,19,"../module")<0&&mp_client_open_module(app,19,NULL)<0&&mp_client_cancel_module(app,0)<0);
 int fd=open("/dev/null",O_RDONLY);assert(fd>=0);deliver(peer,fd,1,1);assert(mp_client_poll(app,&event,0)==1);int received=mp_client_take_fd(app);assert(received>=0&&(fcntl(received,F_GETFD)&FD_CLOEXEC));close(received);
 deliver(peer,fd,0,1);assert(mp_client_poll(app,&event,0)==-1&&mp_client_take_fd(app)==-1);
 deliver(peer,fd,1,8);assert(mp_client_poll(app,&event,0)==-1&&mp_client_take_fd(app)==-1);
 int extra[2];assert(!pipe(extra));assert(write(extra[1],"x",1)==1);assert(mp_client_wait(app,extra[0],1000)&2);assert(mp_client_now_ms()>0);close(extra[0]);close(extra[1]);
 close(fd);close(peer);mp_client_close(app);puts("Shared client: long paths, descriptor transfer, close-on-exec, malformed controls and auxiliary readiness passed.");
}
