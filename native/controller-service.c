/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "controller-catalog.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
struct mp_controller_service {pthread_t thread;pthread_mutex_t lock;pthread_cond_t changed;int stop,loaded,pending;char published[2048];char directory[PATH_MAX],ready[PATH_MAX],move_id[64],error[128];unsigned player,count;mp_controller_info devices[MP_CONTROLLERS_MAX];struct mp_controller_order order;};
static int atomic_file(const char *path,const char *text,mode_t mode)
{
 char tmp[PATH_MAX];if(snprintf(tmp,sizeof tmp,"%s.XXXXXXXX",path)>=(int)sizeof tmp)return -1;int fd=mkstemp(tmp);if(fd<0)return -1;size_t n=strlen(text);int ok=!fchmod(fd,mode)&&write(fd,text,n)==(ssize_t)n&&!fsync(fd);if(close(fd))ok=0;if(ok)ok=!rename(tmp,path);if(!ok)unlink(tmp);return ok?0:-1;
}
static unsigned discover(mp_controller_info out[MP_CONTROLLERS_MAX])
{
 DIR *dir=opendir("/sys/class/input");if(!dir)return 0;struct dirent *e;unsigned count=0;
 while((e=readdir(dir))){unsigned index;char extra;if(sscanf(e->d_name,"event%u%c",&index,&extra)!=1)continue;char path[160],name[80];snprintf(path,sizeof path,"/sys/class/input/event%u/device/name",index);FILE *f=fopen(path,"r");if(!f)continue;int found=fgets(name,sizeof name,f)&&!strcmp(name,"MP1 controls\n");fclose(f);if(found){out[0]=(mp_controller_info){.id="builtin-mp1",.name="MP1 controls",.player=1,.transport=MP_CONTROLLER_BUILTIN};count=1;break;}}
 closedir(dir);return count;
}
static void load(struct mp_controller_service *s)
{
 char path[PATH_MAX];snprintf(path,sizeof path,"%s/controller-order",s->directory);int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return;struct stat st;if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size>1024){close(fd);return;}FILE *f=fdopen(fd,"r");if(!f){close(fd);return;}struct mp_controller_order order={0};char line[80];int ok=1;
 while(fgets(line,sizeof line,f)){line[strcspn(line,"\n")]=0;if(!mp_controller_id_valid(line)||order.count==MP_CONTROLLERS_MAX){ok=0;break;}for(unsigned j=0;j<order.count;j++)if(!strcmp(order.ids[j],line))ok=0;if(!ok)break;snprintf(order.ids[order.count++],64,"%s",line);}fclose(f);if(ok)s->order=order;
}
/* The 2 s rescan waits on CLOCK_MONOTONIC: a wall clock set back (RTC time corrected) must not stall it. */
static void *worker(void *ctx)
{
 struct mp_controller_service *s=ctx;
 for(;;){pthread_mutex_lock(&s->lock);if(s->stop){pthread_mutex_unlock(&s->lock);break;}pthread_mutex_unlock(&s->lock);
  int ready=(!s->ready[0]||!access(s->ready,F_OK))&&!access(s->directory,F_OK);
  if(ready){if(!s->loaded){load(s);s->loaded=1;}
   mp_controller_info found[MP_CONTROLLERS_MAX]={0},ordered[MP_CONTROLLERS_MAX]={0};unsigned n=discover(found);char error[128];pthread_mutex_lock(&s->lock);snprintf(error,sizeof error,"%s",s->error);pthread_mutex_unlock(&s->lock);
   pthread_mutex_lock(&s->lock);int pending=s->pending;char id[64];snprintf(id,sizeof id,"%s",s->move_id);unsigned player=s->player;s->pending=0;pthread_mutex_unlock(&s->lock);
   if(pending){error[0]=0;struct mp_controller_order next=s->order;if(mp_controller_move(&next,found,n,id,player))snprintf(error,sizeof error,"Controller disconnected. Choose a connected controller.");else{char text[1024]={0},path[PATH_MAX];size_t at=0;for(unsigned i=0;i<next.count;i++)at+=(size_t)snprintf(text+at,sizeof text-at,"%s\n",next.ids[i]);snprintf(path,sizeof path,"%s/controller-order",s->directory);if(atomic_file(path,text,0600))snprintf(error,sizeof error,"Could not save controller order.");else s->order=next;}}
   n=mp_controller_ordered(&s->order,found,n,ordered);char text[2048];size_t at=(size_t)snprintf(text,sizeof text,"1 %u\n",n);for(unsigned i=0;i<n;i++)at+=(size_t)snprintf(text+at,sizeof text-at,"%s %u %u %s\n",ordered[i].id,ordered[i].player,ordered[i].transport,ordered[i].name);
   if(strcmp(s->published,text)){if(atomic_file(MP_CONTROLLERS_PATH,text,0644))snprintf(error,sizeof error,"Controller status could not be published.");else snprintf(s->published,sizeof s->published,"%s",text);}
   pthread_mutex_lock(&s->lock);s->count=n;memcpy(s->devices,ordered,sizeof ordered);snprintf(s->error,sizeof s->error,"%s",error);pthread_mutex_unlock(&s->lock);
  }
  pthread_mutex_lock(&s->lock);if(!s->stop&&!s->pending){struct timespec until;clock_gettime(CLOCK_MONOTONIC,&until);until.tv_sec+=2;pthread_cond_timedwait(&s->changed,&s->lock,&until);}pthread_mutex_unlock(&s->lock);
 }return NULL;
}
struct mp_controller_service *mp_controller_service_open(const char *directory,const char *ready)
{
 if(!directory||strlen(directory)>=PATH_MAX-32||(ready&&strlen(ready)>=PATH_MAX))return NULL;
 struct mp_controller_service *s=calloc(1,sizeof *s);if(!s)return NULL;snprintf(s->directory,sizeof s->directory,"%s",directory);snprintf(s->ready,sizeof s->ready,"%s",ready?ready:"");if(pthread_mutex_init(&s->lock,NULL)){free(s);return NULL;}pthread_condattr_t monotonic;int cond_error=pthread_condattr_init(&monotonic);if(!cond_error)cond_error=pthread_condattr_setclock(&monotonic,CLOCK_MONOTONIC);if(!cond_error){cond_error=pthread_cond_init(&s->changed,&monotonic);pthread_condattr_destroy(&monotonic);}if(cond_error){pthread_mutex_destroy(&s->lock);free(s);return NULL;}pthread_attr_t attr;pthread_attr_init(&attr);pthread_attr_setstacksize(&attr,128*1024);int rc=pthread_create(&s->thread,&attr,worker,s);pthread_attr_destroy(&attr);if(rc){pthread_cond_destroy(&s->changed);pthread_mutex_destroy(&s->lock);free(s);return NULL;}return s;
}
void mp_controller_service_snapshot(struct mp_controller_service *s,mp_controller_info *out,unsigned *count,char error[128]){if(!s){*count=0;snprintf(error,128,"Controller service unavailable.");return;}pthread_mutex_lock(&s->lock);*count=s->count;memcpy(out,s->devices,sizeof s->devices);snprintf(error,128,"%s",s->error);pthread_mutex_unlock(&s->lock);}
void mp_controller_service_move(struct mp_controller_service *s,const char *id,unsigned player){if(!s||!mp_controller_id_valid(id))return;pthread_mutex_lock(&s->lock);snprintf(s->move_id,sizeof s->move_id,"%s",id);s->player=player;s->pending=1;pthread_cond_signal(&s->changed);pthread_mutex_unlock(&s->lock);}
void mp_controller_service_close(struct mp_controller_service *s){if(!s)return;pthread_mutex_lock(&s->lock);s->stop=1;pthread_cond_signal(&s->changed);pthread_mutex_unlock(&s->lock);pthread_join(s->thread,NULL);pthread_cond_destroy(&s->changed);pthread_mutex_destroy(&s->lock);free(s);}
