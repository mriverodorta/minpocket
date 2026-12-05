/* SPDX-License-Identifier: GPL-2.0-only */
/* Only the display queue owns this worker. It never renders or handles input. */
#include <pthread.h>
#include <stdlib.h>
#include <errno.h>
#include <sched.h>
#include <sys/prctl.h>
static int flip_submit_flush(struct mp1_display *d);
struct mp1_flip_submit {
 pthread_mutex_t mutex;pthread_cond_t changed;pthread_t thread;
 struct mp1_display *display;int stop,state,fd,result;uint32_t crtc,fb;
 struct timespec deadline;uint64_t due,previous;unsigned sequence;
};
static void *flip_submit_worker(void *arg){
 struct mp1_flip_submit *p=arg;(void)pthread_setname_np(pthread_self(),"mp-kms-submit");
 /* One bounded nonblocking KMS ioctl per frame, then sleep. IRQ and higher
  * priority real-time work retain precedence. Unprivileged hosts fall back. */
 struct sched_param priority={.sched_priority=1};(void)pthread_setschedparam(pthread_self(),SCHED_FIFO,&priority);
 pthread_mutex_lock(&p->mutex);
 while(!p->stop){
  if(p->state!=1){pthread_cond_wait(&p->changed,&p->mutex);continue;}
  struct timespec now;clock_gettime(CLOCK_MONOTONIC,&now);
  if(now.tv_sec<p->deadline.tv_sec||(now.tv_sec==p->deadline.tv_sec&&now.tv_nsec<p->deadline.tv_nsec)){pthread_cond_timedwait(&p->changed,&p->mutex,&p->deadline);continue;}
  uint64_t at=mp1_boot_ns();p->result=drmModePageFlip(p->fd,p->crtc,p->fb,DRM_MODE_PAGE_FLIP_EVENT,p->display);p->state=p->result?3:2;pthread_cond_broadcast(&p->changed);
  {FILE *log=kms_profile_log();if(log){fprintf(log,"worker_submit_ns=%llu due_ns=%llu previous_ns=%llu sequence=%u fb=%u result=%d\n",(unsigned long long)at,(unsigned long long)p->due,(unsigned long long)p->previous,p->sequence,p->fb,p->result);fclose(log);}}
 }
 pthread_mutex_unlock(&p->mutex);return NULL;
}
void mp1_display_pacing_prepare(struct mp1_display *d){
 if(!d||d->submit_worker)return;
 struct mp1_flip_submit *p=calloc(1,sizeof *p);if(!p)return;
 p->display=d;if(pthread_mutex_init(&p->mutex,NULL)){free(p);return;}pthread_condattr_t attr;pthread_condattr_init(&attr);int error=pthread_condattr_setclock(&attr,CLOCK_MONOTONIC);if(!error)error=pthread_cond_init(&p->changed,&attr);pthread_condattr_destroy(&attr);if(error){pthread_mutex_destroy(&p->mutex);free(p);return;}
 pthread_attr_t thread_attr;pthread_attr_init(&thread_attr);pthread_attr_setstacksize(&thread_attr,128*1024);error=pthread_create(&p->thread,&thread_attr,flip_submit_worker,p);pthread_attr_destroy(&thread_attr);if(error){pthread_cond_destroy(&p->changed);pthread_mutex_destroy(&p->mutex);free(p);return;}d->submit_worker=p;
}
void mp1_display_pacing_release(struct mp1_display *d){struct mp1_flip_submit *p=d?d->submit_worker:NULL;if(!p)return;(void)flip_submit_flush(d);(void)mp1_display_service_flip(d);pthread_mutex_lock(&p->mutex);p->stop=1;pthread_cond_signal(&p->changed);pthread_mutex_unlock(&p->mutex);pthread_join(p->thread,NULL);pthread_cond_destroy(&p->changed);pthread_mutex_destroy(&p->mutex);free(p);d->submit_worker=NULL;}
static int flip_submit_schedule(struct mp1_display *d,uint64_t due){
 struct mp1_flip_submit *p=d->submit_worker;if(!p)return 0;struct timespec now;clock_gettime(CLOCK_MONOTONIC,&now);uint64_t boot=mp1_boot_ns(),wait=due>boot?due-boot:0;uint64_t deadline=(uint64_t)now.tv_sec*1000000000+now.tv_nsec+wait;
 pthread_mutex_lock(&p->mutex);p->fd=d->fd;p->crtc=d->crtc;p->fb=d->back.fb;p->due=due;p->previous=d->presented_ns;p->sequence=d->last_sequence;p->deadline=(struct timespec){(time_t)(deadline/1000000000),(long)(deadline%1000000000)};p->result=0;p->state=1;pthread_cond_signal(&p->changed);pthread_mutex_unlock(&p->mutex);return 1;
}
static int flip_submit_state(struct mp1_display *d){
 struct mp1_flip_submit *p=d->submit_worker;if(!p)return 0;pthread_mutex_lock(&p->mutex);int state=p->state;if(state>=2)p->state=0;pthread_mutex_unlock(&p->mutex);return state;
}

static int flip_submit_flush(struct mp1_display *d){struct mp1_flip_submit *p=d->submit_worker;if(!p)return 0;pthread_mutex_lock(&p->mutex);if(p->state==1){clock_gettime(CLOCK_MONOTONIC,&p->deadline);p->due=mp1_boot_ns();pthread_cond_signal(&p->changed);while(p->state==1&&!p->stop)pthread_cond_wait(&p->changed,&p->mutex);}int result=p->state==3?-1:0;pthread_mutex_unlock(&p->mutex);return result;}
