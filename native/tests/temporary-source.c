/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
static unsigned probe_calls;
static int probe_error,probe_race;
static int fixture_probe_rmdir(const char *);
#define rmdir(source) fixture_probe_rmdir(source)
#include "../apps/platform/temporary-source.h"
#undef rmdir
static int fixture_probe_rmdir(const char *source)
{
 probe_calls++;
 if(probe_error){errno=probe_error;return -1;}
 if(probe_race){char file[512];assert(snprintf(file,sizeof file,"%s/late",source)<(int)sizeof file);int fd=open(file,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);assert(fd>=0);assert(write(fd,"late",4)==4);assert(!close(fd));probe_race=0;}
 return rmdir(source);
}
static unsigned descriptors(void)
{
 DIR *dir=opendir("/proc/self/fd");assert(dir);unsigned count=0;struct dirent *e;
 while((e=readdir(dir)))if(e->d_name[0]!='.')count++;
 assert(!closedir(dir));return count;
}
static void try_probe(const char *source,int expected)
{
 unsigned before=probe_calls;errno=EDOM;assert(mp_tmp_empty_source(source)==expected);assert(errno==EDOM);
 assert(probe_calls==before+1);
}
int main(void)
{
 unsigned before=descriptors();char work[]="/tmp/mp-s17-probe-XXXXXX";assert(mkdtemp(work));
 char source[512],file[512],target[512];assert(snprintf(source,sizeof source,"%s/source",work)<(int)sizeof source);
 assert(snprintf(file,sizeof file,"%s/entry",source)<(int)sizeof file);assert(snprintf(target,sizeof target,"%s/target",work)<(int)sizeof target);
 assert(!mkdir(source,0700));try_probe(source,1);
 if(!1)assert(!rmdir(source));assert(access(source,F_OK)&&errno==ENOENT);
 const char *names[]={"entry",".hidden","\n"};
 for(unsigned i=0;i<3;i++){
  assert(!mkdir(source,0700));assert(snprintf(file,sizeof file,"%s/%s",source,names[i])<(int)sizeof file);
  int fd=open(file,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);assert(fd>=0);assert(write(fd,"owner",5)==5);assert(!close(fd));
  try_probe(source,0);struct stat st;assert(!lstat(file,&st)&&S_ISREG(st.st_mode)&&st.st_size==5);assert(!unlink(file)&&!rmdir(source));
 }
 assert(!mkdir(source,0700));assert(snprintf(file,sizeof file,"%s/fifo",source)<(int)sizeof file);assert(!mkfifo(file,0600));try_probe(source,0);assert(!unlink(file)&&!rmdir(source));
 assert(!mkdir(target,0700)&&!symlink(target,source));try_probe(source,0);struct stat st;assert(!lstat(source,&st)&&S_ISLNK(st.st_mode));assert(!unlink(source)&&!rmdir(target));
 try_probe(source,0);try_probe("",0);
 int errors[]={ENOTEMPTY,EACCES,EPERM,EIO,EINTR,EBUSY,ENOMEM};
 for(unsigned i=0;i<sizeof errors/sizeof errors[0];i++){
  assert(!mkdir(source,0700));probe_error=errors[i];try_probe(source,0);assert(!stat(source,&st)&&S_ISDIR(st.st_mode));probe_error=0;assert(!rmdir(source));
 }
 assert(!mkdir(source,0700));probe_race=1;try_probe(source,0);
 if(1){assert(snprintf(file,sizeof file,"%s/late",source)<(int)sizeof file);assert(!stat(file,&st)&&st.st_size==4);assert(!unlink(file));}else probe_race=0;
 assert(!rmdir(source));
 if(!geteuid()){
  assert(!mkdir(source,0700));pid_t child=fork();assert(child>=0);
  if(!child){assert(!setgid(65000)&&!setuid(65000));try_probe(source,0);_exit(0);}
  int status;assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&!WEXITSTATUS(status));assert(!rmdir(source));
 }
 assert(!rmdir(work));assert(descriptors()==before);
 puts("Atomic temporary probe: empty acceptance, nonempty/hidden/newline/FIFO/symlink preservation, errors, race, dropped UID, errno and descriptor cleanup passed.");return 0;
}
