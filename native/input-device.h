/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_INPUT_DEVICE_H
#define MP_INPUT_DEVICE_H
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#ifndef MP_INPUT_SYSFS_ROOT
#define MP_INPUT_SYSFS_ROOT "/sys/class/input"
#endif
#ifndef MP_INPUT_DEV_ROOT
#define MP_INPUT_DEV_ROOT "/dev/input"
#endif
/* Test substitutions stay compile-time only. Runtime callers cannot supply
 * discovery roots or replace the input owner. */
#ifndef MP_INPUT_DEVICE_OPEN
#define MP_INPUT_DEVICE_OPEN open
#endif
#ifndef MP_INPUT_DEVICE_IOCTL
#define MP_INPUT_DEVICE_IOCTL ioctl
#endif
#ifndef MP_INPUT_DEVICE_STAT
#define MP_INPUT_DEVICE_STAT fstat
#endif
static inline int mp_input_name_matches(const char *name,const char *wanted)
{return wanted?!strcmp(name,wanted):strstr(name,"pwrkey")!=NULL;}

/* Accept only a complete bounded line. Missing/truncated/invalid sysfs data
 * returns to the original evdev discovery for that index. */
static inline int mp_input_sysfs_line(unsigned index,const char *field,char *out,size_t capacity)
{
 char path[256];int n=snprintf(path,sizeof path,MP_INPUT_SYSFS_ROOT "/event%u/%s",index,field);
 if(n<0||(size_t)n>=sizeof path)return -1;
 int fd=open(path,O_RDONLY|O_CLOEXEC);if(fd<0)return -1;
 size_t used=0;int valid=0;
 while(used<capacity){
  ssize_t got=read(fd,out+used,capacity-used);
  if(got<0&&errno==EINTR)continue;
  if(got<0)break;
  if(!got){valid=used>0&&used<capacity;break;}
  used+=(size_t)got;
 }
 close(fd);
 if(!valid||out[used-1]!='\n'||memchr(out,0,used))return -1;
 out[--used]=0;
 if(!used||strchr(out,'\n')||strchr(out,'\r'))return -1;
 return 0;
}
static inline int mp_input_sysfs_identity(unsigned index,unsigned *major_number,unsigned *minor_number)
{
 char text[32],*end;
 if(mp_input_sysfs_line(index,"dev",text,sizeof text))return -1;
 errno=0;unsigned long a=strtoul(text,&end,10);
 if(errno||end==text||*end!=':'||a>UINT32_MAX)return -1;
 const char *tail=end+1;errno=0;unsigned long b=strtoul(tail,&end,10);
 if(errno||end==tail||*end||b>UINT32_MAX)return -1;
 /* strtoul accepts whitespace/signs; sysfs identity syntax must not. */
 for(const char *p=text;*p;p++)if((*p<'0'||*p>'9')&&*p!=':')return -1;
 *major_number=(unsigned)a;*minor_number=(unsigned)b;return 0;
}
static inline int mp_input_open_sysfs(const char *wanted)
{
 for(unsigned index=0;index<32;index++){
  char sys_name[64];unsigned major_number=0,minor_number=0;
  int identity=!mp_input_sysfs_line(index,"device/name",sys_name,sizeof sys_name)&&
      !mp_input_sysfs_identity(index,&major_number,&minor_number);
  if(identity&&!mp_input_name_matches(sys_name,wanted))continue;
  char path[256],name[64]={0};
  int n=snprintf(path,sizeof path,MP_INPUT_DEV_ROOT "/event%u",index);
  if(n<0||(size_t)n>=sizeof path)continue;
  int fd=MP_INPUT_DEVICE_OPEN(path,O_RDONLY|O_NONBLOCK|O_CLOEXEC);if(fd<0)continue;
  struct stat st;
  int matches=MP_INPUT_DEVICE_STAT(fd,&st)==0&&S_ISCHR(st.st_mode)&&
      (!identity||(major(st.st_rdev)==major_number&&minor(st.st_rdev)==minor_number));
  if(matches&&MP_INPUT_DEVICE_IOCTL(fd,EVIOCGNAME(sizeof name-1),name)>=0&&
     mp_input_name_matches(name,wanted)&&!MP_INPUT_DEVICE_IOCTL(fd,EVIOCGRAB,1))return fd;
  close(fd);
 }
 return -1;
}
#endif
