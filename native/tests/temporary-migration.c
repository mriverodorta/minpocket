/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#if !defined(MP_TMP_FIXTURE_WORK) || !defined(MP_TMP_FIXTURE_DATA) || !defined(MP_TMP_FIXTURE_STORE)
#error "Explicit synthetic fixture roots are required"
#endif
#ifndef MP_STARTUP_DIAGNOSTICS
#define MP_STARTUP_DIAGNOSTICS 0
#endif
#include "../library-paths.h"
/* Override only this fixture after the production header's include guard.
 * Do not make owner library roots configurable in production. */
#undef MP_DATA_ROOT
#define MP_DATA_ROOT MP_TMP_FIXTURE_DATA
#define MP_APP_STORE MP_TMP_FIXTURE_STORE
static FILE *fixture_fopen(const char *,const char *);
static int fixture_stat(const char *,struct stat *);
static int fixture_mount(const char *,const char *,const char *,unsigned long,const void *);
static int fixture_syncfs(int);
static int fixture_rmdir(const char *);
static pid_t fixture_waitpid(pid_t,int *,int);
#if MP_STARTUP_DIAGNOSTICS
static pid_t fixture_wait4(pid_t,int *,int,struct rusage *);
#define wait4(a,b,c,d) fixture_wait4(a,b,c,d)
#endif
#define waitpid(a,b,c) fixture_waitpid(a,b,c)
#define fopen(name,mode) fixture_fopen(name,mode)
#define stat(name,out) fixture_stat(name,out)
#define mount(a,b,c,d,e) fixture_mount(a,b,c,d,e)
#define syncfs(fd) fixture_syncfs(fd)
#define rmdir(name) fixture_rmdir(name)
#define main fixture_unused_platform_main
#include "../apps/platform/appctl.c"
#undef main
#undef fopen
#undef stat
#undef mount
#undef syncfs
#undef rmdir
#undef waitpid
#if MP_STARTUP_DIAGNOSTICS
#undef wait4
#endif

