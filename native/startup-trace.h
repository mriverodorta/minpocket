/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_STARTUP_TRACE_H
#define MINPOCKET_STARTUP_TRACE_H
#if MP_STARTUP_DIAGNOSTICS
#include <fcntl.h>
#include <errno.h>
#include <stdio.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
#ifndef MP_STARTUP_TRACE_PATH
#define MP_STARTUP_TRACE_PATH "/run/minpocket-startup-phases"
#endif
static inline void mp_startup_trace(const char *phase)
{
 int saved_errno=errno;static int io_available=-1;
 if(io_available<0)io_available=!access("/proc/self/io",R_OK);
 struct timespec boot={0},cpu={0};struct rusage usage={0};
 clock_gettime(CLOCK_BOOTTIME,&boot);clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&cpu);getrusage(RUSAGE_SELF,&usage);
 char line[512];int n=snprintf(line,sizeof line,"%llu %ld %s cpu_ns=%llu major=%ld minor=%ld io_available=%d inblock512=%ld outblock512=%ld\n",
  (unsigned long long)boot.tv_sec*1000000000+boot.tv_nsec,(long)getpid(),phase,
  (unsigned long long)cpu.tv_sec*1000000000+cpu.tv_nsec,usage.ru_majflt,usage.ru_minflt,io_available,usage.ru_inblock,usage.ru_oublock);
 int fd=open(MP_STARTUP_TRACE_PATH,O_WRONLY|O_CREAT|O_APPEND|O_NOFOLLOW|O_CLOEXEC,0600);
 if(fd>=0){if(n>0&&(size_t)n<sizeof line)(void)write(fd,line,(size_t)n);close(fd);}
 else if(errno==EACCES&&n>0&&(size_t)n<sizeof line)(void)write(STDERR_FILENO,line,(size_t)n);
 errno=saved_errno;
}
static inline void mp_startup_trace_file(const char *phase,unsigned index,const char *name,unsigned long long bytes)
{
 int saved_errno=errno;char text[160];
 int n=snprintf(text,sizeof text,"%s index=%u name=%s bytes=%llu",phase,index,name,bytes);
 if(n>0&&(size_t)n<sizeof text)mp_startup_trace(text);
 errno=saved_errno;
}
#else
static inline void mp_startup_trace(const char *phase){(void)phase;}
static inline void mp_startup_trace_file(const char *phase,unsigned index,const char *name,unsigned long long bytes){(void)phase;(void)index;(void)name;(void)bytes;}
#endif
#endif
