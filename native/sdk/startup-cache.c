/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "include/minpocket-startup-cache.h"
#include "../crc32.h"
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
static int identifier(const char *s,size_t cap,int label)
{
 size_t n=strnlen(s,cap);if(!n||n==cap||s[0]=='.')return 0;
 for(size_t i=0;i<n;i++)if(!((s[i]>='a'&&s[i]<='z')||(s[i]>='A'&&s[i]<='Z')||
    (s[i]>='0'&&s[i]<='9')||s[i]=='-'||s[i]=='_'||s[i]=='.'||(!label&&s[i]=='+')))return 0;
 return 1;
}
int mp_startup_header_valid(const struct mp_startup_header *h)
{
 if(!h||memcmp(h->magic,"MPSTRT1",8)||h->version!=1||!h->count||h->count>MP_STARTUP_FILES||
    h->reserved||!identifier(h->app,sizeof h->app,0)||!identifier(h->release,sizeof h->release,0)||
    h->bytes<sizeof *h||h->bytes>MP_STARTUP_PACKED_LIMIT)return EBADMSG;
 struct mp_startup_header copy=*h;copy.crc=0;
 if(mp_crc32_ieee(&copy,sizeof copy)!=h->crc)return EBADMSG;
 uint64_t end=sizeof *h,total=0;
 for(unsigned i=0;i<h->count;i++){
  const struct mp_startup_file *f=&h->files[i];
  if(!identifier(f->name,sizeof f->name,1)||!f->raw_bytes||f->raw_bytes>MP_STARTUP_FILE_LIMIT||
     f->offset!=end||f->blocks!=(f->raw_bytes+MP_STARTUP_BLOCK-1)/MP_STARTUP_BLOCK||
     f->packed_bytes<=16u*f->blocks||f->packed_bytes>f->raw_bytes+16u*f->blocks||
     f->packed_bytes>h->bytes-end)return EBADMSG;
  for(unsigned j=0;j<i;j++)if(!strcmp(f->name,h->files[j].name))return EBADMSG;
  end+=f->packed_bytes;total+=f->raw_bytes;
 }
 if(end!=h->bytes||total>MP_STARTUP_RAW_LIMIT)return EBADMSG;
 struct mp_startup_file zero={0};
 for(unsigned i=h->count;i<MP_STARTUP_FILES;i++)if(memcmp(&h->files[i],&zero,sizeof zero))return EBADMSG;
 return 0;
}

int mp_startup_cache_inspect(int fd,struct mp_startup_header *h)
{
 struct stat st;int seals=fcntl(fd,F_GET_SEALS);
 const int required=F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL;
 if(seals<0||(seals&required)!=required||fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size!=(off_t)sizeof *h)return ENOENT;
 if(pread(fd,h,sizeof *h,0)!=(ssize_t)sizeof *h)return EBADMSG;
 return mp_startup_header_valid(h);
}
int mp_startup_cache_open(const char *label)
{
 const char *descriptor=getenv("MP_APP_STARTUP_FD"),*app=getenv("MP_APP_ID"),*release=getenv("MP_APP_VERSION");
 if(!descriptor||strcmp(descriptor,"8")||!app||!release||!label){errno=ENOENT;return -1;}
 struct mp_startup_header h;int error=mp_startup_cache_inspect(MP_STARTUP_METADATA_FD,&h);
 if(!error&&(strcmp(h.app,app)||strcmp(h.release,release)))error=ESTALE;
 if(error){errno=error;return -1;}
 for(unsigned i=0;i<h.count;i++)if(!strcmp(h.files[i].name,label)){
  int fd=MP_STARTUP_FIRST_FD+(int)i,seals=fcntl(fd,F_GET_SEALS);struct stat st;
  const int required=F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL;
  if(seals<0||(seals&required)!=required||fstat(fd,&st)||!S_ISREG(st.st_mode)||(uint64_t)st.st_size!=h.files[i].raw_bytes){errno=EBADMSG;return -1;}
  return fcntl(fd,F_DUPFD_CLOEXEC,32);
 }
 errno=ENOENT;return -1;
}
