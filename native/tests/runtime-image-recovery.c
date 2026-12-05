/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "apps/platform/runtime-image-producer.c"
#include <assert.h>
static unsigned checks;
static unsigned descriptors(void)
{DIR *d=opendir("/proc/self/fd");assert(d);unsigned n=0;while(readdir(d))n++;assert(!closedir(d));return n;}
static void rejected(int dir,const struct image_record *record,const char *nonce,int expected)
{
 assert(!unlinkat(dir,"record",0));assert(!image_record_write(dir,record));
 struct image_record out;unsigned before=descriptors();errno=0;
 assert(image_record_read(dir,nonce,&out)==-1&&errno==expected&&descriptors()==before);checks++;
}
int main(void)
{
 assert(geteuid()==0);unsigned initial=descriptors();umask(0022);
 char parent[]="/tmp/mp-image-recovery-test-XXXXXX";assert(mkdtemp(parent));
 int run=open(parent,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);assert(run>=0);
 const char *name=IMAGE_JOB_PREFIX "Aa12bZ",*nonce="Aa12bZ";assert(!mkdirat(run,name,0700));
 struct image_job job={.control=-1,.dir=openat(run,name,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC),.lease=-1};assert(job.dir>=0);
 snprintf(job.directory,sizeof job.directory,"%s/%s",parent,name);
 struct image_record record,readback;assert(!image_record_begin(&job,1,&record));
 assert(!image_record_read(job.dir,nonce,&readback)&&!memcmp(&record,&readback,sizeof record));checks++;
 int busy=0;unsigned before=descriptors();assert(!image_recover_one(run,name,&busy)&&busy&&descriptors()==before);checks++;
 /* A different lock description cannot acquire the inherited lease until
  * both owners release it, even after the first owner dies. */
 int channel[2];assert(!pipe2(channel,O_CLOEXEC));pid_t child=fork();assert(child>=0);
 if(!child){close(channel[0]);assert(write(channel[1],"R",1)==1);for(;;)pause();}
 close(channel[1]);char ready;assert(read(channel[0],&ready,1)==1);close(channel[0]);close(job.lease);job.lease=-1;
 busy=0;assert(!image_recover_one(run,name,&busy)&&busy);checks++;
 assert(!kill(child,SIGKILL));int status;assert(waitpid(child,&status,0)==child&&WIFSIGNALED(status));
 busy=0;assert(!image_recover_one(run,name,&busy)&&busy); /* Original controller still live. */checks++;
 uint64_t birth;int exited;assert(!image_process_birth(getpid(),&birth,&exited)&&birth==record.controller_start&&!exited);
 errno=0;assert(image_owners_dead(&record)==-1&&errno==EBUSY);checks++;
 struct image_record altered=record;altered.controller_start++;
 assert(!image_owners_dead(&altered));checks++; /* Different birth is not the original process. */
 altered=record;altered.boot[0]=altered.boot[0]=='a'?'b':'a';assert(image_owners_dead(&altered)==-1&&errno==ESTALE);checks++;
 altered=record;altered.worker=getpid();altered.worker_start=birth;altered.controller=getpid()+100000;altered.controller_start=1;
 assert(image_owners_dead(&altered)==-1&&errno==EBUSY);checks++;
 child=fork();assert(child>=0);
 if(!child){assert(!prctl(PR_SET_NAME,"strange ) name",0,0,0));assert(!image_process_birth(getpid(),&birth,&exited)&&birth&&!exited);_exit(0);}
 assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&!WEXITSTATUS(status));checks++;
 for(unsigned i=0;i<14;i++) {
  altered=record;
  switch(i) {
   case 0:altered.magic=0;break;case 1:altered.version=2;break;case 2:altered.roots=0;break;
   case 3:altered.roots=MP_RUNTIME_IMAGE_ROOTS+1;break;case 4:altered.reserved=1;break;
   case 5:altered.controller=1;break;case 6:altered.controller_start=0;break;
   case 7:altered.worker=-1;break;case 8:altered.worker=1;break;
   case 9:altered.worker=record.controller;break;case 10:altered.worker=1000;break;
   case 11:altered.worker_start=1;break;case 12:altered.nonce[0]='/';break;
   case 13:altered.boot[39]=1;break;
  }
  rejected(job.dir,&altered,nonce,EBADMSG);
 }
 rejected(job.dir,&record,"other1",EBADMSG);
 assert(!unlinkat(job.dir,"record",0)&&!image_record_write(job.dir,&record));
 int file=openat(job.dir,"record",O_RDWR|O_NOFOLLOW|O_CLOEXEC);assert(file>=0);
 assert(!fchmod(file,0644)&&image_record_read(job.dir,nonce,&readback)==-1&&errno==EACCES);checks++;
 assert(!fchmod(file,0600)&&!fchown(file,2000,2000)&&image_record_read(job.dir,nonce,&readback)==-1&&errno==EACCES);checks++;
 assert(!fchown(file,0,0)&&!linkat(job.dir,"record",job.dir,"alias",0));
 assert(image_record_read(job.dir,nonce,&readback)==-1&&errno==EACCES);checks++;assert(!unlinkat(job.dir,"alias",0));
 assert(!ftruncate(file,sizeof record-1)&&image_record_read(job.dir,nonce,&readback)==-1&&errno==EACCES);checks++;
 assert(!ftruncate(file,sizeof record+1)&&image_record_read(job.dir,nonce,&readback)==-1&&errno==EACCES);checks++;close(file);
 assert(!unlinkat(job.dir,"record",0)&&!symlinkat("/etc/passwd",job.dir,"record"));
 assert(image_record_read(job.dir,nonce,&readback)==-1&&errno==ELOOP);checks++;
 assert(!unlinkat(job.dir,"record",0)&&!mkfifoat(job.dir,"record",0600));
 assert(image_record_read(job.dir,nonce,&readback)==-1&&errno==EACCES);checks++;
 assert(!unlinkat(job.dir,"record",0)&&image_record_read(job.dir,nonce,&readback)==-1&&errno==ENOENT);checks++;
 assert(!image_record_write(job.dir,&record)&&!image_job_entries(job.dir,1));checks++;
 file=openat(job.dir,"foreign",O_CREAT|O_EXCL|O_WRONLY|O_CLOEXEC,0600);assert(file>=0);close(file);
 assert(image_job_entries(job.dir,1)==-1&&errno==EBADMSG);checks++;assert(!unlinkat(job.dir,"foreign",0));
 assert(!fchmod(job.dir,0755)&&image_recover_one(run,name,&busy)==-1&&errno==EACCES);checks++;assert(!fchmod(job.dir,0700));
 child=fork();assert(child>=0);
 if(!child){assert(!setgid(2000)&&!setuid(2000));unsigned recovered=99,live=99;
  assert(mp_image_recover(&recovered,&live)==-1&&errno==EPERM&&!recovered&&!live);_exit(0);}
 assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&!WEXITSTATUS(status));checks++;
 assert(!unlinkat(job.dir,"record",0)&&!unlinkat(job.dir,"lease",0));close(job.dir);close(run);
 assert(!rmdir(job.directory)&&!rmdir(parent)&&descriptors()==initial);
 printf("PASS actual runtime-image recovery: %u record/boot/birth/lease/permission/FD controls. No mapper or native lifecycle claim.\n",checks);
 return 0;
}
