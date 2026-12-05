/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "checkpoint-store.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
struct disk_checkpoint {char magic[8];uint32_t version,crc;struct mp_boot_checkpoint value;};
static uint32_t checksum(const void *data,size_t bytes){const unsigned char *p=data;uint32_t crc=~0u;while(bytes--){crc^=*p++;for(unsigned b=0;b<8;b++)crc=(crc>>1)^((0u-(crc&1u))&0xedb88320u);}return ~crc;}
static int component(const char *s,size_t size,int hex){size_t n=strnlen(s,size);if(!n||n==size)return 0;for(size_t i=0;i<n;i++){unsigned char c=s[i];if(hex){if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return 0;}else if(!((c>='0'&&c<='9')||(c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='.'||c=='-'||c=='_'||c=='+'))return 0;}return !hex||n>=32;}
static int valid(const struct mp_boot_checkpoint *r){if(!r||!memchr(r->boot_id,0,sizeof r->boot_id)||!component(r->app,sizeof r->app,0)||!component(r->version,sizeof r->version,0)||!component(r->token,sizeof r->token,1))return 0;size_t n=strnlen(r->content,sizeof r->content);if(n==sizeof r->content||r->content[0]=='/'||strstr(r->content,"../")||strstr(r->content,"/.."))return 0;for(size_t i=0;i<n;i++)if((unsigned char)r->content[i]<32)return 0;return 1;}
static int directory(const char *path,int create){if(create){int made=mkdir(path,0700);if(made&&errno!=EEXIST)return -1;if(!made){char parent[4096];if(strlen(path)>=sizeof parent){errno=ENAMETOOLONG;return -1;}strcpy(parent,path);char *slash=strrchr(parent,'/');if(slash){if(slash==parent)slash[1]=0;else *slash=0;}else strcpy(parent,".");int p=open(parent,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(p<0)return -1;int e=fsync(p)?errno:0;close(p);if(e){errno=e;return -1;}}}struct stat st;if(lstat(path,&st))return -1;if(S_ISLNK(st.st_mode)){errno=ELOOP;return -1;}int fd=open(path,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return -1;if(fstat(fd,&st)){int e=errno;close(fd);errno=e;return -1;}if(st.st_uid!=geteuid()||(st.st_mode&0022)){close(fd);errno=EACCES;return -1;}return fd;}

int mp_checkpoint_store(const char *path,const struct mp_boot_checkpoint *r){
 if(!valid(r))return EINVAL;
 int dir=directory(path,1);if(dir<0)return errno;
 struct disk_checkpoint d={.magic="MPRSM01",.version=1,.value=*r};d.crc=checksum(&d.value,sizeof d.value);
 char tmp[64];int fd=-1;for(unsigned i=0;i<8;i++){snprintf(tmp,sizeof tmp,".commit-%ld-%u",(long)getpid(),i);fd=openat(dir,tmp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);if(fd>=0||errno!=EEXIST)break;}
 int error=fd<0?errno:0;size_t at=0;while(!error&&at<sizeof d){ssize_t n=write(fd,(char *)&d+at,sizeof d-at);if(n<0&&errno==EINTR)continue;if(n<=0){error=n<0?errno:EIO;break;}at+=(size_t)n;}
 if(!error&&fsync(fd))error=errno;
 if(fd>=0&&close(fd)&&!error)error=errno;
 if(!error&&renameat(dir,tmp,dir,"armed"))error=errno;
 if(!error&&fsync(dir))error=errno;
 if(error&&fd>=0)unlinkat(dir,tmp,0);
 close(dir);return error;
}
static int read_record(int dir,const char *name,struct mp_boot_checkpoint *out){
 int fd=openat(dir,name,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);if(fd<0)return errno;struct stat st;struct disk_checkpoint d;int error=0;
 if(fstat(fd,&st))error=errno;else if(!S_ISREG(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&0022)||st.st_nlink!=1||st.st_size!=(off_t)sizeof d)error=EBADMSG;
 size_t at=0;while(!error&&at<sizeof d){ssize_t n=read(fd,(char *)&d+at,sizeof d-at);if(n<0&&errno==EINTR)continue;if(n<=0){error=n<0?errno:EIO;break;}at+=(size_t)n;}close(fd);
 if(!error&&(memcmp(d.magic,"MPRSM01",8)||d.version!=1||checksum(&d.value,sizeof d.value)!=d.crc||!valid(&d.value)))error=EBADMSG;
 if(!error)*out=d.value;
 return error;
}
int mp_checkpoint_peek(const char *path,struct mp_boot_checkpoint *out){if(!out)return EINVAL;int dir=directory(path,0);if(dir<0)return errno;int error=read_record(dir,"armed",out);close(dir);return error;}
int mp_checkpoint_claim(const char *path,struct mp_boot_checkpoint *out){if(!out)return EINVAL;int dir=directory(path,0);if(dir<0)return errno;if(renameat(dir,"armed",dir,"attempt")){int e=errno;close(dir);return e;}int error=fsync(dir)?errno:read_record(dir,"attempt",out);close(dir);return error;}
int mp_checkpoint_clear(const char *path){int dir=directory(path,0);if(dir<0)return errno==ENOENT?0:errno;int error=unlinkat(dir,"armed",0)&&errno!=ENOENT?errno:0;if(!error&&fsync(dir))error=errno;close(dir);return error;}
