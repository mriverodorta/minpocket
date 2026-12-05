/* SPDX-License-Identifier: GPL-2.0-only */
/* One disposable preparation worker system-wide. Never read/hash optional
 * module bytes on the session/input/render thread. */
#ifndef MP_MODULE_RUNNER
#define MP_MODULE_RUNNER MP_PLATFORM_COMMAND
#endif
static void module_job_finish(struct mp_session *m,int error,int fd)
{
 struct mp_module_job *job=&m->module_job;
 if(!job->pending)return;
 struct mp_packet reply={.magic=MP_SESSION_MAGIC,.version=MP_SESSION_VERSION,
  .type=MP_APP_FILE_RESULT,.a=(int32_t)job->request,.b=error};
 struct iovec iov={&reply,MP_PACKET_HEADER};
 char control[CMSG_SPACE(sizeof(int))]={0};
 struct msghdr message={.msg_iov=&iov,.msg_iovlen=1};
 if(fd>=0){message.msg_control=control;message.msg_controllen=sizeof control;struct cmsghdr *c=CMSG_FIRSTHDR(&message);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(sizeof(int));memcpy(CMSG_DATA(c),&fd,sizeof fd);}
 /* The duplicate refers to the original requesting connection. Never send a
  * late result through a replacement SDK connection or reused app slot. */
 (void)sendmsg(job->client,&message,MSG_DONTWAIT|MSG_NOSIGNAL);
 close(job->client);close(job->channel);job->client=job->channel=-1;
 job->pending=0;job->deadline=0;
}
static void module_job_cancel(struct mp_session *m,int error)
{
 if(!m||!m->module_job.pending)return;
 module_job_finish(m,error,-1);
 if(m->module_job.pid>0)kill(m->module_job.pid,SIGKILL);
}
static int module_job_connection(struct mp_session *m)
{
 struct mp_module_job *job=&m->module_job;
 if(!job->slot||job->slot>=m->count)return 0;
 struct app *a=&m->apps[job->slot];
 struct stat old,current;
 return a->pid==job->app_pid&&a->fd>=0&&a->state!=MP_APP_STOPPING&&
  !fstat(job->client,&old)&&!fstat(a->fd,&current)&&old.st_dev==current.st_dev&&old.st_ino==current.st_ino;
}
static void module_job_tick(struct mp_session *m,uint64_t now)
{
 struct mp_module_job *job=&m->module_job;
 if(!job->pending)return;
 if(m->power_action||!module_job_connection(m)){module_job_cancel(m,ECANCELED);return;}
 if(now>=job->deadline){module_job_cancel(m,ETIMEDOUT);return;}
 struct mp_module_job_reply reply={0};
 int fds[4],count=0;
 char control[CMSG_SPACE(sizeof fds)]={0};
 struct iovec iov={&reply,sizeof reply};
 struct msghdr message={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control,.msg_controllen=sizeof control};
 ssize_t bytes=recvmsg(job->channel,&message,MSG_DONTWAIT|MSG_TRUNC|MSG_CMSG_CLOEXEC);
 if(bytes<0&&(errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR))return;
 for(struct cmsghdr *c=CMSG_FIRSTHDR(&message);bytes>=0&&c;c=CMSG_NXTHDR(&message,c))
  if(c->cmsg_level==SOL_SOCKET&&c->cmsg_type==SCM_RIGHTS){
   size_t n=(c->cmsg_len-CMSG_LEN(0))/sizeof(int);int *received=(int *)CMSG_DATA(c);
   for(size_t i=0;i<n;i++)if(count<4)fds[count++]=received[i];else close(received[i]);
  }
 int valid=bytes==(ssize_t)sizeof reply&&!(message.msg_flags&(MSG_TRUNC|MSG_CTRUNC))&&
  reply.magic==MP_MODULE_JOB_MAGIC&&reply.version==1&&!reply.reserved&&
  reply.error>=0&&reply.error<=4095&&count==(reply.error?0:1);
 if(valid&&!reply.error){
  struct stat st;int seals=F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL;
  valid=!fstat(fds[0],&st)&&S_ISREG(st.st_mode)&&st.st_uid==0&&st.st_size>0&&
   (uint64_t)st.st_size<=16u*1024u*1024u&&fcntl(fds[0],F_GET_SEALS)==seals;
 }
 if(valid)module_job_finish(m,reply.error,reply.error?-1:fds[0]);
 else module_job_cancel(m,EIO);
 for(int i=0;i<count;i++)close(fds[i]);
}
static int service_module(void *context,unsigned slot,uint32_t request,const char *key,int cancel)
{
 struct mp_session *m=context;struct mp_module_job *job=&m->module_job;
 if(!slot||slot>=m->count||!m->apps[slot].installed||!m->apps[slot].pid||m->apps[slot].fd<0)return EACCES;
 if(cancel){
  if(!job->pending||job->slot!=slot||job->request!=request||!module_job_connection(m))return ENOENT;
  module_job_cancel(m,ECANCELED);return 0;
 }
 if(m->power_action)return ECANCELED;
 if(job->pid||job->pending)return EBUSY;
 int pair[2];if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0,pair))return errno;
 int channel=fcntl(pair[1],F_DUPFD_CLOEXEC,10),client=fcntl(m->apps[slot].fd,F_DUPFD_CLOEXEC,10);
 if(channel<0||client<0){int error=errno;if(channel>=0)close(channel);if(client>=0)close(client);close(pair[0]);close(pair[1]);return error;}
 posix_spawn_file_actions_t actions;posix_spawn_file_actions_init(&actions);
 int error=posix_spawn_file_actions_adddup2(&actions,channel,3);
 if(!error)error=posix_spawn_file_actions_addopen(&actions,0,"/dev/null",O_RDONLY,0);
 if(!error)error=posix_spawn_file_actions_addopen(&actions,1,"/dev/null",O_WRONLY,0);
 if(!error)error=posix_spawn_file_actions_adddup2(&actions,1,2);
 char *args[]={"minpocket-appctl","export-module",
  m->apps[slot].package.id,m->apps[slot].package.version,(char *)key,"3",NULL};
 pid_t pid=0;
 if(!error)error=posix_spawn(&pid,MP_MODULE_RUNNER,&actions,NULL,args,environ);
 posix_spawn_file_actions_destroy(&actions);close(channel);close(pair[1]);
 if(error){close(pair[0]);close(client);return error;}
 *job=(struct mp_module_job){.pid=pid,.app_pid=m->apps[slot].pid,.slot=slot,
  .request=request,.channel=pair[0],.client=client,.pending=1,
  .deadline=mp_session_now_ms()+MP_MODULE_JOB_TIMEOUT_MS};
 return 0;
}
