/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "app-worker.h"
#include "platform-common.h"
#include "../../session/protocol.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
int mp_app_worker_start(const char *app_root,const char *relative,pid_t *pid,int *job)
{
 char worker_path[4096];
 regular_inside(app_root,relative,0,worker_path);
 if(access(worker_path,X_OK))return -1;
 int pair[2],jobs[2],report[2];if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0,pair))return -1;
 if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0,jobs)){close(pair[0]);close(pair[1]);return -1;}
 if(pipe2(report,O_CLOEXEC)){close(pair[0]);close(pair[1]);close(jobs[0]);close(jobs[1]);return -1;}
 int worker=fcntl(pair[1],F_DUPFD_CLOEXEC,10);close(pair[1]);
 int worker_job=fcntl(jobs[1],F_DUPFD_CLOEXEC,10);close(jobs[1]);
 int session_job=fcntl(jobs[0],F_DUPFD_CLOEXEC,10);close(jobs[0]);
 if(worker<0||worker_job<0||session_job<0){close(pair[0]);if(worker>=0)close(worker);if(worker_job>=0)close(worker_job);if(session_job>=0)close(session_job);close(report[0]);close(report[1]);return -1;}
 if(dup2(pair[0],5)<0||(pair[0]!=5&&close(pair[0]))||fcntl(5,F_SETFD,0)){close(worker);close(worker_job);close(session_job);close(report[0]);close(report[1]);return -1;}
 pid_t middle=fork();if(middle<0){close(worker);close(worker_job);close(session_job);close(report[0]);close(report[1]);return -1;}
 if(!middle){
  pid_t child=fork();
  if(child){ssize_t ignored=write(report[1],&child,sizeof child);(void)ignored;_exit(child<0);}
  (void)setsid();
  if(dup2(worker,3)<0||dup2(worker_job,MP_WORKER_JOB_FD)<0)_exit(126);
  if(syscall(SYS_close_range,5u,~0u,0)&&errno==ENOSYS)for(int fd=5;fd<1024;fd++)close(fd);
  execl(worker_path,"worker",(char *)NULL);_exit(127);
 }
 close(worker);close(worker_job);close(report[1]);
 pid_t child=-1;ssize_t got;do got=read(report[0],&child,sizeof child);while(got<0&&errno==EINTR);close(report[0]);
 int status;while(waitpid(middle,&status,0)<0)if(errno!=EINTR){close(session_job);return -1;}
 if(got!=(ssize_t)sizeof child||child<=0){close(session_job);return -1;}
 *pid=child;*job=session_job;return 0;
}
int mp_app_worker_handoff(pid_t pid,int job)
{
 struct mp_packet p={.magic=MP_SESSION_MAGIC,.version=MP_SESSION_VERSION,.type=MP_APP_WORKER,.a=(int)pid};
 int fds[2]={5,job};char control[CMSG_SPACE(sizeof fds)];memset(control,0,sizeof control);
 struct iovec iov={&p,MP_PACKET_HEADER};struct msghdr message={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control,.msg_controllen=sizeof control};
 struct cmsghdr *c=CMSG_FIRSTHDR(&message);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(sizeof fds);memcpy(CMSG_DATA(c),fds,sizeof fds);
 ssize_t sent;do sent=sendmsg(3,&message,MSG_NOSIGNAL);while(sent<0&&errno==EINTR);
 close(job);return sent==(ssize_t)MP_PACKET_HEADER?0:-1;
}
