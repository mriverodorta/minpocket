/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "game-prepare.h"
#include "library-paths.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif
#ifndef MP_GAME_PREPARE_SETTLE_MS
#define MP_GAME_PREPARE_SETTLE_MS 500
#endif
#define CORE_BYTES (4u*1024*1024)
#define ROM_BYTES (8u*1024*1024)
#define DISC_BYTES (1u*1024*1024)
#define CHUNK_BYTES 65536u
struct file_identity {dev_t dev;ino_t ino;off_t size;struct timespec mtime,ctime;int valid;};
struct mp_game_prepare {
 pthread_mutex_t lock;pthread_cond_t changed;pthread_t thread;clockid_t clock;
 _Atomic unsigned generation;int stopping;unsigned finished;
 char data[512],sd2[512],rom[512],core[768];struct timespec due;
 struct file_identity last_core,last_rom;
 struct mp_game_prepare_stats stats;
};
static struct file_identity identity(const struct stat *s)
{
 struct file_identity i={.dev=s->st_dev,.ino=s->st_ino,.size=s->st_size,.valid=1};
#ifdef __APPLE__
 i.mtime=s->st_mtimespec;i.ctime=s->st_ctimespec;
#else
 i.mtime=s->st_mtim;i.ctime=s->st_ctim;
#endif
 return i;
}
static int same(const struct file_identity *a,const struct file_identity *b)
{return a->valid&&b->valid&&a->dev==b->dev&&a->ino==b->ino&&a->size==b->size&&a->mtime.tv_sec==b->mtime.tv_sec&&a->mtime.tv_nsec==b->mtime.tv_nsec&&a->ctime.tv_sec==b->ctime.tv_sec&&a->ctime.tv_nsec==b->ctime.tv_nsec;}
static int canceled(struct mp_game_prepare *p,unsigned generation)
{return atomic_load_explicit(&p->generation,memory_order_relaxed)!=generation;}
static uint64_t warm(struct mp_game_prepare *p,int fd,unsigned limit,unsigned generation,struct file_identity *previous,unsigned char *buffer,uint64_t *hits)
{
 struct stat st;if(fd<0||fstat(fd,&st)||!S_ISREG(st.st_mode))return 0;
 struct file_identity before=identity(&st);if(same(&before,previous)){++*hits;return 0;}
 uint64_t total=0;
 while(total<limit&&!canceled(p,generation)){
  size_t n=limit-total;if(n>CHUNK_BYTES)n=CHUNK_BYTES;
  ssize_t got=read(fd,buffer,n);if(got<=0)break;total+=(uint64_t)got;
 }
 if(!canceled(p,generation)&&!fstat(fd,&st)){
  struct file_identity after=identity(&st);
  if(same(&before,&after)&&(total>=limit||total==(uint64_t)st.st_size))*previous=after;
 }
 return total;
}
static void *worker(void *context)
{
 struct mp_game_prepare *p=context;
#ifdef __linux__
 (void)pthread_setname_np(pthread_self(),"mp-game-prepare");
 (void)setpriority(PRIO_PROCESS,(id_t)syscall(SYS_gettid),10);
#ifdef SYS_ioprio_set
 (void)syscall(SYS_ioprio_set,1,0,3<<13); /* Idle I/O class for this thread. */
#endif
#endif
 unsigned char *buffer=malloc(CHUNK_BYTES);if(!buffer)return NULL;
 pthread_mutex_lock(&p->lock);
 while(!p->stopping){
  unsigned generation=atomic_load_explicit(&p->generation,memory_order_relaxed);
  if(!p->rom[0]||generation==p->finished){pthread_cond_wait(&p->changed,&p->lock);continue;}
  struct timespec now;clock_gettime(p->clock,&now);
  if(now.tv_sec<p->due.tv_sec||(now.tv_sec==p->due.tv_sec&&now.tv_nsec<p->due.tv_nsec)){
   pthread_cond_timedwait(&p->changed,&p->lock,&p->due);continue;
  }
  char rom[512],core[768];strcpy(rom,p->rom);strcpy(core,p->core);p->stats.active=1;
  pthread_mutex_unlock(&p->lock);
  uint64_t hits=0;int fd=*core?open(core,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK):-1;
  uint64_t core_bytes=warm(p,fd,CORE_BYTES,generation,&p->last_core,buffer,&hits);if(fd>=0)close(fd);
  uint64_t rom_bytes=0;
  if(!canceled(p,generation)){
   fd=mp_library_open_rom(p->data,p->sd2,rom);
   const char *ext=strrchr(rom,'.');
   int disc=ext&&(!strcasecmp(ext,".pbp")||!strcasecmp(ext,".chd")||!strcasecmp(ext,".cue")||!strcasecmp(ext,".m3u")||!strcasecmp(ext,".iso")||!strcasecmp(ext,".img")||!strcasecmp(ext,".bin"));
   rom_bytes=warm(p,fd,disc?DISC_BYTES:ROM_BYTES,generation,&p->last_rom,buffer,&hits);if(fd>=0)close(fd);
  }
  pthread_mutex_lock(&p->lock);p->stats.active=0;p->stats.core_bytes+=core_bytes;p->stats.rom_bytes+=rom_bytes;p->stats.cache_hits+=hits;
  if(canceled(p,generation))++p->stats.canceled;else{++p->stats.jobs;p->finished=generation;}
 }
 pthread_mutex_unlock(&p->lock);free(buffer);return NULL;
}
struct mp_game_prepare *mp_game_prepare_create(const char *data,const char *sd2)
{
 if(!data||!sd2||strlen(data)>=512||strlen(sd2)>=512)return NULL;
 struct mp_game_prepare *p=calloc(1,sizeof *p);if(!p)return NULL;
 strcpy(p->data,data);strcpy(p->sd2,sd2);p->clock=CLOCK_REALTIME;atomic_init(&p->generation,0);
 if(pthread_mutex_init(&p->lock,NULL)){free(p);return NULL;}
 pthread_condattr_t attr;pthread_condattr_init(&attr);
#ifdef __linux__
 if(!pthread_condattr_setclock(&attr,CLOCK_MONOTONIC))p->clock=CLOCK_MONOTONIC;
#endif
 int result=pthread_cond_init(&p->changed,&attr);pthread_condattr_destroy(&attr);
 if(result){pthread_mutex_destroy(&p->lock);free(p);return NULL;}
 pthread_attr_t thread_attr;pthread_attr_init(&thread_attr);pthread_attr_setstacksize(&thread_attr,128*1024);
 result=pthread_create(&p->thread,&thread_attr,worker,p);pthread_attr_destroy(&thread_attr);
 if(result){pthread_cond_destroy(&p->changed);pthread_mutex_destroy(&p->lock);free(p);return NULL;}return p;
}
void mp_game_prepare_select(struct mp_game_prepare *p,const char *rom,const char *core)
{
 if(!p)return;
 if(!rom||!core||strlen(rom)>=sizeof p->rom||strlen(core)>=sizeof p->core||!mp_library_default_core(rom)){rom="";core="";}
 pthread_mutex_lock(&p->lock);
 if(strcmp(rom,p->rom)||strcmp(core,p->core)){
  strcpy(p->rom,rom);strcpy(p->core,core);atomic_fetch_add_explicit(&p->generation,1,memory_order_relaxed);
  clock_gettime(p->clock,&p->due);p->due.tv_nsec+=(MP_GAME_PREPARE_SETTLE_MS%1000)*1000000L;p->due.tv_sec+=MP_GAME_PREPARE_SETTLE_MS/1000+p->due.tv_nsec/1000000000L;p->due.tv_nsec%=1000000000L;
  pthread_cond_signal(&p->changed);
 }
 pthread_mutex_unlock(&p->lock);
}
void mp_game_prepare_stats(struct mp_game_prepare *p,struct mp_game_prepare_stats *out)
{if(!out)return;memset(out,0,sizeof *out);if(p){pthread_mutex_lock(&p->lock);*out=p->stats;pthread_mutex_unlock(&p->lock);}}
void mp_game_prepare_destroy(struct mp_game_prepare *p)
{
 if(!p)return;
 pthread_mutex_lock(&p->lock);p->stopping=1;atomic_fetch_add_explicit(&p->generation,1,memory_order_relaxed);pthread_cond_signal(&p->changed);pthread_mutex_unlock(&p->lock);
 pthread_join(p->thread,NULL);pthread_cond_destroy(&p->changed);pthread_mutex_destroy(&p->lock);free(p);
}
