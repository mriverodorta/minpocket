/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "shutdown-storage.h"
#include "shutdown-trace.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#define STORAGE "/var/lib/minpocket/applications"
#if MP_SHUTDOWN_DIAGNOSTICS
static int observed_mount(const char *source,const char *target,const char *type,unsigned long flags,const void *data)
{
 int readonly=!!(flags&MS_RDONLY);mp_shutdown_trace(readonly?"mount_ro_begin":"mount_rw_begin",0,0);
 int result=mount(source,target,type,flags,data),error=result?errno:0;
 mp_shutdown_trace(readonly?"mount_ro_end":"mount_rw_end",result,error);return result;
}
#define MP_SHUTDOWN_MOUNT observed_mount
#else
#define MP_SHUTDOWN_MOUNT mount
#endif
static int writable(void)
{return MP_SHUTDOWN_MOUNT(NULL,STORAGE,NULL,MS_REMOUNT|MS_NOSUID|MS_NODEV|MS_NOATIME,"errors=remount-ro");}
int mp_shutdown_storage_worker(void)
{
 struct statfs fs;struct statvfs status;char result='E';
 mp_shutdown_trace("worker_begin",0,0);
 if(geteuid()||statfs(STORAGE,&fs)||(unsigned long)fs.f_type!=0xef53UL||statvfs(STORAGE,&status))goto unchanged;
 mp_shutdown_trace("worker_preconditions",fs.f_type,status.f_flag);
 /* Preserve a filesystem which the kernel or administrator already made RO. */
 if(status.f_flag&ST_RDONLY){result='N';goto unchanged;}
 if(MP_SHUTDOWN_MOUNT(NULL,STORAGE,NULL,MS_REMOUNT|MS_RDONLY|MS_NOSUID|MS_NODEV|MS_NOATIME,"errors=remount-ro"))goto unchanged;
 /* The guard exists only after our successful transition. If the coordinator
  * dies during a failed shutdown, it restores the original writable mode. */
 pid_t guard=fork();
 mp_shutdown_trace("guard_fork",guard,guard<0?errno:0);
 if(guard<0){(void)writable();goto unchanged;}
 if(!guard){close(3);sleep(5);int restored=writable();_exit(restored?1:0);}
 result='R';
 mp_shutdown_trace("worker_result",result,0);
 if(send(3,&result,1,MSG_NOSIGNAL)==1){
  char command;ssize_t n;do n=recv(3,&command,1,0);while(n<0&&errno==EINTR);
 }
 int restored=writable();kill(guard,SIGKILL);while(waitpid(guard,NULL,0)<0&&errno==EINTR){}
 mp_shutdown_trace("worker_finished",restored,0);
 return restored?1:0;
unchanged:
 mp_shutdown_trace("worker_unchanged_result",result,errno);
 (void)send(3,&result,1,MSG_NOSIGNAL);return 0;
}
int mp_shutdown_storage_ready(struct mp_shutdown_storage *s,uint64_t now,int emergency)
{
 if(emergency){mp_shutdown_trace("coordinator_bypass",now,0);return 1;}
 if(s->ready)return 1;
 if(!s->started){
  s->started=1;s->fd=-1;s->deadline=now+500;
  int pair[2];if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair)){mp_shutdown_trace("coordinator_socket_failed",-1,errno);s->ready=1;return 1;}
  pid_t pid=fork();if(pid<0){mp_shutdown_trace("coordinator_fork_failed",-1,errno);close(pair[0]);close(pair[1]);s->ready=1;return 1;}
  if(!pid){
   if(dup2(pair[1],3)<0||fcntl(3,F_SETFD,0))_exit(126);
   if(syscall(SYS_close_range,4u,~0u,0)&&errno==ENOSYS)for(int fd=4;fd<1024;fd++)close(fd);
   char *const args[]={"minpocket-storage-finish","--shutdown-storage-worker",NULL};execv("/proc/self/exe",args);_exit(127);
  }
  close(pair[1]);s->fd=pair[0];
  mp_shutdown_trace("coordinator_worker_spawned",pid,s->deadline);
 }
 char result;ssize_t n=recv(s->fd,&result,1,MSG_DONTWAIT);
 if(n>=0||(n<0&&errno!=EAGAIN&&errno!=EINTR)||now>=s->deadline){
  mp_shutdown_trace("coordinator_receive",n,n==1?(unsigned char)result:(n<0?errno:0));
  if(now>=s->deadline)mp_shutdown_trace("coordinator_deadline",now,s->deadline);
  s->ready=1;
 }
 return s->ready;
}
void mp_shutdown_storage_restore(struct mp_shutdown_storage *s)
{
 mp_shutdown_trace("coordinator_restore",s->started,s->fd);
 if(s->started&&s->fd>=0){char command='W';(void)send(s->fd,&command,1,MSG_NOSIGNAL|MSG_DONTWAIT);close(s->fd);}
 *s=(struct mp_shutdown_storage){.fd=-1};
}

/* Games first: /media/Data/Roms and /Bios are binds of it. Per-mount flags are restated so the
 * remount keeps nosuid/nodev/noexec while it lives. exFAT refuses a remount whose uid/gid/masks
 * differ from the mount (exfat_reconfigure -> -EINVAL), so exFAT volumes restate their options. */
#ifndef MS_LAZYTIME
#define MS_LAZYTIME (1<<25)
#endif
#define MP_SHUTDOWN_EXFAT_OPTIONS "uid=2000,gid=2000,umask=0007"
static const struct {const char *path;unsigned long flags;} sealed_volumes[]={
 {"/media/Games",MS_NOSUID|MS_NODEV|MS_NOEXEC},
 {"/media/Data",MS_NOSUID|MS_NODEV|MS_NOEXEC|MS_NOATIME|MS_LAZYTIME}, /* as mounted (asset-platform.c) */
};
static const char *seal_options(unsigned long type){return type==0x2011bab0UL?MP_SHUTDOWN_EXFAT_OPTIONS:NULL;}
static unsigned long sealed_types[sizeof sealed_volumes/sizeof sealed_volumes[0]];
unsigned mp_shutdown_storage_seal(void)
{
 unsigned sealed=0;
 for(unsigned i=0;i<sizeof sealed_volumes/sizeof sealed_volumes[0];i++){
  struct statfs fs;struct statvfs status;const char *path=sealed_volumes[i].path;
  if(statfs(path,&fs)||statvfs(path,&status)||(status.f_flag&ST_RDONLY))continue;
  unsigned long type=(unsigned long)fs.f_type;
  if(type!=0x2011bab0UL&&type!=0xef53UL)continue;
  int result=MP_SHUTDOWN_MOUNT(NULL,path,NULL,MS_REMOUNT|MS_RDONLY|sealed_volumes[i].flags,seal_options(type));
  mp_shutdown_trace("seal_volume",i,result?errno:0);
  if(!result){sealed|=1u<<i;sealed_types[i]=type;}
 }
 return sealed;
}
void mp_shutdown_storage_unseal(unsigned sealed)
{
 for(int i=(int)(sizeof sealed_volumes/sizeof sealed_volumes[0])-1;i>=0;i--)
  if(sealed&(1u<<i))(void)MP_SHUTDOWN_MOUNT(NULL,sealed_volumes[i].path,NULL,MS_REMOUNT|sealed_volumes[i].flags,seal_options(sealed_types[i]));
}
