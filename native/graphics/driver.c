/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "driver.h"
#include "runtime.h"
#include "../cache-slot.h"
#include <errno.h>
#include <sys/mount.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define WORKER_LIMIT_MS 15000

static int state=MP_GRAPHICS_DRIVER_ABSENT;
static pid_t worker;
static uint64_t deadline;

static uint64_t boot_ms(void)
{struct timespec t;clock_gettime(CLOCK_BOOTTIME,&t);return (uint64_t)t.tv_sec*1000+(uint64_t)t.tv_nsec/1000000;}

/* Ready only as a root-owned regular file of the installed size on a read-only filesystem (the cache slot; a slot
 * built on the device keeps 0644 modes). */
static int installed(void)
{
 const struct mp_graphics_paths *g=mp_graphics_paths();if(!g)return 0;
 struct stat bound,file;struct statvfs fs;
 if(lstat(g->driver_file,&bound)||stat(g->installed,&file))return 0;
 int readonly=!statvfs(g->driver_file,&fs)&&(fs.f_flag&ST_RDONLY);
 return S_ISREG(bound.st_mode)&&!bound.st_uid&&readonly&&bound.st_size==file.st_size&&bound.st_size>0;
}
static void record(const char *message)
{
 int fd=open(MP_GRAPHICS_DRIVER_PARENT "/state",O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0644);
 if(fd>=0){dprintf(fd,"%s boot_ms=%llu\n",message,(unsigned long long)boot_ms());close(fd);}
}

int mp_graphics_driver_tick(uint64_t now)
{
 if(state==MP_GRAPHICS_DRIVER_READY||state==MP_GRAPHICS_DRIVER_FAILED)return state;
 if(state==MP_GRAPHICS_DRIVER_RUNNING){
  int status=0;pid_t done=waitpid(worker,&status,WNOHANG);
  if(done==worker||(done<0&&errno==ECHILD)){
   /* Root's general reaper may collect the worker first; the file decides. */
   worker=0;state=installed()?MP_GRAPHICS_DRIVER_READY:MP_GRAPHICS_DRIVER_FAILED;
   record(state==MP_GRAPHICS_DRIVER_READY?"ready":"failed");
  }else if(now>=deadline){
   kill(worker,SIGKILL);(void)waitpid(worker,NULL,0);worker=0;
   state=installed()?MP_GRAPHICS_DRIVER_READY:MP_GRAPHICS_DRIVER_FAILED;record("timed-out");
  }
  return state;
 }
 if(installed()){state=MP_GRAPHICS_DRIVER_READY;return state;} /* Root restart, same boot */
 /* The application store is not mounted yet, or no graphics runtime is installed. */
 const struct mp_graphics_paths *g=mp_graphics_paths();
 if(!g||access(g->installed,R_OK))return state;
 pid_t pid=fork();
 if(pid<0){state=MP_GRAPHICS_DRIVER_FAILED;return state;}
 if(!pid){
  int null=open("/dev/null",O_RDWR|O_CLOEXEC);
  if(null>=0){(void)dup2(null,0);(void)dup2(null,1);(void)dup2(null,2);}
  if(syscall(SYS_close_range,3u,~0u,0)&&errno==ENOSYS)for(int fd=3;fd<1024;fd++)close(fd);
  char *const args[]={"minpocket-graphics-driver","--graphics-driver-worker",NULL};
  execv("/proc/self/exe",args);_exit(127);
 }
 worker=pid;deadline=now+WORKER_LIMIT_MS;state=MP_GRAPHICS_DRIVER_RUNNING;
 return state;
}

static void log_line(const char *format,...) __attribute__((format(printf,1,2)));
static void log_line(const char *format,...)
{
 int log=open(MP_GRAPHICS_DRIVER_PARENT "/driver.log",O_WRONLY|O_CREAT|O_APPEND|O_NOFOLLOW|O_CLOEXEC,0644);if(log<0)return;
 va_list a;va_start(a,format);vdprintf(log,format,a);va_end(a);close(log);
}
/* Cache slot: the active EROFS slot is mounted once; its graphics lib directory is bound read-only
 * at the driver directory, the path the compositor and RetroArch look for first.
 * Pages load lazily and stay evictable instead of holding the whole driver in tmpfs. */
static int bind_cache(const struct mp_graphics_paths *g,uint64_t begin)
{
 int error=mp_cache_slot_mount();char cached_file[256];snprintf(cached_file,sizeof cached_file,"%s/libmali.so.1",g->cache_lib);
 if(error==ENOENT)return error; /* No cache partition: clients use the installed driver. */
 struct stat cached,file;
 if(!error&&(stat(cached_file,&cached)||stat(g->installed,&file)||cached.st_size!=file.st_size))error=ESTALE;
 if(!error&&mount(g->cache_lib,g->driver_dir,NULL,MS_BIND,NULL))error=errno;
 if(!error&&!installed()){(void)umount2(g->driver_dir,MNT_DETACH);error=EBADF;}
 log_line("release=%s mode=cache slot=%c begin_ms=%llu mounted_ms=%llu result=%s errno=%d\n",g->release,
  error==ENOENT?'-':mp_cache_slot_mounted()?mp_cache_slot_mounted():'-',(unsigned long long)begin,(unsigned long long)boot_ms(),error?"failed":"ok",error);
 return error;
}

int mp_graphics_driver_worker(void)
{
 uint64_t begin=boot_ms();
 const struct mp_graphics_paths *g=mp_graphics_paths();if(!g)return 1;
 if(mkdir(MP_GRAPHICS_DRIVER_PARENT,0755)&&errno!=EEXIST)return 1;
 if(mkdir(g->driver_dir,0755)&&errno!=EEXIST)return 1;
 struct stat dir_st;
 if(lstat(g->driver_dir,&dir_st)||!S_ISDIR(dir_st.st_mode)||dir_st.st_uid||(dir_st.st_mode&0022))return 1;
 return bind_cache(g,begin)?1:0;
}
