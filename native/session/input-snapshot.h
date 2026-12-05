/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SESSION_INPUT_SNAPSHOT_H
#define MP_SESSION_INPUT_SNAPSHOT_H
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
/* EVIOCGKEY flushes the queried client's key queue. Open an independent
 * non-grabbing client of the already discovered primary device. Never dup()
 * the event consumer: that would share its file description and queue. */
static inline int mp_input_snapshot_open(int source)
{
 if(source<0){errno=EBADF;return -1;}
 struct stat original,query;char name[64]={0},path[64];
 if(fstat(source,&original))return -1;
 if(!S_ISCHR(original.st_mode)){errno=ENODEV;return -1;}
 if(ioctl(source,EVIOCGNAME(sizeof name-1),name)<0||strcmp(name,"MP1 controls")){errno=ENODEV;return -1;}
 snprintf(path,sizeof path,"/proc/self/fd/%d",source);
 int fd=open(path,O_RDONLY|O_NONBLOCK|O_CLOEXEC);if(fd<0)return -1;
 if(fstat(fd,&query)||!S_ISCHR(query.st_mode)||query.st_dev!=original.st_dev||query.st_ino!=original.st_ino||query.st_rdev!=original.st_rdev){close(fd);errno=ENODEV;return -1;}
 return fd;
}
/* Return the current hardware state, including keys held before this client
 * opened. A successful evdev query returns bytes, not zero. */
static inline int mp_input_snapshot_key(int fd,unsigned code)
{
 if(code>=KEY_CNT){errno=EINVAL;return -1;}
 unsigned long bits[(KEY_CNT+8*sizeof(unsigned long)-1)/(8*sizeof(unsigned long))]={0};
 int n=ioctl(fd,EVIOCGKEY(sizeof bits),bits);if(n<0)return -1;
 if((unsigned)n<=code/8){errno=EIO;return -1;}
 return (bits[code/(8*sizeof(unsigned long))]>>(code%(8*sizeof(unsigned long))))&1ul;
}
#endif
