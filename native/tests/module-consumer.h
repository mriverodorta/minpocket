/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_MODULE_CONSUMER_TEST_H
#define MP_MODULE_CONSUMER_TEST_H
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
/* The real frontend is unprivileged. dlopen reopens /proc/self/fd/N,
 * rather than consuming an existing root-opened descriptor directly. */
static void module_consumer_check(int supplied)
{
 pid_t pid=fork();assert(pid>=0);
 if(!pid){
  assert(!setgroups(0,NULL)&&!setgid(2000)&&!setuid(2000));
  char path[64];snprintf(path,sizeof path,"/proc/self/fd/%d",supplied);
  int reopened=open(path,O_RDONLY|O_CLOEXEC);
  if(reopened<0){perror("Unprivileged module consumer reopen");_exit(2);}
  struct stat st;assert(!fstat(reopened,&st)&&!st.st_uid&&!(st.st_mode&0022));
  assert(fcntl(reopened,F_GET_SEALS)==15);
  void *mapped=mmap(NULL,4096,PROT_READ|PROT_EXEC,MAP_PRIVATE,reopened,0);
  assert(mapped!=MAP_FAILED);assert(((const char *)mapped)[0]=='a');assert(!munmap(mapped,4096));
  assert(pwrite(supplied,"x",1,0)==-1&&errno==EPERM);
  close(reopened);_exit(0);
 }
 int status;assert(waitpid(pid,&status,0)==pid&&WIFEXITED(status)&&!WEXITSTATUS(status));
}
#endif
