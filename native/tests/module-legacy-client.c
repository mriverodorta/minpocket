/* SPDX-License-Identifier: GPL-2.0-only */
/* Link this test against the exact qualified older RetroArch SDK library.
 * It deliberately calls no new convenience symbol. */
#define _GNU_SOURCE
#include "sdk/include/minpocket.h"
#include "session/protocol.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>
int main(void)
{
 int sockets[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,sockets));
 int channel=fcntl(sockets[0],F_DUPFD_CLOEXEC,10),peer=fcntl(sockets[1],F_DUPFD_CLOEXEC,10);assert(channel>=0&&peer>=0);close(sockets[0]);close(sockets[1]);assert(dup2(channel,3)==3);close(channel);
 mp_client *client=mp_client_open(1);assert(client);struct mp_packet p;
 assert(recv(peer,&p,sizeof p,0)==(ssize_t)MP_PACKET_HEADER&&p.type==MP_APP_HELLO);
 assert(!mp_client_open_file(client,77,MP_SCOPE_MODULE,"menu-xmb",MP_OPEN_READ));
 assert(recv(peer,&p,sizeof p,0)==(ssize_t)MP_PACKET_HEADER&&p.type==MP_APP_FILE_OPEN&&p.a==77&&p.b==MP_FILE_MODULE&&p.c==MP_FILE_READ&&!strcmp(p.text,"menu-xmb"));
 assert(!mp_client_open_file(client,77,MP_SCOPE_MODULE,"cancel",MP_OPEN_CANCEL));
 assert(recv(peer,&p,sizeof p,0)==(ssize_t)MP_PACKET_HEADER&&p.type==MP_APP_FILE_OPEN&&p.a==77&&p.b==MP_FILE_MODULE&&p.c==MP_FILE_CANCEL);
 int fd=memfd_create("verified-module-fixture",MFD_ALLOW_SEALING|MFD_CLOEXEC);assert(fd>=0&&write(fd,"abc",3)==3&&!fcntl(fd,F_ADD_SEALS,F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL));
 p=(struct mp_packet){.magic=MP_SESSION_MAGIC,.version=MP_SESSION_VERSION,.type=MP_APP_FILE_RESULT,.a=77};
 char control[CMSG_SPACE(sizeof fd)]={0};struct iovec iov={&p,MP_PACKET_HEADER};struct msghdr message={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control,.msg_controllen=sizeof control};
 struct cmsghdr *c=CMSG_FIRSTHDR(&message);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(sizeof fd);memcpy(CMSG_DATA(c),&fd,sizeof fd);
 assert(sendmsg(peer,&message,0)==(ssize_t)MP_PACKET_HEADER);mp_event event;
 assert(mp_client_poll(client,&event,0)==1&&event.type==MP_EVENT_FILE&&event.a==77&&!event.b);
 int copy=mp_client_take_fd(client);char bytes[3];assert(copy>=0&&(fcntl(copy,F_GETFD)&FD_CLOEXEC)&&fcntl(copy,F_GET_SEALS)==15&&pread(copy,bytes,3,0)==3&&!memcmp(bytes,"abc",3));
 close(copy);close(fd);close(peer);mp_client_close(client);
 puts("Exact qualified legacy SDK: module/cancel wire requests and sealed descriptor reply pass through the existing public file API.");
 return 0;
}
