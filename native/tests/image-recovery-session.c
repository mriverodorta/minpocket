/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "session/image-recovery-job.h"
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
extern char **environ;
struct mp_session {struct mp_image_recovery_job image_recovery;};
static char helper_path[4096],log_path[4096];static unsigned messages;
static uint64_t mp_session_now_ms(void){struct timespec t;assert(!clock_gettime(CLOCK_MONOTONIC,&t));return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;}
static void journal(struct mp_session *m,const char *topic,const char *text)
{assert(m&&!strcmp(topic,"runtime-images")&&text[0]);messages++;}
#define MP_IMAGE_RECOVERY_RUNNER helper_path
#define MP_IMAGE_RECOVERY_LOG log_path
#include "session/image-recovery-job.inc"
static int reap(struct mp_session *m)
{int status;pid_t pid=m->image_recovery.pid;assert(pid>0&&waitpid(pid,&status,0)==pid);image_recovery_reaped(m,status);return status;}
static unsigned fds(void){DIR *d=opendir("/proc/self/fd");assert(d);unsigned n=0;while(readdir(d))n++;closedir(d);return n;}
int main(int argc,char **argv)
{
 if(argc==2) {
  assert(!strcmp(argv[1],"recover-images"));
  const char *mode=getenv("MP_TEST_IMAGE_RECOVERY");assert(mode);
  if(!strcmp(mode,"busy"))return 75;
  if(!strcmp(mode,"failure"))return 1;
  if(!strcmp(mode,"hold")){alarm(5);for(;;)pause();}
  assert(!strcmp(mode,"ready"));return 0;
 }
 assert(argc==1&&geteuid()==0);unsigned before=fds(),checks=0;
 char directory[]="/tmp/mp-image-recovery-session-XXXXXX";assert(mkdtemp(directory));
 snprintf(log_path,sizeof log_path,"%s/log",directory);
 /* glibc tests exec themselves. An explicit-loader musl run supplies a
  * wrapper because /proc/self/exe then identifies its loader, not this ELF. */
 ssize_t n=readlink("/proc/self/exe",helper_path,sizeof helper_path-1);assert(n>0);helper_path[n]=0;
 const char *test_executable=getenv("MP_TEST_IMAGE_RECOVERY_EXEC");if(test_executable){assert(strlen(test_executable)<sizeof helper_path);strcpy(helper_path,test_executable);}
 struct mp_session m={0};assert(!setenv("MP_TEST_IMAGE_RECOVERY","ready",1));
 image_recovery_request(&m);assert(m.image_recovery.pid>0&&m.image_recovery.deadline>mp_session_now_ms());
 assert(WIFEXITED(reap(&m))&&!m.image_recovery.pid&&!m.image_recovery.waiting);checks++;
 assert(!setenv("MP_TEST_IMAGE_RECOVERY","busy",1));image_recovery_request(&m);assert(WEXITSTATUS(reap(&m))==75&&m.image_recovery.waiting);checks++;
 pid_t old=m.image_recovery.pid;image_recovery_tick(&m,UINT64_MAX);assert(m.image_recovery.pid==old&&m.image_recovery.waiting);checks++; /* No timer retry. */
 assert(!setenv("MP_TEST_IMAGE_RECOVERY","ready",1));image_recovery_request(&m);assert(m.image_recovery.pid>0&&!m.image_recovery.waiting);reap(&m);checks++;
 assert(!setenv("MP_TEST_IMAGE_RECOVERY","hold",1));image_recovery_request(&m);old=m.image_recovery.pid;
 image_recovery_request(&m);image_recovery_request(&m);assert(m.image_recovery.pid==old&&m.image_recovery.again);checks++;
 assert(!setenv("MP_TEST_IMAGE_RECOVERY","ready",1));assert(!kill(old,SIGKILL));int status=reap(&m);
 assert(WIFSIGNALED(status)&&m.image_recovery.pid>0&&m.image_recovery.pid!=old&&!m.image_recovery.again);reap(&m);checks++;
 assert(!setenv("MP_TEST_IMAGE_RECOVERY","hold",1));image_recovery_request(&m);old=m.image_recovery.pid;
 image_recovery_tick(&m,m.image_recovery.deadline-1);assert(m.image_recovery.deadline&&!m.image_recovery.timed_out);checks++;
 image_recovery_tick(&m,m.image_recovery.deadline);assert(!m.image_recovery.deadline&&m.image_recovery.timed_out&&m.image_recovery.pid==old);
 status=reap(&m);assert(WIFSIGNALED(status)&&WTERMSIG(status)==SIGKILL&&!m.image_recovery.pid&&!m.image_recovery.waiting);checks++;
 assert(!setenv("MP_TEST_IMAGE_RECOVERY","failure",1));image_recovery_request(&m);status=reap(&m);assert(WEXITSTATUS(status)==1&&!m.image_recovery.waiting);checks++;
 helper_path[0]=0;image_recovery_request(&m);assert(!m.image_recovery.pid&&m.image_recovery.waiting);checks++;
 assert(messages>=4&&!unlink(log_path)&&!rmdir(directory)&&fds()==before);
 printf("PASS actual session image-recovery worker: %u real exec/coalescing/busy-event/deadline/reap/failure/FD controls; no timer scans.\n",checks);
 return 0;
}
