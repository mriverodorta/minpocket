/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "ui-performance.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#ifndef MP_UI_CPU_POLICY
#define MP_UI_CPU_POLICY "/sys/devices/system/cpu/cpufreq/policy0/scaling_min_freq"
#endif
#ifndef MP_UI_GPU_POLICY
#define MP_UI_GPU_POLICY "/sys/class/devfreq/fde60000.gpu/min_freq"
#endif
#ifndef MP_UI_CPU_MAX_POLICY
#define MP_UI_CPU_MAX_POLICY "/sys/devices/system/cpu/cpufreq/policy0/scaling_max_freq"
#endif
#ifndef MP_UI_CPU_LOCK
#define MP_UI_CPU_LOCK "/run/minpocket-ui-cpu.lock"
#endif
#ifndef MP_UI_QOS_LEASE
#define MP_UI_QOS_LEASE 0
#endif
#ifndef MP_UI_CPU_CONTROL
#define MP_UI_CPU_CONTROL "/proc/minpocket_ui_boost"
#endif
#ifndef MP_UI_GPU_CONTROL
#define MP_UI_GPU_CONTROL "/proc/minpocket_gpu_boost"
#endif
static int channel=-1;
static pid_t worker_pid;
static int hinted;
static volatile sig_atomic_t stopping;
static void stop(int number){(void)number;stopping=1;}
static uint64_t milliseconds(void){struct timespec t;clock_gettime(CLOCK_BOOTTIME,&t);return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;}
static unsigned read_policy(const char *path){char b[32];int fd=open(path,O_RDONLY|O_CLOEXEC);if(fd<0)return 0;ssize_t n=read(fd,b,sizeof b-1);close(fd);if(n<=0)return 0;b[n]=0;char *end;unsigned long v=strtoul(b,&end,10);return end!=b&&v<=1000000000?(unsigned)v:0;}
#if MP_UI_QOS_LEASE != 2
static int write_policy(const char *path,unsigned floor){char b[32];int n=snprintf(b,sizeof b,"%u\n",floor);int fd=open(path,O_WRONLY|O_CLOEXEC);if(fd<0)return -1;int ok=write(fd,b,(size_t)n)==n;close(fd);return ok?0:-1;}
#endif
#if !MP_UI_QOS_LEASE
static unsigned read_floor(void){return read_policy(MP_UI_CPU_POLICY);}
static int write_floor(unsigned floor){return write_policy(MP_UI_CPU_POLICY,floor);}
#endif
static unsigned startup_floor(void)
{
 /* All four MP1 CPUs share policy0. Never raise its maximum or replace the
  * governor: the policy maximum retains administrator and thermal limits. */
 unsigned maximum=read_policy(MP_UI_CPU_MAX_POLICY);
 return maximum>=400000&&maximum<=3000000?maximum:1800000;
}
#if MP_UI_QOS_LEASE != 2
static void restore_gpu(unsigned original){if(original&&read_policy(MP_UI_GPU_POLICY)==400000000)(void)write_policy(MP_UI_GPU_POLICY,original);}
#endif
#if MP_UI_QOS_LEASE == 2
#include "ui-gpu-lease.inc"
#elif MP_UI_QOS_LEASE
#include "ui-cpu-lease.inc"
#else
int mp_ui_performance_worker(void)
{
 if(geteuid())return 1;
 prctl(PR_SET_NAME,"minpocket-ui-cpu",0,0,0);
 int lock=open(MP_UI_CPU_LOCK,O_RDWR|O_CREAT|O_CLOEXEC,0600);
 if(lock<0||flock(lock,LOCK_EX))return 1;
 struct sigaction action={.sa_handler=stop};sigemptyset(&action.sa_mask);sigaction(SIGTERM,&action,NULL);sigaction(SIGINT,&action,NULL);sigaction(SIGHUP,&action,NULL);
 unsigned original=0,gpu_original=0,active_floor=0;int active=0,gpu_active=0;uint64_t expires=0,handoff_until=0;
 while(!stopping){
  uint64_t now=milliseconds();
  if((active||gpu_active)&&now>=expires){if(active&&read_floor()==active_floor)(void)write_floor(original);active=0;if(gpu_active)restore_gpu(gpu_original);gpu_active=0;handoff_until=0;}
  struct pollfd p={3,POLLIN,0};int timeout=(active||gpu_active)?(int)(expires-now):-1;
  int ready=poll(&p,1,timeout);if(ready<0){if(errno==EINTR)continue;break;}
  if(!ready)continue;
  if(p.revents&(POLLHUP|POLLERR|POLLNVAL))break;
  unsigned char bytes[64];ssize_t n=recv(3,bytes,sizeof bytes,MSG_DONTWAIT);
  if(n<=0){if(n<0&&(errno==EAGAIN||errno==EINTR))continue;break;}
  now=milliseconds();
  /* Idle ends a navigation or startup boost at once; a handoff boost runs its full time. */
  if(!bytes[0]){if(now<handoff_until)continue;if(active&&read_floor()==active_floor)(void)write_floor(original);active=0;if(gpu_active)restore_gpu(gpu_original);gpu_active=0;continue;}
  unsigned target=bytes[0]>=2?startup_floor():1104000;
  if(bytes[0]==3)handoff_until=now+2000;
  else if(now<handoff_until)target=active_floor>target?active_floor:target; /* never lower a running handoff boost */
  if(active&&active_floor!=target&&read_floor()==active_floor&&!write_floor(target))active_floor=target;
  if(!active){original=read_floor();if(original&&original<target&&!write_floor(target)){active=1;active_floor=target;}}
  if(!gpu_active){gpu_original=read_policy(MP_UI_GPU_POLICY);if(gpu_original&&gpu_original<400000000&&!write_policy(MP_UI_GPU_POLICY,400000000))gpu_active=1;}
  if(active||gpu_active){uint64_t until=milliseconds()+350;if(handoff_until>until)until=handoff_until;if(until>expires)expires=until;}
 }
 if(active&&read_floor()==active_floor)(void)write_floor(original);
 if(gpu_active)restore_gpu(gpu_original);
 close(lock);return 0;
}
#endif
static int start_worker(void)
{
 int pair[2];if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair))return -1;
 pid_t child=fork();if(child<0){close(pair[0]);close(pair[1]);return -1;}
 if(!child){
  if(dup2(pair[1],3)<0)_exit(1);
  if(fcntl(3,F_SETFD,0)<0)_exit(1);
  if(syscall(SYS_close_range,4u,~0u,0)&&errno==ENOSYS)for(int fd=4;fd<1024;fd++)close(fd);
  char *const args[]={"minpocket-ui-cpu","--ui-cpu-worker",NULL};
  execv("/proc/self/exe",args);_exit(1);
 }
 close(pair[1]);channel=pair[0];worker_pid=child;return 0;
}
void mp_ui_performance_prepare(void)
{
 if(channel<0)(void)start_worker();
}
static void hint(unsigned char value)
{
 if(channel<0&&start_worker())return;
 hinted=1;
 if(send(channel,&value,1,MSG_NOSIGNAL|MSG_DONTWAIT)<0&&(errno==EPIPE||errno==ECONNRESET)){
  close(channel);channel=-1;
  if(!start_worker())(void)send(channel,&value,1,MSG_NOSIGNAL|MSG_DONTWAIT);
 }
}
void mp_ui_performance_hint(void){hint(1);}
void mp_ui_performance_startup_hint(void){hint(2);}
void mp_ui_performance_handoff_hint(void){hint(3);}
void mp_ui_performance_idle(void)
{
 if(channel<0||!hinted)return;
 hinted=0;unsigned char value=0;
 (void)send(channel,&value,1,MSG_NOSIGNAL|MSG_DONTWAIT);
}
