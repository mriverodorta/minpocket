// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_STORAGE_MAINTENANCE_H
#define MP_STORAGE_MAINTENANCE_H
/* eMMC todo 8.2 and 8.3.
 *
 * Trim: the ext4 `data` partition is mounted without `discard`. Instead, once a week, while the launcher is idle on
 * Home (no app or game, no storage work, no power action, no input for MP_TRIM_IDLE_MS), a child process at idle
 * CPU and I/O priority runs FITRIM on /media/Data. Only an eMMC-backed mount is trimmed (the SD card is skipped).
 * Any activity kills the child (FITRIM stops on a fatal signal); the next idle period retries. The last result is
 * kept in MP_TRIM_STATE so a reboot does not repeat it.
 *
 * Health: the MMC core exposes the JEDEC EXT_CSD fields DEVICE_LIFE_TIME_EST_TYP_A/B (`life_time`, 0x01 = 0-10%
 * of rated erase cycles used ... 0x0A = 90-100%, 0x0B = beyond) and PRE_EOL_INFO (`pre_eol_info`, reserved blocks:
 * 0x01 normal, 0x02 warning = 80% used, 0x03 urgent = 90% used). Settings -> Storage shows them when the eMMC is
 * present; the warning levels below decide the early-warning text.
 *
 * Header-only (static functions) so the launcher package needs no new source file. No I/O at include time. */
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <limits.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#if defined(__linux__)
#include <linux/fs.h>
#include <sys/sysmacros.h>
#endif

#define MP_EMMC_SYSFS "/sys/bus/platform/devices/fe310000.mmc/mmc_host/mmc*/mmc*:*"
#define MP_TRIM_MOUNT "/media/Data"
#define MP_TRIM_STATE "/media/Data/System/.minpocket-trim"
#define MP_TRIM_INTERVAL_S (7*24*3600)
#define MP_TRIM_IDLE_MS (10u*60u*1000u)
#define MP_TRIM_CHECK_MS (60u*1000u)

struct mp_storage_health { int present; unsigned life_a,life_b,pre_eol; };

static inline int mp_storage_health_parse(const char *life_time,const char *pre_eol,struct mp_storage_health *h)
{
 unsigned a=0,b=0,e=0;
 *h=(struct mp_storage_health){0};
 if(!life_time||sscanf(life_time,"%x %x",&a,&b)!=2||!pre_eol||sscanf(pre_eol,"%x",&e)!=1||a>0xff||b>0xff||e>0xff)return -1;
 *h=(struct mp_storage_health){.present=1,.life_a=a,.life_b=b,.pre_eol=e};
 return 0;
}

static inline int mp_storage_read_small(const char *path,char *out,size_t size)
{
 int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return -1;
 ssize_t n=read(fd,out,size-1);close(fd);if(n<=0)return -1;
 out[n]=0;return 0;
}

/* pattern: MP_EMMC_SYSFS on the device; tests pass a fixture directory. Reads two small sysfs files. */
static inline int mp_storage_health_read(const char *pattern,struct mp_storage_health *h)
{
 glob_t found={0};int result=-1;
 *h=(struct mp_storage_health){0};
 if(!glob(pattern,0,NULL,&found)&&found.gl_pathc){
  char path[PATH_MAX],life[64],eol[32];
  if(snprintf(path,sizeof path,"%s/life_time",found.gl_pathv[0])<(int)sizeof path&&!mp_storage_read_small(path,life,sizeof life)&&
     snprintf(path,sizeof path,"%s/pre_eol_info",found.gl_pathv[0])<(int)sizeof path&&!mp_storage_read_small(path,eol,sizeof eol))
   result=mp_storage_health_parse(life,eol,h);
 }
 globfree(&found);return result;
}

