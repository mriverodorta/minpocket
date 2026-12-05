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
struct fixture {
 _Atomic unsigned user_cpu,user_gpu,boot_cpu,lease_cpu,lease_gpu,cpu,gpu,cpu_max,gpu_max,defer;
 _Atomic unsigned owner_cpu,owner_gpu,missing_cpu,missing_gpu,busy_cpu,busy_gpu,fail_cpu,fail_gpu;
 _Atomic unsigned opens_cpu,opens_gpu,global_reads,global_writes;
};
static struct fixture *f;
static char lock_path[256];
static int fixture_open(const char *,int,...);
static ssize_t fixture_read(int,void *,size_t);
static ssize_t fixture_write(int,const void *,size_t);
static int fixture_close(int);
#define MP_UI_QOS_LEASE 2
#define MP_UI_CPU_LOCK lock_path
#define MP_UI_CPU_POLICY "/fixture/cpu-global"
#define MP_UI_GPU_POLICY "/fixture/gpu-global"
#define MP_UI_CPU_MAX_POLICY "/fixture/cpu-max"
#define MP_UI_CPU_CONTROL "/fixture/cpu-owned"
#define MP_UI_GPU_CONTROL "/fixture/gpu-owned"
#define open fixture_open
#define read fixture_read
#define write fixture_write
#define close fixture_close
#include "../ui-performance.c"
#undef open
#undef read
#undef write
#undef close
enum {MAXIMUM=600,CPU,GPU};
static unsigned higher(unsigned a,unsigned b){return a>b?a:b;}
static unsigned lower(unsigned a,unsigned b){return a<b?a:b;}
static void apply(void)
{
 atomic_store(&f->cpu,lower(higher(408000,higher(f->user_cpu,higher(f->boot_cpu,f->lease_cpu))),f->cpu_max));
 atomic_store(&f->gpu,lower(higher(200000000,higher(f->user_gpu,f->lease_gpu)),f->gpu_max));
}
static int fixture_open(const char *path,int flags,...)
{
 if(!strcmp(path,MP_UI_CPU_POLICY)||!strcmp(path,MP_UI_GPU_POLICY)){
  if(flags&O_WRONLY)atomic_fetch_add(&f->global_writes,1);else atomic_fetch_add(&f->global_reads,1);
  assert(!"Dual owned mode must never access either global minimum");
 }
 if(!strcmp(path,MP_UI_CPU_MAX_POLICY))return MAXIMUM;
 if(!strcmp(path,MP_UI_CPU_CONTROL)||!strcmp(path,MP_UI_GPU_CONTROL)){
  int cpu=!strcmp(path,MP_UI_CPU_CONTROL);assert((flags&(O_WRONLY|O_CLOEXEC|O_NOFOLLOW))==(O_WRONLY|O_CLOEXEC|O_NOFOLLOW));
  _Atomic unsigned *owner=cpu?&f->owner_cpu:&f->owner_gpu;
  atomic_fetch_add(cpu?&f->opens_cpu:&f->opens_gpu,1);
  if(atomic_load(cpu?&f->missing_cpu:&f->missing_gpu)){errno=ENOENT;return-1;}
  if(atomic_load(cpu?&f->busy_cpu:&f->busy_gpu)||atomic_exchange(owner,1)){errno=EBUSY;return-1;}
  return cpu?CPU:GPU;
 }
 assert(!strcmp(path,lock_path));return open(path,flags,0600);
}
static ssize_t fixture_read(int fd,void *data,size_t size)
{
 if(fd!=MAXIMUM)return read(fd,data,size);
 char text[32];int n=snprintf(text,sizeof text,"%u\n",atomic_load(&f->cpu_max));assert(n>0&&(size_t)n<=size);memcpy(data,text,n);return n;
}
static ssize_t fixture_write(int fd,const void *data,size_t size)
{
 if(fd!=CPU&&fd!=GPU)return write(fd,data,size);
 assert(size&&size<32);char text[32];memcpy(text,data,size);text[size]=0;char *end;unsigned long value=strtoul(text,&end,10);assert(end!=text&&value<=1000000000UL);
 assert(atomic_load(fd==CPU?&f->owner_cpu:&f->owner_gpu));
 if(atomic_load(fd==CPU?&f->fail_cpu:&f->fail_gpu)){errno=EIO;return-1;}
 atomic_store(fd==CPU?&f->lease_cpu:&f->lease_gpu,(unsigned)value);if(!f->defer)apply();return size;
}
static int fixture_close(int fd)
{
 if(fd==MAXIMUM)return 0;
 if(fd==CPU||fd==GPU){assert(atomic_exchange(fd==CPU?&f->owner_cpu:&f->owner_gpu,0));atomic_store(fd==CPU?&f->lease_cpu:&f->lease_gpu,0);if(!f->defer)apply();return 0;}
 return close(fd);
}
struct child {pid_t pid;int channel;};
static struct child start(void)
{
 int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair));pid_t p=fork();assert(p>=0);
 if(!p){if(pair[0]!=3)close(pair[0]);assert(dup2(pair[1],3)==3);if(pair[1]!=3)close(pair[1]);_exit(mp_ui_performance_worker());}
 close(pair[1]);return(struct child){p,pair[0]};
}
static void wait_value(_Atomic unsigned *field,unsigned expected)
{for(unsigned i=0;i<1500;i++){if(atomic_load(field)==expected)return;usleep(1000);}assert(!"Dual owned lease transition timed out");}
static void send_hint(struct child c,unsigned char value){assert(send(c.channel,&value,1,0)==1);}
static void finish(struct child c)
{
 close(c.channel);int st;assert(waitpid(c.pid,&st,0)==c.pid&&WIFEXITED(st)&&!WEXITSTATUS(st));
 assert(!f->owner_cpu&&!f->owner_gpu&&!f->lease_cpu&&!f->lease_gpu&&!f->global_reads&&!f->global_writes);
}
static void reset(void){memset(f,0,sizeof *f);f->cpu_max=1800000;f->gpu_max=800000000;apply();}
int main(void)
{
 if(geteuid()){puts("Dual owned worker checks require root Linux.");return 0;}
 char directory[]="/tmp/mp-dual-lease-XXXXXX";assert(mkdtemp(directory));snprintf(lock_path,sizeof lock_path,"%s/lock",directory);
 f=mmap(NULL,sizeof *f,PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);assert(f!=MAP_FAILED);
 reset();f->defer=1;struct child c=start();send_hint(c,2);wait_value(&f->lease_cpu,1800000);wait_value(&f->lease_gpu,400000000);assert(f->cpu==408000&&f->gpu==200000000);
 send_hint(c,0);wait_value(&f->lease_cpu,0);wait_value(&f->lease_gpu,0);f->defer=0;apply();finish(c);
 reset();f->user_cpu=600000;f->boot_cpu=1800000;f->user_gpu=600000000;apply();c=start();send_hint(c,1);wait_value(&f->lease_cpu,1104000);wait_value(&f->lease_gpu,400000000);assert(f->cpu==1800000&&f->gpu==600000000);
 send_hint(c,0);wait_value(&f->lease_cpu,0);wait_value(&f->lease_gpu,0);assert(f->user_cpu==600000&&f->user_gpu==600000000);f->boot_cpu=0;apply();assert(f->cpu==600000&&f->gpu==600000000);
 send_hint(c,2);wait_value(&f->lease_cpu,1800000);wait_value(&f->lease_gpu,400000000);f->cpu_max=1200000;f->gpu_max=300000000;apply();assert(f->cpu==1200000&&f->gpu==300000000);send_hint(c,2);wait_value(&f->lease_cpu,1200000);send_hint(c,0);wait_value(&f->lease_cpu,0);wait_value(&f->lease_gpu,0);assert(f->cpu==600000&&f->gpu==300000000);finish(c);
 reset();c=start();send_hint(c,1);wait_value(&f->lease_cpu,1104000);wait_value(&f->lease_gpu,400000000);usleep(200000);send_hint(c,1);usleep(200000);assert(f->lease_cpu==1104000&&f->lease_gpu==400000000);wait_value(&f->lease_cpu,0);wait_value(&f->lease_gpu,0);assert(f->cpu==408000&&f->gpu==200000000);send_hint(c,2);wait_value(&f->lease_gpu,400000000);finish(c);assert(f->cpu==408000&&f->gpu==200000000);
 for(unsigned side=0;side<2;side++)for(unsigned failure=0;failure<3;failure++){
  reset();if(!failure)atomic_store(side?&f->missing_gpu:&f->missing_cpu,1);else if(failure==1)atomic_store(side?&f->busy_gpu:&f->busy_cpu,1);else atomic_store(side?&f->fail_gpu:&f->fail_cpu,1);
  c=start();send_hint(c,2);wait_value(side?&f->lease_cpu:&f->lease_gpu,side?1800000:400000000);usleep(50000);assert(!atomic_load(side?&f->lease_gpu:&f->lease_cpu));assert((side?f->opens_gpu:f->opens_cpu)<=1);send_hint(c,0);wait_value(&f->lease_cpu,0);wait_value(&f->lease_gpu,0);finish(c);assert(f->cpu==408000&&f->gpu==200000000);
 }
 assert(!unlink(lock_path)&&!rmdir(directory));munmap(f,sizeof *f);
 puts("Dual owned worker: delayed aggregates, independent CPU/GPU/user/kernel floors and maximums, renewal/expiry/disconnect, per-device missing/busy/write-failure isolation and zero global-minimum accesses passed.");return 0;
}
