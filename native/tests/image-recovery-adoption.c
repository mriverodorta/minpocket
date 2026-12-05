/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "session/image-recovery-adoption.h"
#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>
int main(void)
{
 pid_t isolated=fork();assert(isolated>=0);
 if(!isolated) {
  alarm(5);assert(!mp_image_recovery_adoption());int enabled=0;assert(!prctl(PR_GET_CHILD_SUBREAPER,&enabled,0,0,0)&&enabled==1);
  pid_t adopter=getpid();int identity[2],gate[2];assert(!pipe(identity)&&!pipe(gate));pid_t worker=fork();assert(worker>=0);
  if(!worker) {
   close(identity[0]);close(gate[1]);pid_t orphan=fork();assert(orphan>=0);
   if(!orphan) {char go;assert(read(gate[0],&go,1)==1&&go=='G'&&getppid()==adopter);assert(write(identity[1],"A",1)==1);for(;;)pause();}
   assert(write(identity[1],&orphan,sizeof orphan)==sizeof orphan);_exit(0);
  }
  close(identity[1]);close(gate[0]);pid_t orphan=0;assert(read(identity[0],&orphan,sizeof orphan)==sizeof orphan&&orphan>0);
  int status;assert(waitpid(worker,&status,0)==worker&&WIFEXITED(status)&&!WEXITSTATUS(status));
  assert(write(gate[1],"G",1)==1);close(gate[1]);char adopted=0;assert(read(identity[0],&adopted,1)==1&&adopted=='A');close(identity[0]);
  assert(!kill(orphan,SIGTERM));assert(waitpid(orphan,&status,0)==orphan&&WIFSIGNALED(status)&&WTERMSIG(status)==SIGTERM);_exit(0);
 }
 int status;assert(waitpid(isolated,&status,0)==isolated&&WIFEXITED(status)&&!WEXITSTATUS(status));
 puts("PASS actual orphan adoption: deferred launcher subreaper receives and reaps descendant after intermediate owner exit.");return 0;
}
