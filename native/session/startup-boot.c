/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "startup-boot.h"
#include "../startup-trace.h"
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include <poll.h>
#include <sys/wait.h>
#ifndef MP_STARTUP_FALLBACK_TIMEOUT_MS
#define MP_STARTUP_FALLBACK_TIMEOUT_MS 6000
#endif
static int component(const char *s,size_t cap)
{
 size_t n=strnlen(s,cap);if(!n||n==cap||s[0]=='.')return 0;
 for(size_t i=0;i<n;i++)if(!((s[i]>='a'&&s[i]<='z')||(s[i]>='A'&&s[i]<='Z')||
    (s[i]>='0'&&s[i]<='9')||strchr("-_.+",s[i])))return 0;
    return 1;
}
static int cache_path(char path[256],const char *app,const char *release)
{
 if(!component(app,40)||!component(release,64))return EINVAL;
 int n=snprintf(path,256,MP_STARTUP_CACHE_ROOT "/%s@%s.mpsc",app,release);return n<0||n>=256?ENAMETOOLONG:0;
}
void mp_startup_boot_init(struct mp_startup_boot *b)
{memset(b,0,sizeof *b);b->channel=b->metadata=-1;for(unsigned i=0;i<MP_STARTUP_FILES;i++)b->files[i]=-1;}
void mp_startup_boot_close(struct mp_startup_boot *b)
{
 if(b->pid>0)kill(b->pid,SIGKILL);
 b->pid=0;
 if(b->channel>=0)close(b->channel);
 b->channel=-1;
 if(b->metadata>=0)close(b->metadata);
 b->metadata=-1;
 for(unsigned i=0;i<MP_STARTUP_FILES;i++)if(b->files[i]>=0){close(b->files[i]);b->files[i]=-1;}
 b->done=1;
}
void mp_startup_boot_tick(struct mp_startup_boot *b,uint64_t now)
{
 if(!b->started||b->done)return;
 if(now>=b->deadline){b->error=ETIMEDOUT;mp_startup_boot_close(b);return;}
 char control[CMSG_SPACE(sizeof(int)*MP_STARTUP_FILES)]={0};struct iovec iov={&b->header,sizeof b->header};
 struct msghdr m={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control,.msg_controllen=sizeof control};
 ssize_t n=recvmsg(b->channel,&m,MSG_DONTWAIT|MSG_CMSG_CLOEXEC);
 if(n<0&&(errno==EAGAIN||errno==EINTR))return;
 unsigned count=0;int bad=0;
 for(struct cmsghdr *c=CMSG_FIRSTHDR(&m);n>=0&&c;c=CMSG_NXTHDR(&m,c)){
  if(c->cmsg_level!=SOL_SOCKET||c->cmsg_type!=SCM_RIGHTS||c->cmsg_len<CMSG_LEN(0)){bad=1;continue;}
  size_t bytes=c->cmsg_len-CMSG_LEN(0);if(bytes%sizeof(int)){bad=1;continue;}
  for(size_t i=0;i<bytes/sizeof(int);i++){int fd;memcpy(&fd,(char *)CMSG_DATA(c)+i*sizeof fd,sizeof fd);if(count<MP_STARTUP_FILES)b->files[count++]=fd;else{close(fd);bad=1;}}
 }
 b->error=n==(ssize_t)sizeof b->header&&!bad&&!(m.msg_flags&(MSG_TRUNC|MSG_CTRUNC))?
     mp_startup_header_valid(&b->header):EBADMSG;
 if(!b->error&&count!=b->header.count)b->error=EBADMSG;
 for(unsigned i=0;!b->error&&i<count;i++){
  struct stat st;const int seals=F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL;
  int actual=fcntl(b->files[i],F_GET_SEALS);
  if(fstat(b->files[i],&st)||!S_ISREG(st.st_mode)||(uint64_t)st.st_size!=b->header.files[i].raw_bytes||
     actual<0||(actual&seals)!=seals)b->error=EBADMSG;
 }
 if(!b->error){b->metadata=mp_startup_seal_metadata(&b->header);if(b->metadata<0)b->error=errno;}
 if(b->error){mp_startup_trace("startup_capsule_rejected");mp_startup_boot_close(b);}
 else{close(b->channel);b->channel=-1;b->done=1;mp_startup_trace("startup_capsule_ready");}
}
int mp_startup_boot_matches(const struct mp_startup_boot *b,const char *app,const char *release)
{return b->done&&!b->error&&b->metadata>=0&&!strcmp(b->header.app,app)&&!strcmp(b->header.release,release);}
static int send_capsule(const char *app,const char *release,pid_t parent)
{
 char path[256];if(cache_path(path,app,release))return 1;
 int input=open(path,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);if(input<0)return 1;
 /* The worker parses untrusted cache bytes without application-store or
  * device privileges. Only sealed data descriptors return to the session. */
 struct rlimit space={384u*1024u*1024u,384u*1024u*1024u},cpu={8,8};
 if(setrlimit(RLIMIT_AS,&space)||setrlimit(RLIMIT_CPU,&cpu)||setgroups(0,NULL)||setgid(2000)||setuid(2000)||prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0)){close(input);return 1;}
 /* Credential changes clear the parent-death signal. Check again after
  * arming it so the worker cannot outlive a lost Appctl during that gap. */
 if(parent&&(prctl(PR_SET_PDEATHSIG,SIGKILL)||getppid()!=parent)){close(input);return 1;}
 struct timespec begin,end;clock_gettime(CLOCK_BOOTTIME,&begin);
 struct mp_startup_header h;int files[MP_STARTUP_FILES];int error=mp_startup_decode(input,&h,files);close(input);
 if(error)return 1;
 if(strcmp(h.app,app)||strcmp(h.release,release)){for(unsigned i=0;i<h.count;i++)close(files[i]);return 1;}
 char control[CMSG_SPACE(sizeof(int)*MP_STARTUP_FILES)]={0};struct iovec iov={&h,sizeof h};
 struct msghdr m={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control,.msg_controllen=CMSG_SPACE(sizeof(int)*h.count)};
 struct cmsghdr *c=CMSG_FIRSTHDR(&m);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(sizeof(int)*h.count);memcpy(CMSG_DATA(c),files,sizeof(int)*h.count);
 ssize_t sent=sendmsg(3,&m,MSG_NOSIGNAL);clock_gettime(CLOCK_BOOTTIME,&end);
 if(!parent)dprintf(2,"[MinPocket] startup capsule %s %s bytes=%llu prepare_ms=%.3f\n",h.app,h.release,(unsigned long long)h.bytes,
  (end.tv_sec-begin.tv_sec)*1000.0+(end.tv_nsec-begin.tv_nsec)/1000000.0);
 for(unsigned i=0;i<h.count;i++)close(files[i]);
 return sent==(ssize_t)sizeof h?0:1;
}