/* 0 normal, 1 plan ahead (>= 80% of rated wear or reserve warning), 2 back up now (>= 90%, beyond, or urgent). */
static inline int mp_storage_health_level(const struct mp_storage_health *h)
{
 if(!h->present)return 0;
 unsigned wear=h->life_a>h->life_b?h->life_a:h->life_b;
 if(wear>=0x0A||h->pre_eol>=0x03)return 2;
 if(wear>=0x09||h->pre_eol==0x02)return 1;
 return 0;
}

static inline void mp_storage_health_text(const struct mp_storage_health *h,char *wear,size_t wear_size,char *state,size_t state_size)
{
 unsigned w=h->life_a>h->life_b?h->life_a:h->life_b;
 if(!h->present)snprintf(wear,wear_size,"Not available");
 else if(w==0)snprintf(wear,wear_size,"Not reported");
 else if(w<=0x0A)snprintf(wear,wear_size,"%u-%u%% used",(w-1)*10,w*10);
 else snprintf(wear,wear_size,"Beyond rated life");
 static const char *const levels[]={"Normal","Back up soon","Back up now"};
 int level=mp_storage_health_level(h);
 snprintf(state,state_size,"%s",!h->present?"Not available":h->pre_eol==0&&level==0?"Not reported":levels[level]);
}

/* ---- weekly idle trim ---- */
struct mp_storage_trim { pid_t pid; uint64_t next_check_ms; int stopping; };

static inline int mp_storage_trim_due(time_t now,time_t last)
{ return last<=0||now<last-86400||now-last>=MP_TRIM_INTERVAL_S; }

/* State file: "<unix time> <bytes trimmed> <result>\n"; result 0 = trimmed, 1 = not an eMMC mount (skipped). */
static inline int mp_storage_trim_state_read(const char *path,time_t *last,unsigned long long *bytes,int *result)
{
 char text[96];long long when=0;unsigned long long b=0;int r=0;
 *last=0;if(bytes)*bytes=0;if(result)*result=0;
 if(mp_storage_read_small(path,text,sizeof text)||sscanf(text,"%lld %llu %d",&when,&b,&r)!=3||when<0)return -1;
 *last=(time_t)when;if(bytes)*bytes=b;if(result)*result=r;return 0;
}

static inline int mp_storage_trim_state_write(const char *path,time_t when,unsigned long long bytes,int result)
{
 char temporary[PATH_MAX],text[96];
 if(snprintf(temporary,sizeof temporary,"%s.tmp",path)>=(int)sizeof temporary)return -1;
 int length=snprintf(text,sizeof text,"%lld %llu %d\n",(long long)when,bytes,result);
 int fd=open(temporary,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC|O_NOFOLLOW,0600);if(fd<0)return -1;
 int ok=write(fd,text,(size_t)length)==length&&!fsync(fd);
 if(close(fd))ok=0;
 if(!ok||rename(temporary,path)){(void)unlink(temporary);return -1;}
 return 0;
}

/* 1 when the filesystem at `mount` sits on an MMC (eMMC) device: /sys/dev/block/M:m is the partition, its parent
 * the disk, whose device/type is "MMC" for the eMMC and "SD" for a card. sysfs: "/sys" (tests pass a fixture). */
static inline int mp_storage_trim_eligible(const char *sysfs,const char *mount)
{
#if defined(__linux__)
 struct stat st;char path[PATH_MAX],type[16];
 if(stat(mount,&st))return 0;
 if(snprintf(path,sizeof path,"%s/dev/block/%u:%u/../device/type",sysfs,major(st.st_dev),minor(st.st_dev))>=(int)sizeof path)return 0;
 if(mp_storage_read_small(path,type,sizeof type))return 0;
 return !strncmp(type,"MMC",3)&&(type[3]=='\n'||!type[3]);
#else
 (void)sysfs;(void)mount;return 0;
#endif
}

