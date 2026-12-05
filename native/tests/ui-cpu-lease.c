/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
struct fixture_policy {
 _Atomic unsigned user,kernel,lease,effective,maximum,gpu,defer;
 _Atomic unsigned owner,missing,busy,fail_write,opens,writes,global_reads,global_writes;
};
static struct fixture_policy *policy;
static char fixture_lock[256];
static int fixture_open(const char *,int,...);
static ssize_t fixture_read(int,void *,size_t);
static ssize_t fixture_write(int,const void *,size_t);
static int fixture_close(int);
#define MP_UI_QOS_LEASE 1
#define MP_UI_CPU_LOCK fixture_lock
#define MP_UI_CPU_POLICY "/fixture/cpu-min"
#define MP_UI_CPU_MAX_POLICY "/fixture/cpu-max"
#define MP_UI_GPU_POLICY "/fixture/gpu-min"
#define MP_UI_CPU_CONTROL "/fixture/cpu-lease"
#define open fixture_open
#define read fixture_read
#define write fixture_write
#define close fixture_close
#include "../ui-performance.c"
#undef open
#undef read
#undef write
#undef close
enum {MAX_READ=600,GPU_READ,GPU_WRITE,CPU_LEASE};
static void apply(void)
{
 unsigned value=atomic_load(&policy->user),other=atomic_load(&policy->kernel);
 if(other>value)value=other;other=atomic_load(&policy->lease);if(other>value)value=other;
 other=atomic_load(&policy->maximum);if(value>other)value=other;
 atomic_store(&policy->effective,value);
}
static int fixture_open(const char *path,int flags,...)
{
 if(!strcmp(path,MP_UI_CPU_POLICY)){
  if(flags&O_WRONLY)atomic_fetch_add(&policy->global_writes,1);else atomic_fetch_add(&policy->global_reads,1);
  assert(!"Owned mode must not access the global CPU minimum");
 }
 if(!strcmp(path,MP_UI_CPU_MAX_POLICY))return MAX_READ;
 if(!strcmp(path,MP_UI_GPU_POLICY))return flags&O_WRONLY?GPU_WRITE:GPU_READ;
 if(!strcmp(path,MP_UI_CPU_CONTROL)){
  atomic_fetch_add(&policy->opens,1);assert((flags&(O_WRONLY|O_CLOEXEC|O_NOFOLLOW))==(O_WRONLY|O_CLOEXEC|O_NOFOLLOW));
  if(atomic_load(&policy->missing)){errno=ENOENT;return -1;}
  if(atomic_load(&policy->busy)||atomic_exchange(&policy->owner,1)){errno=EBUSY;return -1;}
  return CPU_LEASE;
 }
 assert(!strcmp(path,fixture_lock));return open(path,flags,0600);
}
static ssize_t fixture_read(int fd,void *bytes,size_t capacity)
{
 unsigned value;
 if(fd==MAX_READ)value=atomic_load(&policy->maximum);
 else if(fd==GPU_READ)value=atomic_load(&policy->gpu);
 else return read(fd,bytes,capacity);
 char text[32];int count=snprintf(text,sizeof text,"%u\n",value);assert(count>0&&(size_t)count<=capacity);memcpy(bytes,text,(size_t)count);return count;
}
static ssize_t fixture_write(int fd,const void *bytes,size_t size)
{
 if(fd!=CPU_LEASE&&fd!=GPU_WRITE)return write(fd,bytes,size);
 assert(size&&size<32);char text[32];memcpy(text,bytes,size);text[size]=0;char *end;unsigned long value=strtoul(text,&end,10);assert(end!=text&&value<=3000000000UL);
 if(fd==GPU_WRITE){atomic_store(&policy->gpu,(unsigned)value);return (ssize_t)size;}
 assert(atomic_load(&policy->owner));atomic_fetch_add(&policy->writes,1);
 if(atomic_load(&policy->fail_write)){errno=EIO;return -1;}
 atomic_store(&policy->lease,(unsigned)value);if(!atomic_load(&policy->defer))apply();return (ssize_t)size;
}
static int fixture_close(int fd)
{
 if(fd==CPU_LEASE){assert(atomic_exchange(&policy->owner,0));atomic_store(&policy->lease,0);if(!atomic_load(&policy->defer))apply();return 0;}
 if(fd>=MAX_READ&&fd<=GPU_WRITE)return 0;
 return close(fd);
}
struct fixture_worker {pid_t pid;int channel;};
static struct fixture_worker worker(void)
{
 int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair));pid_t pid=fork();assert(pid>=0);
 if(!pid){if(pair[0]!=3)close(pair[0]);assert(dup2(pair[1],3)==3);if(pair[1]!=3)close(pair[1]);_exit(mp_ui_performance_worker());}
 close(pair[1]);return (struct fixture_worker){pid,pair[0]};
}
static void wait_value(_Atomic unsigned *field,unsigned expected)
{for(unsigned i=0;i<1000;i++){if(atomic_load(field)==expected)return;usleep(1000);}assert(!"Synthetic lease transition timed out");}
static void hint_to(struct fixture_worker w,unsigned char value)
{assert(send(w.channel,&value,1,0)==1);}
static void finish(struct fixture_worker w)
{
 close(w.channel);int status;assert(waitpid(w.pid,&status,0)==w.pid&&WIFEXITED(status)&&!WEXITSTATUS(status));
 assert(!atomic_load(&policy->owner)&&!atomic_load(&policy->lease));
 assert(!atomic_load(&policy->global_reads)&&!atomic_load(&policy->global_writes));
}
static void reset(void)
{
 memset(policy,0,sizeof *policy);atomic_store(&policy->user,408000);atomic_store(&policy->effective,408000);
 atomic_store(&policy->maximum,1800000);atomic_store(&policy->gpu,200000000);
}
int main(void)
{
 if(geteuid()){puts("Owned CPU worker checks require root Linux.");return 0;}
 char directory[]="/tmp/mp-ui-lease-XXXXXX";assert(mkdtemp(directory));snprintf(fixture_lock,sizeof fixture_lock,"%s/lock",directory);
 policy=mmap(NULL,sizeof *policy,PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);assert(policy!=MAP_FAILED);
 reset();atomic_store(&policy->defer,1);struct fixture_worker w=worker();hint_to(w,2);wait_value(&policy->lease,1800000);wait_value(&policy->gpu,400000000);
 assert(atomic_load(&policy->effective)==408000&&atomic_load(&policy->user)==408000);
 hint_to(w,0);wait_value(&policy->lease,0);wait_value(&policy->gpu,200000000);
 atomic_store(&policy->defer,0);apply();assert(atomic_load(&policy->effective)==408000);finish(w);

 reset();atomic_store(&policy->user,600000);atomic_store(&policy->kernel,1800000);atomic_store(&policy->maximum,2100000);apply();w=worker();
 hint_to(w,2);wait_value(&policy->lease,2100000);hint_to(w,0);wait_value(&policy->lease,0);assert(atomic_load(&policy->effective)==1800000&&atomic_load(&policy->user)==600000);
 atomic_store(&policy->kernel,0);apply();hint_to(w,2);wait_value(&policy->lease,2100000);atomic_store(&policy->maximum,1200000);apply();assert(atomic_load(&policy->effective)==1200000);
 hint_to(w,2);wait_value(&policy->lease,1200000);hint_to(w,0);wait_value(&policy->lease,0);assert(atomic_load(&policy->effective)==600000);finish(w);

 reset();w=worker();hint_to(w,1);wait_value(&policy->lease,1104000);usleep(200000);hint_to(w,1);usleep(200000);assert(atomic_load(&policy->lease)==1104000);
 wait_value(&policy->lease,0);wait_value(&policy->gpu,200000000);assert(atomic_load(&policy->user)==408000);hint_to(w,2);wait_value(&policy->lease,1800000);finish(w);assert(atomic_load(&policy->effective)==408000);

 for(unsigned failure=0;failure<3;failure++){
  reset();if(failure==0)atomic_store(&policy->missing,1);else if(failure==1)atomic_store(&policy->busy,1);else atomic_store(&policy->fail_write,1);
  w=worker();hint_to(w,2);wait_value(&policy->gpu,400000000);usleep(50000);assert(!atomic_load(&policy->lease)&&atomic_load(&policy->user)==408000);
  assert(atomic_load(&policy->opens)<=3);hint_to(w,0);wait_value(&policy->gpu,200000000);finish(w);
 }
 assert(!unlink(fixture_lock)&&!rmdir(directory));munmap(policy,sizeof *policy);
 puts("Owned CPU worker: delayed aggregate updates, independent floors/ceiling, renewal, expiry, disconnect, missing/busy controls, failed writes and zero global-minimum accesses passed.");return 0;
}
