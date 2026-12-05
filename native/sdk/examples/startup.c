/* SPDX-License-Identifier: GPL-2.0-only */
#include <minpocket-startup-cache.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
int main(int argc,char **argv)
{
 if(argc!=2)return 2;
 int fd=mp_startup_cache_open("engine");
 if(fd<0)fd=open(argv[1],O_RDONLY);
 struct stat st;if(fd<0||fstat(fd,&st)||!S_ISREG(st.st_mode)){if(fd>=0)close(fd);return 1;}
 printf("Startup dependency: %lld bytes\n",(long long)st.st_size);close(fd);return 0;
}