static uint64_t capsule_now_ms(void)
{
 struct timespec now;clock_gettime(CLOCK_BOOTTIME,&now);
 return (uint64_t)now.tv_sec*1000+now.tv_nsec/1000000;
}

static int install_capsule(struct mp_startup_boot *b)
{
 int copies[MP_STARTUP_FILES+1],error=0;
 unsigned copied=0,installed=0;
 for(;copied<=b->header.count;copied++){
  int source=copied?b->files[copied-1]:b->metadata;
  copies[copied]=fcntl(source,F_DUPFD_CLOEXEC,32);
  if(copies[copied]<0){error=errno;break;}
 }
 /* SCM_RIGHTS may have allocated an original in a final ABI slot. */
 mp_startup_boot_close(b);
 if(!error)for(;installed<copied;installed++){
  if(dup2(copies[installed],MP_STARTUP_METADATA_FD+(int)installed)<0){error=errno;break;}
 }
 for(unsigned i=0;i<copied;i++)close(copies[i]);
 if(error)for(unsigned i=0;i<installed;i++)close(MP_STARTUP_METADATA_FD+(int)i);
 return error;
}

int mp_startup_boot_load_for(const char *app,const char *release)
{
 if(!component(app,40)||!component(release,64))return EINVAL;
 for(int fd=MP_STARTUP_METADATA_FD;fd<MP_STARTUP_FIRST_FD+(int)MP_STARTUP_FILES;fd++){
  if(fcntl(fd,F_GETFD)>=0)return EBUSY;
  if(errno!=EBADF)return errno;
 }
 int pair[2];
 if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0,pair))return errno;
 pid_t parent=getpid(),pid=fork();
 if(pid<0){int error=errno;close(pair[0]);close(pair[1]);return error;}
 if(!pid){
  if(prctl(PR_SET_PDEATHSIG,SIGKILL)||getppid()!=parent||
     dup2(pair[1],3)<0||syscall(SYS_close_range,4u,~0u,0))_exit(126);
  close(STDIN_FILENO);close(STDOUT_FILENO);close(STDERR_FILENO);
  _exit(send_capsule(app,release,parent));
 }
 close(pair[1]);
 struct mp_startup_boot b;
 mp_startup_boot_init(&b);b.channel=pair[0];b.started=1;
 b.deadline=capsule_now_ms()+MP_STARTUP_FALLBACK_TIMEOUT_MS;
 while(!b.done){
  uint64_t now=capsule_now_ms();
  mp_startup_boot_tick(&b,now);
  if(b.done)break;
  struct pollfd readable={.fd=b.channel,.events=POLLIN};
  if(poll(&readable,1,(int)(b.deadline-now))<0&&errno!=EINTR){b.error=errno;break;}
 }
 int error=b.error;
 if(!error)error=mp_startup_boot_matches(&b,app,release)?install_capsule(&b):ESTALE;
 mp_startup_boot_close(&b);
 /* Bound reaping so uninterruptible storage cannot block installed fallback. */
 (void)kill(pid,SIGKILL);
 uint64_t reap_deadline=capsule_now_ms()+20;
 for(;;){
  pid_t reaped=waitpid(pid,NULL,WNOHANG);
  if(reaped>0||(reaped<0&&errno!=EINTR)||capsule_now_ms()>=reap_deadline)break;
  usleep(1000);
 }
 return error;
}
