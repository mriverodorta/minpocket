/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include <minpocket-runtime-image.h>
#include <minpocket-startup-cache.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
int main(int argc,char **argv)
{
 if(argc!=6)return 2;
 char *end=NULL;errno=0;long descriptor=strtol(argv[1],&end,10);
 if(errno||!end||*end||descriptor< -1||descriptor>1023)return 2;
 struct mp_runtime_image_object object;
 const char *source="authenticated image capability";
 if(mp_runtime_image_open((int)descriptor,argv[2],argv[3],argv[4],&object)) {
  object.fd=mp_startup_cache_open(argv[4]);object.kind=MP_RUNTIME_IMAGE_FILE;object.bytes=0;
  source="sealed startup capsule";
  if(object.fd<0){object.fd=open(argv[5],O_RDONLY|O_CLOEXEC|O_NOFOLLOW);source="installed file";}
 }
 if(object.fd<0)return 1;
 struct stat st;
 if(fstat(object.fd,&st)||
    (object.kind==MP_RUNTIME_IMAGE_FILE&&!S_ISREG(st.st_mode))||
    (object.kind==MP_RUNTIME_IMAGE_DIRECTORY&&!S_ISDIR(st.st_mode))){close(object.fd);return 1;}
 printf("Runtime object: %s, kind=%u, bytes=%llu\n",source,object.kind,
        (unsigned long long)(object.kind==MP_RUNTIME_IMAGE_FILE?(uint64_t)st.st_size:0));
 close(object.fd);return 0;
}
