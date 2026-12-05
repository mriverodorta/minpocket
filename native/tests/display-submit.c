/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include <stdatomic.h>
#define DRM_MODE_PAGE_FLIP_EVENT 1
struct mp1_display {struct mp1_flip_submit *submit_worker;int fd;uint32_t crtc;struct {uint32_t fb;} back;uint64_t presented_ns;unsigned last_sequence;};
static uint64_t mp1_boot_ns(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;}
static atomic_int calls,fail;
static uint32_t submitted_fb;static uint64_t submitted_at;
static int drmModePageFlip(int fd,uint32_t crtc,uint32_t fb,unsigned flags,void *data){assert(fd==9&&crtc==12&&flags==1&&data);submitted_fb=fb;submitted_at=mp1_boot_ns();atomic_fetch_add(&calls,1);return atomic_load(&fail)?-1:0;}
int mp1_display_service_flip(struct mp1_display *d);
static FILE *kms_profile_log(void){return NULL;}
#include "../display-submit.inc"
int mp1_display_service_flip(struct mp1_display *d){return flip_submit_state(d)==3?-1:0;}
int main(void){
 struct mp1_display d={.fd=9,.crtc=12,.back={41}};mp1_display_pacing_prepare(&d);assert(d.submit_worker);mp1_display_pacing_prepare(&d);
 uint64_t due=mp1_boot_ns()+50000000;assert(flip_submit_schedule(&d,due));d.back.fb=42;usleep(10000);assert(!atomic_load(&calls));usleep(65000);assert(atomic_load(&calls)==1&&submitted_fb==41&&submitted_at>=due);assert(flip_submit_state(&d)==2);assert(flip_submit_state(&d)==0);
 assert(flip_submit_schedule(&d,mp1_boot_ns()+1000000000));uint64_t start=mp1_boot_ns();assert(!flip_submit_flush(&d));assert(mp1_boot_ns()-start<100000000);assert(atomic_load(&calls)==2&&submitted_fb==42);assert(flip_submit_state(&d)==2);
 atomic_store(&fail,1);assert(flip_submit_schedule(&d,mp1_boot_ns()));assert(flip_submit_flush(&d)==-1);assert(flip_submit_state(&d)==3);assert(atomic_load(&calls)==3);
 atomic_store(&fail,0);assert(flip_submit_schedule(&d,mp1_boot_ns()+1000000000));mp1_display_pacing_release(&d);assert(!d.submit_worker&&atomic_load(&calls)==4);mp1_display_pacing_release(&d);
 puts("Display submission: deadline, copied framebuffer, exactly-once, flush, failure and release passed.");return 0;
}
