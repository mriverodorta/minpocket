/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include <assert.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#ifndef MP_INPUT_TEST_ROOT
#error Supply an unused isolated MP_INPUT_TEST_ROOT
#endif
static unsigned selected,opens,grabbed;
static int wrong_identity,regular_file,grab_error,name_error;
static const char *names[32];
static int device_open(const char *path,int flags)
{
 int fd=open(path,flags);
 if(fd>=0){assert(sscanf(strrchr(path,'/')+1,"event%u",&selected)==1);opens++;}
 return fd;
}
static int device_stat(int fd,struct stat *st)
{
 int result=fstat(fd,st);
 if(!result){st->st_mode=(regular_file?S_IFREG:S_IFCHR)|0600;st->st_rdev=makedev(13,64+selected+(unsigned)wrong_identity);}
 return result;
}
static int device_ioctl(int fd,unsigned long request,...)
{
 (void)fd;va_list ap;va_start(ap,request);int result=0;
 if(request==EVIOCGRAB){assert(va_arg(ap,int)==1);grabbed++;result=grab_error?-1:0;}
 else{
  assert(_IOC_NR(request)==_IOC_NR(EVIOCGNAME(63)));
  char *name=va_arg(ap,char *);assert(names[selected]);
  snprintf(name,63,"%s",names[selected]);result=name_error?-1:(int)strlen(name)+1;
 }
 va_end(ap);return result;
}
#define MP_INPUT_SYSFS_ROOT MP_INPUT_TEST_ROOT "/sys"
#define MP_INPUT_DEV_ROOT MP_INPUT_TEST_ROOT "/dev"
#define MP_INPUT_DEVICE_OPEN device_open
#define MP_INPUT_DEVICE_STAT device_stat
#define MP_INPUT_DEVICE_IOCTL device_ioctl
#include "../input-device.h"

static void directory(const char *path){assert(!mkdir(path,0700));}
static void content(unsigned index,const char *field,const void *bytes,size_t size)
{
 char path[512];snprintf(path,sizeof path,MP_INPUT_SYSFS_ROOT "/event%u/%s",index,field);
 int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);assert(fd>=0);
 assert(write(fd,bytes,size)==(ssize_t)size);assert(!close(fd));
}
static void event(unsigned index,const char *name)
{
 names[index]=name;char path[512],line[100];
 snprintf(path,sizeof path,MP_INPUT_SYSFS_ROOT "/event%u",index);directory(path);
 snprintf(path,sizeof path,MP_INPUT_SYSFS_ROOT "/event%u/device",index);directory(path);
 snprintf(line,sizeof line,"%s\n",name);content(index,"device/name",line,strlen(line));
 snprintf(line,sizeof line,"13:%u\n",64+index);content(index,"dev",line,strlen(line));
 snprintf(path,sizeof path,MP_INPUT_DEV_ROOT "/event%u",index);
 int fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);assert(fd>=0);assert(!close(fd));
}
static void found(const char *wanted,unsigned index,unsigned expected_opens)
{
 opens=grabbed=0;int fd=mp_input_open_sysfs(wanted);
 assert(fd>=0&&selected==index&&opens==expected_opens&&grabbed==1);
 assert(fcntl(fd,F_GETFD)&FD_CLOEXEC);assert(fcntl(fd,F_GETFL)&O_NONBLOCK);close(fd);
}
static void missing(const char *wanted)
{opens=grabbed=0;assert(mp_input_open_sysfs(wanted)==-1);}
int main(void)
{
 directory(MP_INPUT_TEST_ROOT);directory(MP_INPUT_SYSFS_ROOT);directory(MP_INPUT_DEV_ROOT);
 event(0,"unrelated-keyboard");event(1,"MP1 controls");event(2,"rk8xx-pwrkey");event(3,"adc-joystick");
 found("MP1 controls",1,1);found(NULL,2,1);found("adc-joystick",3,1);
 missing("not-present");assert(!opens&&!grabbed);
 names[1]="replacement keyboard";missing("MP1 controls");assert(opens==1&&!grabbed);names[1]="MP1 controls";
 wrong_identity=1;missing("MP1 controls");assert(opens==1&&!grabbed);wrong_identity=0;
 regular_file=1;missing("MP1 controls");assert(opens==1&&!grabbed);regular_file=0;
 name_error=1;missing("MP1 controls");assert(opens==1&&!grabbed);name_error=0;
 grab_error=1;missing("MP1 controls");assert(opens==1&&grabbed==1);grab_error=0;
 char path[512];snprintf(path,sizeof path,MP_INPUT_SYSFS_ROOT "/event0/device/name");assert(!unlink(path));
 found("MP1 controls",1,2);content(0,"device/name","unrelated-keyboard\n",19);
 char long_name[80];memset(long_name,'a',sizeof long_name);long_name[79]='\n';content(1,"device/name",long_name,sizeof long_name);found("MP1 controls",1,1);
 content(1,"device/name","MP1 controls",12);found("MP1 controls",1,1);
 content(1,"device/name","MP1 controls\0hidden\n",20);found("MP1 controls",1,1);
 content(1,"device/name","MP1 controls\n",13);
 const char *bad_dev[]={"13:65","13:65\nextra\n","13:65x\n","13:-65\n"," 13:65\n","13:4294967296\n","13:65:1\n"};
 for(unsigned i=0;i<sizeof bad_dev/sizeof *bad_dev;i++){content(1,"dev",bad_dev[i],strlen(bad_dev[i]));found("MP1 controls",1,1);}
 content(1,"dev","13:65\n",6);found("MP1 controls",1,1);
 for(unsigned i=0;i<4;i++){
  snprintf(path,sizeof path,MP_INPUT_SYSFS_ROOT "/event%u/device/name",i);assert(!unlink(path));
 }
 found("MP1 controls",1,2);found(NULL,2,3);found("adc-joystick",3,4);
 puts("Input discovery: dynamic indices, selected-only opens, names, identity races, grab/name failure, complete bounded sysfs reads and legacy fallback passed.");
 return 0;
}
