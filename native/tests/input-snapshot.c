/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
static int query_error,held_key,wrong_name,wrong_identity,close_count,open_count,short_query;
static int fake_open(const char *path,int flags,...)
{assert(!strcmp(path,"/proc/self/fd/7"));assert(flags==(O_RDONLY|O_NONBLOCK|O_CLOEXEC));++open_count;return 8;}
static int fake_close(int fd){assert(fd==8);++close_count;return 0;}
static int fake_fstat(int fd,struct stat *s)
{assert(fd==7||fd==8);memset(s,0,sizeof *s);s->st_mode=S_IFCHR;s->st_rdev=42;s->st_ino=100+(fd==8&&wrong_identity);return 0;}
static int fake_ioctl(int fd,unsigned long request,...)
{
 assert(fd==7||fd==8);va_list args;va_start(args,request);void *out=va_arg(args,void *);va_end(args);
 if(_IOC_NR(request)==_IOC_NR(EVIOCGNAME(0))){snprintf(out,_IOC_SIZE(request),"%s",wrong_name?"other controller":"MP1 controls");return 13;}
 assert(fd==8);assert(_IOC_NR(request)==_IOC_NR(EVIOCGKEY(0)));
 if(query_error){errno=ENODEV;return -1;}
 memset(out,0,_IOC_SIZE(request));if(held_key>=0)((unsigned long*)out)[held_key/(8*sizeof(unsigned long))]|=1ul<<(held_key%(8*sizeof(unsigned long)));
 /* The real kernel flushes only this query client's queue, never the owner. */
 return short_query?1:(int)_IOC_SIZE(request);
}
#define open fake_open
#define close fake_close
#define fstat fake_fstat
#define ioctl fake_ioctl
#include "../session/input-snapshot.h"
#undef open
#undef close
#undef fstat
#undef ioctl
int main(void)
{
 assert(mp_input_snapshot_open(-1)==-1&&!open_count);
 assert(mp_input_snapshot_open(7)==8&&open_count==1&&!close_count);
 held_key=BTN_SOUTH;assert(mp_input_snapshot_key(8,BTN_SOUTH)==1);
 assert(mp_input_snapshot_key(8,BTN_EAST)==0);held_key=BTN_EAST;
 assert(mp_input_snapshot_key(8,BTN_EAST)==1);held_key=-1;
 assert(mp_input_snapshot_key(8,BTN_EAST)==0);
 assert(mp_input_snapshot_key(8,KEY_CNT)==-1&&errno==EINVAL);
 short_query=1;assert(mp_input_snapshot_key(8,BTN_EAST)==-1&&errno==EIO);short_query=0;
 query_error=1;assert(mp_input_snapshot_key(8,BTN_EAST)==-1&&errno==ENODEV);query_error=0;
 wrong_name=1;assert(mp_input_snapshot_open(7)==-1&&close_count==0);wrong_name=0;
 wrong_identity=1;assert(mp_input_snapshot_open(7)==-1&&close_count==1);wrong_identity=0;
 puts("Independent query descriptor, positive/short ioctl results, configured/pre-held key, release/removal and identity rejection pass. Owner event descriptor never receives EVIOCGKEY.");
}
