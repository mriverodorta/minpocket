/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include <time.h>
#include <assert.h>
#include <stdio.h>
static unsigned long long test_ns=1000000000;
static int fake_clock_gettime(clockid_t clock,struct timespec *out){(void)clock;out->tv_sec=(time_t)(test_ns/1000000000);out->tv_nsec=(long)(test_ns%1000000000);return 0;}
#define clock_gettime fake_clock_gettime
#include "../display.c"
static int flips,fail;
int drmModePageFlip(int fd,uint32_t crtc,uint32_t fb,uint32_t flags,void *data){(void)fd;(void)crtc;(void)fb;(void)flags;(void)data;flips++;return fail?-1:0;}
static uint32_t modeset_fb;static int modesets;
int drmModeSetCrtc(int fd,uint32_t crtc,uint32_t fb,uint32_t x,uint32_t y,uint32_t *connectors,int count,drmModeModeInfoPtr mode){(void)fd;(void)crtc;(void)x;(void)y;(void)connectors;(void)count;(void)mode;modeset_fb=fb;modesets++;return 0;}
int main(void){
 struct mp1_display d={.front={.fb=10},.back={.fb=11},.pacing_fps=30,.presented_ns=test_ns,.mode={.clock=60000,.htotal=1000,.vtotal=1000}};
 test_ns+=10000000;assert(!mp1_display_flip(&d));assert(d.flip_pending&&d.deferred_flip_ns&&flips==0);assert(mp1_display_back_buffer(&d)==NULL);assert(mp1_display_flip(&d)==-1);
 assert(mp1_display_flip_wait(&d)>0);assert(!mp1_display_service_flip(&d));assert(flips==0);
 test_ns=d.deferred_flip_ns;assert(mp1_display_flip_wait(&d)==0);assert(!mp1_display_service_flip(&d));assert(flips==1&&d.flip_pending&&!d.deferred_flip_ns);
 test_ns=1033333333;flip_done(0,42,1,33333,&d);assert(!d.flip_pending&&d.front.fb==11&&d.back.fb==10&&d.last_sequence==42&&d.presented_ns==test_ns);
 test_ns+=1000000;assert(!mp1_display_flip(&d));assert(d.deferred_flip_ns);test_ns=d.deferred_flip_ns;fail=1;assert(mp1_display_service_flip(&d)==-1);assert(!d.flip_pending&&!d.deferred_flip_ns);
 d.pacing_fps=0;assert(mp1_display_flip(&d)==-1);assert(!d.flip_pending);fail=0;assert(!mp1_display_flip(&d));assert(d.flip_pending&&!d.deferred_flip_ns);
 /* After a game loses the display, nothing is shown until the launcher's next frame: that frame is modeset. */
 struct mp1_display g={.front={.fb=20},.back={.fb=21},.show_pending=1,.presented_ns=test_ns};flips=0;
 assert(!mp1_display_set_refresh(&g,60)&&!modesets);
 assert(!mp1_display_flip(&g));assert(modesets==1&&modeset_fb==21&&!flips&&!g.flip_pending&&!g.show_pending);
 assert(g.front.fb==21&&g.back.fb==20&&!g.presented_ns);
 puts("Display pacing: staged buffer ownership, deadline, confirmed swap, submission failure and unpaced path and deferred show after game focus loss passed");
}
