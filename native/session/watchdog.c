/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "protocol.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/watchdog.h>
#include <poll.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <sys/reboot.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
static uint64_t now_ms(void)
{struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;}
int main(void)
{
 if(syscall(SYS_close_range,4u,~0u,0)&&errno==ENOSYS)for(int i=4;i<1024;i++)close(i);
 int watchdog=-1,timeout=30,faulted=0;uint64_t last=now_ms(),next=0;unsigned beats=0;
 for(;;){
  struct pollfd channel={3,POLLIN,0};poll(&channel,1,1000);
  struct mp_packet p;ssize_t n;
  while((n=recv(3,&p,sizeof p,MSG_DONTWAIT|MSG_TRUNC))>0)
   if(n==(ssize_t)MP_PACKET_HEADER&&p.magic==MP_SESSION_MAGIC&&p.type==MP_WATCHDOG_BEAT&&!faulted){last=now_ms();++beats;}
  uint64_t now=now_ms();
  if(now-last>15000){
   /* Stop feeding hardware when the launcher stops making progress. */
   if(!faulted){faulted=1;mount(NULL,"/media/Data",NULL,MS_REMOUNT|MS_RDONLY|MS_NOSUID|MS_NODEV|MS_NOEXEC,NULL);}
   int fd=open("/run/minpocket-watchdog-fault",O_WRONLY|O_CREAT|O_TRUNC,0600);
   if(fd>=0){const char reason[]="Launcher heartbeat expired\n";ssize_t ignored=write(fd,reason,sizeof reason-1);(void)ignored;close(fd);}
   if(watchdog<0||now-last>15000+(uint64_t)timeout*1000)reboot(RB_AUTOBOOT);
   continue;
  }
  if(watchdog<0&&beats){
   watchdog=open("/dev/watchdog0",O_WRONLY|O_CLOEXEC);
   if(watchdog>=0){ioctl(watchdog,WDIOC_SETTIMEOUT,&timeout);ioctl(watchdog,WDIOC_GETTIMEOUT,&timeout);}
  }
  if(watchdog>=0)ioctl(watchdog,WDIOC_KEEPALIVE,0);
  if(now>=next){
   next=now+1000;FILE *f=fopen("/run/minpocket-watchdog.json.tmp","w");
   if(f){fprintf(f,"{\"hardware\":%s,\"timeout_s\":%d,\"heartbeat_age_ms\":%llu,\"beats\":%u}\n",watchdog>=0?"true":"false",timeout,(unsigned long long)(now-last),beats);if(!fclose(f))rename("/run/minpocket-watchdog.json.tmp","/run/minpocket-watchdog.json");}
  }
 }
}
