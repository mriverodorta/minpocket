/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "../session/session.c"
#include <assert.h>

struct module_fixture {struct mp_session *m;int app[2],worker[2];};
static struct module_fixture fixture(void)
{
 struct module_fixture f={0};f.m=calloc(1,sizeof *f.m);assert(f.m);
 assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_NONBLOCK|SOCK_CLOEXEC,0,f.app));
 assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_NONBLOCK|SOCK_CLOEXEC,0,f.worker));
 f.m->count=3;f.m->foreground=1;f.m->apps[1].pid=getpid();f.m->apps[1].installed=1;
 f.m->apps[1].fd=f.app[0];f.m->apps[2].pid=getpid();f.m->apps[2].installed=1;f.m->apps[2].fd=f.app[0];
 f.m->module_job=(struct mp_module_job){.app_pid=getpid(),.slot=1,.request=42,
  .pending=1,.channel=f.worker[0],.client=fcntl(f.app[0],F_DUPFD_CLOEXEC,10),.deadline=100};
 assert(f.m->module_job.client>=0);return f;
}
static void response(struct module_fixture *f,int error,int expected_fd)
{
 struct mp_packet p={0};char control[CMSG_SPACE(4*sizeof(int))]={0};
 struct iovec iov={&p,sizeof p};struct msghdr msg={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control,.msg_controllen=sizeof control};
 assert(recvmsg(f->app[1],&msg,MSG_CMSG_CLOEXEC)==(ssize_t)MP_PACKET_HEADER);
 assert(p.magic==MP_SESSION_MAGIC&&p.version==MP_SESSION_VERSION&&p.type==MP_APP_FILE_RESULT&&p.a==42&&p.b==error);
 int count=0;
 for(struct cmsghdr *c=CMSG_FIRSTHDR(&msg);c;c=CMSG_NXTHDR(&msg,c))if(c->cmsg_level==SOL_SOCKET&&c->cmsg_type==SCM_RIGHTS){
  size_t n=(c->cmsg_len-CMSG_LEN(0))/sizeof(int);int *fd=(int *)CMSG_DATA(c);
  for(size_t i=0;i<n;i++){char bytes[3];assert(expected_fd&&pread(fd[i],bytes,3,0)==3&&!memcmp(bytes,"abc",3));assert(fcntl(fd[i],F_GET_SEALS)==15);close(fd[i]);count++;}
 }
 assert(count==expected_fd&&!f->m->module_job.pending&&f->m->module_job.channel==-1&&f->m->module_job.client==-1);
 close(f->app[0]);close(f->app[1]);close(f->worker[1]);free(f->m);
}
static int bytes(int sealed)
{
 int fd=memfd_create("module-fixture",MFD_ALLOW_SEALING|MFD_CLOEXEC);assert(fd>=0&&write(fd,"abc",3)==3);
 if(sealed)assert(!fcntl(fd,F_ADD_SEALS,F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL));
 return fd;
}
static void deliver(struct module_fixture *f,int fd,unsigned count,struct mp_module_job_reply reply)
{
 char control[CMSG_SPACE(4*sizeof(int))]={0};struct iovec iov={&reply,sizeof reply};
 struct msghdr msg={.msg_iov=&iov,.msg_iovlen=1};
 if(count){msg.msg_control=control;msg.msg_controllen=CMSG_SPACE(count*sizeof(int));struct cmsghdr *c=CMSG_FIRSTHDR(&msg);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(count*sizeof(int));for(unsigned i=0;i<count;i++)((int *)CMSG_DATA(c))[i]=fd;}
 assert(sendmsg(f->worker[1],&msg,0)==(ssize_t)sizeof reply);
}
int main(void)
{
 assert(geteuid()==0); /* The real worker and its returned descriptor are root-owned. */
 struct mp_module_job_reply good={MP_MODULE_JOB_MAGIC,1,0,0};
 struct module_fixture f=fixture();int fd=bytes(1);deliver(&f,fd,1,good);module_job_tick(f.m,99);response(&f,0,1);close(fd);
 f=fixture();assert(service_module(f.m,1,43,"menu-xmb",0)==EBUSY);assert(service_module(f.m,2,42,"cancel",1)==ENOENT);assert(service_module(f.m,1,43,"cancel",1)==ENOENT);assert(f.m->module_job.pending);assert(!service_module(f.m,1,42,"cancel",1));response(&f,ECANCELED,0);
 f=fixture();module_job_tick(f.m,100);response(&f,ETIMEDOUT,0);
 f=fixture();f.m->power_action=MP_POWER_SHUTDOWN;module_job_tick(f.m,99);response(&f,ECANCELED,0);
 f=fixture();f.m->apps[1].pid++;module_job_tick(f.m,99);response(&f,ECANCELED,0);
 f=fixture();int replacement[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_NONBLOCK,0,replacement));f.m->apps[1].fd=replacement[0];module_job_tick(f.m,99);char unused;assert(recv(replacement[1],&unused,1,0)<0&&errno==EAGAIN);response(&f,ECANCELED,0);close(replacement[0]);close(replacement[1]);
 f=fixture();deliver(&f,-1,0,good);module_job_tick(f.m,99);response(&f,EIO,0);
 f=fixture();fd=bytes(1);deliver(&f,fd,2,good);module_job_tick(f.m,99);response(&f,EIO,0);close(fd);
 f=fixture();fd=bytes(0);deliver(&f,fd,1,good);module_job_tick(f.m,99);response(&f,EIO,0);close(fd);
 f=fixture();struct mp_module_job_reply error={MP_MODULE_JOB_MAGIC,1,ENOENT,0};deliver(&f,-1,0,error);module_job_tick(f.m,99);response(&f,ENOENT,0);
 f=fixture();fd=bytes(1);deliver(&f,fd,1,error);module_job_tick(f.m,99);response(&f,EIO,0);close(fd);
 f=fixture();good.reserved=1;fd=bytes(1);deliver(&f,fd,1,good);module_job_tick(f.m,99);response(&f,EIO,0);close(fd);
 f=fixture();close(f.worker[1]);f.worker[1]=open("/dev/null",O_RDONLY);assert(f.worker[1]>=0);module_job_tick(f.m,99);response(&f,EIO,0);
 /* Fork only this synthetic fixture before any graphics initialization.
  * Production always uses posix_spawn/exec for the independent worker. */
 f=fixture();pid_t child=fork();assert(child>=0);if(!child){for(;;)pause();}
 f.m->module_job.pid=child;module_job_cancel(f.m,ECANCELED);
 int status;assert(waitpid(child,&status,0)==child&&WIFSIGNALED(status)&&WTERMSIG(status)==SIGKILL);
 assert(mp_session_child(f.m,child,status)&&!f.m->module_job.pid);response(&f,ECANCELED,0);
 puts("Module session: sealed-only replies, cancellation, deadlines, Power, stale process/connection, malformed descriptors and worker failure passed.");
 return 0;
}