static const char *fixture_case;
static unsigned fixture_system_bound,fixture_data_bound,fixture_wrong_source;
static unsigned fixture_sync_calls,fixture_mount_calls,fixture_completed;
static unsigned fixture_probe_used;
static unsigned fixture_before_fds;
static unsigned fixture_wait_interrupted;
static unsigned fixture_fds(void)
{
 DIR *dir=opendir("/proc/self/fd");assert(dir);unsigned count=0;struct dirent *entry;
 while((entry=readdir(dir)))if(entry->d_name[0]!='.')count++;
 assert(!closedir(dir));return count;
}
static void fixture_mark(const char *file)
{
 int fd=open(file,O_WRONLY|O_CREAT|O_APPEND|O_CLOEXEC,0600);assert(fd>=0);
 assert(write(fd,"x",1)==1);assert(!close(fd));
}
static unsigned fixture_marks(const char *file)
{
 struct stat st;return stat(file,&st)?0:(unsigned)st.st_size;
}
static FILE *fixture_fopen(const char *name,const char *mode)
{
 if(strcmp(name,"/proc/self/mounts"))return fopen(name,mode);
 assert(!strcmp(mode,"r"));FILE *file=tmpfile();assert(file);
 if(fixture_system_bound)fprintf(file,"fixture /tmp none rw 0 0\n");
 if(fixture_data_bound)fprintf(file,"fixture %s none rw 0 0\n",DATA_TMP);
 rewind(file);return file;
}
static int fixture_stat(const char *name,struct stat *out)
{
 if(!strcmp(name,"/tmp")&&fixture_system_bound)
  return stat(fixture_wrong_source?MP_TMP_FIXTURE_WORK "/other":SYSTEM_TMP,out);
 if(!strcmp(name,DATA_TMP)&&fixture_data_bound)return stat(SYSTEM_TMP,out);
 return stat(name,out);
}
static int fixture_mount(const char *source,const char *target,const char *type,unsigned long flags,const void *data)
{
 assert(!strcmp(source,SYSTEM_TMP)&&!type&&flags==MS_BIND&&!data);fixture_mount_calls++;
 if((!strcmp(fixture_case,"mount-fail")&&fixture_mount_calls==1)||
    (!strcmp(fixture_case,"data-bind-fail")&&fixture_mount_calls==2)){errno=EIO;return -1;}
 if(!strcmp(target,"/tmp")){assert(!fixture_system_bound);fixture_system_bound=1;}
 else{assert(!strcmp(target,DATA_TMP)&&fixture_system_bound&&!fixture_data_bound);fixture_data_bound=1;}
 return 0;
}
static int fixture_syncfs(int fd)
{
 struct stat actual,expected;assert(!fstat(fd,&actual)&&!stat(SYSTEM_TMP,&expected));
 assert(actual.st_dev==expected.st_dev&&actual.st_ino==expected.st_ino);
 /* The original still exists when the durability decision occurs. */
 assert(!access(DATA_TMP,F_OK));fixture_sync_calls++;fixture_mark(MP_TMP_FIXTURE_WORK "/sync-called");
 if(!strcmp(fixture_case,"sync-fail")){errno=EIO;return -1;}
 return 0;
}
static int fixture_rmdir(const char *name)
{
 if(!strcmp(name,DATA_TMP)&&!fixture_probe_used){
  fixture_probe_used=1;
  if(!strcmp(fixture_case,"raced-nonempty"))fixture_mark(DATA_TMP "/raced");
  if(!strcmp(fixture_case,"rmdir-error")){errno=EIO;return -1;}
 }
 return rmdir(name);
}
static pid_t fixture_waitpid(pid_t child,int *status,int options)
{
 if(!strcmp(fixture_case,"wait-interrupt")&&!fixture_wait_interrupted){fixture_wait_interrupted=1;errno=EINTR;return -1;}
 return waitpid(child,status,options);
}
#if MP_STARTUP_DIAGNOSTICS
static pid_t fixture_wait4(pid_t child,int *status,int options,struct rusage *usage)
{
 if(!strcmp(fixture_case,"wait-interrupt")&&!fixture_wait_interrupted){fixture_wait_interrupted=1;errno=EINTR;return -1;}
 return wait4(child,status,options,usage);
}
#endif
static void fixture_report(void)
{
 unsigned descriptors=fixture_fds();int status;errno=0;
 assert(waitpid(-1,&status,WNOHANG)==-1&&errno==ECHILD);
 printf("pid=%ld completed=%u copy_calls=%u sync_calls=%u mount_calls=%u system_bound=%u data_bound=%u fds_before=%u fds_after=%u no_child=1 wait_interrupted=%u\n",
  (long)getpid(),fixture_completed,fixture_marks(MP_TMP_FIXTURE_WORK "/copy-called"),fixture_sync_calls,fixture_mount_calls,
  fixture_system_bound,fixture_data_bound,fixture_before_fds,descriptors,fixture_wait_interrupted);
}
int main(int argc,char **argv)
{
 assert(argc==2&&!geteuid());struct rlimit no_core={0,0};assert(!setrlimit(RLIMIT_CORE,&no_core));
 assert(!strncmp(MP_TMP_FIXTURE_WORK,"/tmp/mp-s17-",12));
 assert(!strncmp(STORE,MP_TMP_FIXTURE_WORK "/",sizeof(MP_TMP_FIXTURE_WORK)));
 assert(!strncmp(DATA_TMP,MP_TMP_FIXTURE_WORK "/",sizeof(MP_TMP_FIXTURE_WORK)));
 fixture_case=argv[1];fixture_before_fds=fixture_fds();assert(!atexit(fixture_report));
 if(!strcmp(fixture_case,"mounted-wrong")){fixture_system_bound=1;fixture_wrong_source=1;}
 activate_tmp(MP_TMP_FIXTURE_WORK "/copy.sh");
 if(!strcmp(fixture_case,"mounted-repeat")){
  fixture_mark(SYSTEM_TMP "/live-scratch");activate_tmp(MP_TMP_FIXTURE_WORK "/copy.sh");
  assert(fixture_marks(SYSTEM_TMP "/live-scratch")==1);
 }
 fixture_completed=1;assert(fixture_system_bound&&fixture_data_bound);
 struct stat st;assert(!stat(SYSTEM_TMP,&st)&&st.st_uid==0&&(st.st_mode&07777)==01777);
 assert(fixture_fds()==fixture_before_fds);
 if(!strcmp(fixture_case,"empty")&&1){
  assert(!fixture_marks(MP_TMP_FIXTURE_WORK "/copy-called"));assert(!fixture_sync_calls);
 }
 return 0;
}
