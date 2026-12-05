/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_SHUTDOWN_TRACE_H
#define MINPOCKET_SHUTDOWN_TRACE_H
#ifndef MP_SHUTDOWN_DIAGNOSTICS
#define MP_SHUTDOWN_DIAGNOSTICS 0
#endif
#if MP_SHUTDOWN_DIAGNOSTICS
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifndef MP_SHUTDOWN_TRACE_PATH
#define MP_SHUTDOWN_TRACE_PATH "/run/minpocket-shutdown-trace"
#endif
/* Diagnostic only. Values are phase-specific, never owner paths or content.
 * One append is bounded; preserve errno and never change shutdown policy. */
static inline void mp_shutdown_trace(const char *phase,long long value,long long detail)
{
 int saved=errno;if(geteuid()){errno=saved;return;}
 struct timespec t={0};clock_gettime(CLOCK_BOOTTIME,&t);
 char line[192];int n=snprintf(line,sizeof line,"%llu %ld %s value=%lld detail=%lld\n",
  (unsigned long long)t.tv_sec*1000000000+t.tv_nsec,(long)getpid(),phase,value,detail);
 int fd=open(MP_SHUTDOWN_TRACE_PATH,O_WRONLY|O_CREAT|O_APPEND|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK,0600);
 if(fd>=0){struct stat st;
  if(n>0&&(size_t)n<sizeof line&&!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==0&&st.st_nlink==1&&!(st.st_mode&077)&&st.st_size>=0&&st.st_size<=32768-n)(void)write(fd,line,(size_t)n);
  close(fd);
 }errno=saved;
}
#else
/* Erase arguments too: disabled diagnostics must not evaluate extra queries. */
#define mp_shutdown_trace(...) ((void)0)
#endif
#endif