static inline int mp_storage_trim_run(const char *mount,unsigned long long *bytes)
{
#if defined(__linux__) && defined(FITRIM)
 int fd=open(mount,O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(fd<0)return -1;
 struct fstrim_range range={.start=0,.len=ULLONG_MAX,.minlen=0};
 int result=ioctl(fd,FITRIM,&range);int error=errno;close(fd);
 if(result){errno=error;return -1;}
 *bytes=range.len;return 0;
#else
 (void)mount;*bytes=0;errno=ENOSYS;return -1;
#endif
}

/* Child body: lowest CPU and I/O priority, trim if eligible, record the outcome. Never returns. */
static inline void mp_storage_trim_child_main(void)
{
 (void)setpriority(PRIO_PROCESS,0,19);
#if defined(__linux__) && defined(SYS_ioprio_set)
 (void)syscall(SYS_ioprio_set,1 /* IOPRIO_WHO_PROCESS */,0,3<<13 /* IOPRIO_CLASS_IDLE */);
#endif
 unsigned long long bytes=0;int result=1;
 if(mp_storage_trim_eligible("/sys",MP_TRIM_MOUNT)){
  if(mp_storage_trim_run(MP_TRIM_MOUNT,&bytes))_exit(1);   /* not recorded: retried next idle period */
  result=0;
 }
 _exit(mp_storage_trim_state_write(MP_TRIM_STATE,time(NULL),bytes,result)?2:0);
}

/* Call every launcher loop. `idle`: Home visible, session storage idle, no power action, no input for
 * MP_TRIM_IDLE_MS. Losing idle kills a running trim. Returns the child pid while one runs. */
static inline pid_t mp_storage_trim_tick(struct mp_storage_trim *t,uint64_t now_ms,int idle)
{
 if(t->pid){if(!idle)(void)kill(t->pid,SIGKILL);return t->pid;}
 if(!idle||now_ms<t->next_check_ms)return 0;
 t->next_check_ms=now_ms+MP_TRIM_CHECK_MS;
 time_t last;if(mp_storage_trim_state_read(MP_TRIM_STATE,&last,NULL,NULL)==0&&!mp_storage_trim_due(time(NULL),last))return 0;
 pid_t child=fork();
 if(child==0)mp_storage_trim_child_main();
 if(child>0)t->pid=child;
 return t->pid;
}

/* eMMC todo 7.1: ROM cache copies (rom-cache.h). Games requested by the game launcher are copied by
 * `minpocket-library idle-jobs` (idle CPU and I/O priority), which also runs the daily save/state backup to the
 * games card (8.4, save-backup.h). It starts only after MP_ROM_CACHE_IDLE_MS
 * without input on Home (`start`), keeps running while Home stays up (`keep`), and is killed when a game or app
 * starts, a dialog opens, or the device suspends or shuts down (SIGTERM: a ROM copy stops at once and leaves only
 * temporary files that the next run removes; a backup stops between files and closes its card write window).
 * Uses the same job record as the trim. */
#define MP_ROM_CACHE_PENDING_FILE "/media/Data/System/RomCache/pending"
#define MP_ROM_CACHE_IDLE_MS (30u*1000u)
static inline pid_t mp_storage_cache_tick(struct mp_storage_trim *t,uint64_t now_ms,int start,int keep,int backup_due,const char *tool)
{
 if(t->pid){if(!keep&&!t->stopping){(void)kill(t->pid,SIGTERM);t->stopping=1;}return t->pid;}
 if(!keep||!start||now_ms<t->next_check_ms)return 0;
 t->next_check_ms=now_ms+MP_TRIM_CHECK_MS;
 if(access(MP_ROM_CACHE_PENDING_FILE,F_OK)&&!backup_due)return 0;
 pid_t child=fork();
 if(child==0){execl(tool,"minpocket-library","idle-jobs",(char *)NULL);_exit(127);}
 if(child>0)t->pid=child;
 return t->pid;
}

/* Reap hook for the launcher's waitpid loop: 1 when `pid` was the trim child. */
static inline int mp_storage_trim_child(struct mp_storage_trim *t,pid_t pid,int status)
{
 (void)status;
 if(!t->pid||pid!=t->pid)return 0;
 t->pid=0;t->stopping=0;return 1;
}
#endif
