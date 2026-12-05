/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "service.h"
#include "protocol.h"
#include "runtime.h"
#include "driver.h"
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
static pid_t worker;
static int pidfd=-1;
static uint64_t retry;static int ready;
static void state(const char *message){struct timespec t;clock_gettime(CLOCK_BOOTTIME,&t);FILE *f=fopen("/run/minpocket-gpu-service","w");if(f){fprintf(f,"%s pid=%d boot_ms=%lld\n",message,(int)worker,(long long)t.tv_sec*1000+t.tv_nsec/1000000);fclose(f);}}
int mp_graphics_tick(uint64_t now){
 if(worker){
  struct pollfd p={pidfd,POLLIN,0};
  if(pidfd>=0&&!poll(&p,1,0)){struct stat st;if(!ready&&!lstat(GP_SOCKET,&st)&&S_ISSOCK(st.st_mode)){ready=1;state("Ready");return 1;}return 0;}
  if(pidfd<0&&(!kill(worker,0)||errno==EPERM))return 0;
  (void)waitpid(worker,NULL,WNOHANG);if(pidfd>=0)close(pidfd);pidfd=-1;worker=0;ready=0;retry=now+1000;state("Restart pending");
 }
 /* Wait for the per-boot RAM copy of the driver; absent or failed uses the installed file. */
 int driver=mp_graphics_driver_tick(now);
 if(driver==MP_GRAPHICS_DRIVER_RUNNING)return 0;
 if(now<retry)return 0;
 retry=now+1000;
 const struct mp_graphics_paths *g=mp_graphics_paths();if(!g)return 0;
 /* glibc: only the shared runtime at /usr/lib/glibc (T023), searched first so no other copy can load; not mounted yet
  * means try again in a second. */
 const char *loader=MP_GLIBC_LOADER,*binary=g->binary;if(!mp_glibc_ready()||access(binary,X_OK))return 0;
 char library_path[1536];if(driver==MP_GRAPHICS_DRIVER_READY)snprintf(library_path,sizeof library_path,MP_GLIBC_ROOT ":%s:%s",g->driver_dir,g->lib);else snprintf(library_path,sizeof library_path,MP_GLIBC_ROOT ":%s",g->lib);
 (void)unlink(GP_SOCKET);pid_t parent=getpid();worker=fork();
 if(worker<0){worker=0;state("Start failed; CPU fallback");return 0;}
 if(!worker){
  if(prctl(PR_SET_PDEATHSIG,SIGKILL)||getppid()!=parent)_exit(1);
  int log=open("/run/minpocket-gpu-worker.log",O_WRONLY|O_CREAT|O_APPEND|O_CLOEXEC,0600);
  if(log>=0){(void)dup2(log,STDOUT_FILENO);(void)dup2(log,STDERR_FILENO);if(log>2)close(log);}
  int input=open("/dev/null",O_RDONLY|O_CLOEXEC);if(input>=0){(void)dup2(input,STDIN_FILENO);if(input>2)close(input);}
  execl(loader,loader,"--library-path",library_path,binary,(char *)NULL);_exit(127);
 }
 pidfd=(int)syscall(SYS_pidfd_open,worker,0);state("Starting after display milestones");return 0;
}
