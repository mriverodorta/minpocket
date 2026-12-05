/* SPDX-License-Identifier: GPL-2.0-only */
/* Catalog artwork I/O is independent of layout, themes and UI frame timing.
 * The worker publishes owned, validated mappings. Only the UI updates cards. */
#ifndef MP_LIBRARY_TOOL
#include <sys/resource.h>
struct source_result {unsigned index,background;struct mapped_art art;};
struct source_loader {
 struct mp_runtime *runtime;pthread_t thread;pthread_mutex_t mutex;pthread_cond_t changed;
 int pipe[2],stop,direction;unsigned selected,used,head;unsigned char *ready;
 struct source_result queue[16];
};
static void *source_worker(void *context){
 struct source_loader *p=context;
#ifdef __linux__
 (void)pthread_setname_np(pthread_self(),"mp-home-assets");(void)setpriority(PRIO_PROCESS,0,10);
#endif
 pthread_mutex_lock(&p->mutex);
 while(!p->stop){
  unsigned chosen=~0u,background=0;
  if(p->used<16){
   for(unsigned distance=0;distance<=12&&chosen==~0u;distance++)for(unsigned side=0;side<(distance?2u:1u)&&chosen==~0u;side++){
    int index=(int)p->selected+(side?-p->direction:p->direction)*(int)distance;if(index<0||index>=(int)p->runtime->count)continue;
    for(unsigned role=0;role<2;role++)if(!p->ready[(unsigned)index*2+role]){chosen=(unsigned)index;background=role;break;}
   }
  }
  if(chosen==~0u){pthread_cond_wait(&p->changed,&p->mutex);continue;}
  pthread_mutex_unlock(&p->mutex);struct mapped_art art={0};(void)art_load(&art,"/media/Data",p->runtime->games[chosen].disk.asset,background?"background":"card");pthread_mutex_lock(&p->mutex);
  if(p->stop){if(art.map){munmap(art.map,art.bytes);close(art.fd);}break;}
  p->ready[chosen*2+background]=1;p->queue[(p->head+p->used)%16]=(struct source_result){chosen,background,art};p->used++;
  char wake=1;(void)write(p->pipe[1],&wake,1);
 }
 pthread_mutex_unlock(&p->mutex);return NULL;
}
static void source_stop(struct mp_runtime *r){
 struct source_loader *p=r->source;if(!p)return;pthread_mutex_lock(&p->mutex);p->stop=1;pthread_cond_signal(&p->changed);pthread_mutex_unlock(&p->mutex);pthread_join(p->thread,NULL);
 for(unsigned i=0;i<p->used;i++){struct mapped_art *a=&p->queue[(p->head+i)%16].art;if(a->map){munmap(a->map,a->bytes);close(a->fd);}}
 close(p->pipe[0]);close(p->pipe[1]);pthread_cond_destroy(&p->changed);pthread_mutex_destroy(&p->mutex);free(p->ready);free(p);r->source=NULL;
}
static void source_request(struct mp_runtime *r,unsigned selected){
 if(!r->initialized||selected>=r->count)return;
 if(!r->source){struct source_loader *p=calloc(1,sizeof *p);if(!p)return;p->ready=calloc(r->count,2);if(!p->ready){free(p);return;}p->runtime=r;p->direction=1;p->selected=selected;
  for(unsigned i=0;i<r->count;i++){p->ready[2*i]=!!r->games[i].image.art.width;p->ready[2*i+1]=!!r->games[i].background.art.width;}
  if(pthread_mutex_init(&p->mutex,NULL)){free(p->ready);free(p);return;}if(pthread_cond_init(&p->changed,NULL)){pthread_mutex_destroy(&p->mutex);free(p->ready);free(p);return;}
  if(pipe2(p->pipe,O_CLOEXEC|O_NONBLOCK)){pthread_cond_destroy(&p->changed);pthread_mutex_destroy(&p->mutex);free(p->ready);free(p);return;}
  if(pthread_create(&p->thread,NULL,source_worker,p)){close(p->pipe[0]);close(p->pipe[1]);pthread_cond_destroy(&p->changed);pthread_mutex_destroy(&p->mutex);free(p->ready);free(p);return;}r->source=p;
 }
 struct source_loader *p=r->source;pthread_mutex_lock(&p->mutex);if(p->selected!=selected){p->direction=selected>p->selected?1:-1;p->selected=selected;pthread_cond_signal(&p->changed);}pthread_mutex_unlock(&p->mutex);
}
static int source_drain(struct mp_runtime *r){
 struct source_loader *p=r->source;if(!p)return 0;struct source_result done[16];unsigned count=0;pthread_mutex_lock(&p->mutex);while(p->used){done[count++]=p->queue[p->head];p->head=(p->head+1)%16;p->used--;}if(count)pthread_cond_signal(&p->changed);pthread_mutex_unlock(&p->mutex);
 int changed=0;for(unsigned i=0;i<count;i++){struct source_result *result=&done[i];if(result->index>=r->count){if(result->art.map){munmap(result->art.map,result->art.bytes);close(result->art.fd);}continue;}if(!result->art.art.width)continue;struct mapped_art *destination=result->background?&r->games[result->index].background:&r->games[result->index].image;if(destination->art.width){if(result->art.map){munmap(result->art.map,result->art.bytes);close(result->art.fd);}continue;}*destination=result->art;changed=1;}
 if(changed)update_assets(r);
 return changed;
}
int mp_runtime_source_fd(const struct mp_runtime *r){return r&&r->source?r->source->pipe[0]:-1;}
#else
static void source_stop(struct mp_runtime *r){(void)r;}
static void source_request(struct mp_runtime *r,unsigned selected){(void)r;(void)selected;}
static int source_drain(struct mp_runtime *r){(void)r;return 0;}
int mp_runtime_source_fd(const struct mp_runtime *r){(void)r;return -1;}
#endif
