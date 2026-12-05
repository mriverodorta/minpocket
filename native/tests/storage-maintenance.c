// SPDX-License-Identifier: GPL-2.0-only
/* eMMC todo 8.2/8.3 checks: eMMC health parsing, levels and text; weekly trim schedule and its state file.
 * cc -std=c11 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Werror [-Wno-format-truncation on GCC] -Inative native/tests/storage-maintenance.c \
 *    -o localdev/storage-maintenance-test && localdev/storage-maintenance-test */
#define _GNU_SOURCE
#include "storage-maintenance.h"
#include <assert.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/wait.h>

static void put(const char *path,const char *text){FILE *f=fopen(path,"w");assert(f&&fputs(text,f)>=0&&!fclose(f));}

int main(void)
{
 struct mp_storage_health h;char wear[32],state[32];
 /* The MP1 eMMC today (identity.txt 2026-11-30): life_time 0x01 0x01, pre_eol 0x01. */
 assert(!mp_storage_health_parse("0x01 0x01\n","0x01\n",&h)&&h.present&&h.life_a==1&&h.life_b==1&&h.pre_eol==1);
 assert(mp_storage_health_level(&h)==0);
 mp_storage_health_text(&h,wear,sizeof wear,state,sizeof state);
 assert(!strcmp(wear,"0-10% used")&&!strcmp(state,"Normal"));
 assert(!mp_storage_health_parse("0x02 0x09","0x01",&h)&&mp_storage_health_level(&h)==1);   /* B type at 80-90% */
 mp_storage_health_text(&h,wear,sizeof wear,state,sizeof state);
 assert(!strcmp(wear,"80-90% used")&&!strcmp(state,"Back up soon"));
 assert(!mp_storage_health_parse("0x01 0x01","0x02",&h)&&mp_storage_health_level(&h)==1);   /* reserve warning */
 assert(!mp_storage_health_parse("0x0a 0x01","0x01",&h)&&mp_storage_health_level(&h)==2);
 mp_storage_health_text(&h,wear,sizeof wear,state,sizeof state);
 assert(!strcmp(wear,"90-100% used")&&!strcmp(state,"Back up now"));
 assert(!mp_storage_health_parse("0x0b 0x0b","0x03",&h)&&mp_storage_health_level(&h)==2);
 mp_storage_health_text(&h,wear,sizeof wear,state,sizeof state);assert(!strcmp(wear,"Beyond rated life"));
 assert(!mp_storage_health_parse("0x00 0x00","0x00",&h)&&mp_storage_health_level(&h)==0);   /* not reported */
 mp_storage_health_text(&h,wear,sizeof wear,state,sizeof state);
 assert(!strcmp(wear,"Not reported")&&!strcmp(state,"Not reported"));
 assert(mp_storage_health_parse("garbage","0x01",&h)&&!h.present);
 assert(mp_storage_health_parse("0x01 0x01",NULL,&h)&&!h.present);
 mp_storage_health_text(&h,wear,sizeof wear,state,sizeof state);
 assert(!strcmp(wear,"Not available")&&!strcmp(state,"Not available"));

 /* Health from a sysfs-shaped fixture; a missing eMMC (deferred host, SD builds) reports not present. */
 char root[]="/tmp/mp-storage-maintenance-XXXXXX";assert(mkdtemp(root));
 char dir[1024],path[1024];
 snprintf(dir,sizeof dir,"%s/mmc_host/mmc3/mmc3:0001",root);
 snprintf(path,sizeof path,"%s/mmc_host",root);assert(!mkdir(path,0700));
 snprintf(path,sizeof path,"%s/mmc_host/mmc3",root);assert(!mkdir(path,0700));
 assert(!mkdir(dir,0700));
 snprintf(path,sizeof path,"%s/life_time",dir);put(path,"0x01 0x02\n");
 snprintf(path,sizeof path,"%s/pre_eol_info",dir);put(path,"0x01\n");
 char pattern[1024];snprintf(pattern,sizeof pattern,"%s/mmc_host/mmc*/mmc*:*",root);
 assert(!mp_storage_health_read(pattern,&h)&&h.present&&h.life_b==2);
 snprintf(pattern,sizeof pattern,"%s/absent/mmc*",root);
 assert(mp_storage_health_read(pattern,&h)&&!h.present);

 /* Weekly schedule: first run, after 7 days, not before, and a clock that jumped backwards. */
 time_t now=1796000000;
 assert(mp_storage_trim_due(now,0));
 assert(!mp_storage_trim_due(now,now-3600));
 assert(!mp_storage_trim_due(now,now-MP_TRIM_INTERVAL_S+1));
 assert(mp_storage_trim_due(now,now-MP_TRIM_INTERVAL_S));
 assert(!mp_storage_trim_due(now,now+3600));          /* small skew: not due */
 assert(mp_storage_trim_due(now,now+2*86400));        /* clock went back days: run again */

 /* State file round trip (atomic replace) and rejection of damaged contents. */
 char state_path[1024];snprintf(state_path,sizeof state_path,"%s/trim",root);
 time_t last;unsigned long long bytes;int result;
 assert(mp_storage_trim_state_read(state_path,&last,&bytes,&result)&&last==0);
 assert(!mp_storage_trim_state_write(state_path,now,123456789ULL,0));
 assert(!mp_storage_trim_state_read(state_path,&last,&bytes,&result)&&last==now&&bytes==123456789ULL&&result==0);
 snprintf(path,sizeof path,"%s.tmp",state_path);assert(access(path,F_OK));
 assert(!mp_storage_trim_state_write(state_path,now+1,0,1));
 assert(!mp_storage_trim_state_read(state_path,&last,&bytes,&result)&&last==now+1&&result==1);
 put(state_path,"not a state\n");assert(mp_storage_trim_state_read(state_path,&last,&bytes,&result)&&last==0);

 /* Eligibility follows device/type of the mount's disk: only "MMC" (eMMC), never "SD" or unknown. */
#if defined(__linux__)
 struct stat st;assert(!stat(root,&st));
 char sys[1024];snprintf(sys,sizeof sys,"%s/sys",root);
 char block[1024];snprintf(block,sizeof block,"%s/dev",sys);assert(!mkdir(sys,0700)&&!mkdir(block,0700));
 snprintf(block,sizeof block,"%s/dev/block",sys);assert(!mkdir(block,0700));
 char disk[1024];snprintf(disk,sizeof disk,"%s/disk",sys);assert(!mkdir(disk,0700));
 snprintf(path,sizeof path,"%s/device",disk);assert(!mkdir(path,0700));
 snprintf(path,sizeof path,"%s/part",disk);assert(!mkdir(path,0700));
 char link[1100];snprintf(link,sizeof link,"%s/%u:%u",block,major(st.st_dev),minor(st.st_dev));assert(!symlink(path,link));
 assert(!mp_storage_trim_eligible(sys,root));
 snprintf(path,sizeof path,"%s/device/type",disk);put(path,"SD\n");assert(!mp_storage_trim_eligible(sys,root));
 put(path,"MMC\n");assert(mp_storage_trim_eligible(sys,root));
 put(path,"MMCX\n");assert(!mp_storage_trim_eligible(sys,root));
#endif

 /* The tick never forks while not idle, and a non-idle tick kills a running child. */
 struct mp_storage_trim t={0};
 assert(mp_storage_trim_tick(&t,0,0)==0&&t.next_check_ms==0);
 pid_t sleeper=fork();if(!sleeper){pause();_exit(0);}
 t.pid=sleeper;assert(mp_storage_trim_tick(&t,1000,0)==sleeper);
 int status;assert(waitpid(sleeper,&status,0)==sleeper&&WIFSIGNALED(status)&&WTERMSIG(status)==SIGKILL);
 assert(!mp_storage_trim_child(&t,sleeper+1,0)&&t.pid==sleeper);
 assert(mp_storage_trim_child(&t,sleeper,status)&&t.pid==0);

 char command[1024];snprintf(command,sizeof command,"rm -rf '%s'",root);assert(!system(command));
 puts("storage-maintenance: all checks passed");
 return 0;
}
