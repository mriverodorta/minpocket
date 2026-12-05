/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "../session/startup-cache.h"
#include "../crc32.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
static void rehash(struct mp_startup_header *h){h->crc=0;h->crc=mp_crc32_ieee(h,sizeof *h);}
static void publish(int fd,const struct mp_startup_header *h){assert(pwrite(fd,h,sizeof *h,0)==sizeof *h);}
static void rejected(int fd)
{
 struct mp_startup_header h;int files[MP_STARTUP_FILES];assert(mp_startup_decode(fd,&h,files));
 for(unsigned i=0;i<MP_STARTUP_FILES;i++)assert(files[i]==-1);
}
int main(int argc,char **argv)
{
 assert(argc==4);int fd=open(argv[1],O_RDWR);assert(fd>=0);
 struct mp_startup_header original,h;assert(pread(fd,&original,sizeof original,0)==sizeof original);
 int files[MP_STARTUP_FILES];assert(!mp_startup_decode(fd,&h,files));assert(h.count==2);
 for(unsigned i=0;i<h.count;i++){
  int in=open(argv[i+2],O_RDONLY);assert(in>=0);unsigned char a[8192],b[8192];ssize_t n;off_t at=0;
  while((n=read(in,a,sizeof a))>0){assert(pread(files[i],b,(size_t)n,at)==n);assert(!memcmp(a,b,(size_t)n));at+=n;}
  assert(!n&&(uint64_t)at==h.files[i].raw_bytes);close(in);
  assert(fcntl(files[i],F_GET_SEALS)==(F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL));
  assert(pwrite(files[i],"x",1,0)==-1&&errno==EPERM);
 }
 int metadata=mp_startup_seal_metadata(&h);assert(metadata>=0);assert(ftruncate(metadata,0)==-1&&errno==EPERM);
 assert(dup2(metadata,MP_STARTUP_METADATA_FD)==MP_STARTUP_METADATA_FD);
 for(unsigned i=0;i<h.count;i++)assert(dup2(files[i],MP_STARTUP_FIRST_FD+(int)i)==MP_STARTUP_FIRST_FD+(int)i);
 assert(!setenv("MP_APP_STARTUP_FD","8",1)&&!setenv("MP_APP_ID",h.app,1)&&!setenv("MP_APP_VERSION",h.release,1));
 int inherited=mp_startup_cache_open(h.files[0].name);assert(inherited>=32&&(fcntl(inherited,F_GETFD)&FD_CLOEXEC));close(inherited);
 assert(!setenv("MP_APP_VERSION","9.0.0-stale",1));assert(mp_startup_cache_open(h.files[0].name)==-1&&errno==ESTALE);
 assert(!setenv("MP_APP_VERSION",h.release,1));assert(mp_startup_cache_open("missing")==-1&&errno==ENOENT);
 close(MP_STARTUP_METADATA_FD);for(unsigned i=0;i<h.count;i++){close(MP_STARTUP_FIRST_FD+(int)i);close(files[i]);}close(metadata);
 h=original;h.count=9;rehash(&h);publish(fd,&h);rejected(fd);
 h=original;strcpy(h.files[1].name,h.files[0].name);rehash(&h);publish(fd,&h);rejected(fd);
 h=original;h.files[0].offset++;rehash(&h);publish(fd,&h);rejected(fd);
 h=original;h.files[0].raw_bytes=MP_STARTUP_RAW_LIMIT;rehash(&h);publish(fd,&h);rejected(fd);
 h=original;h.files[0].packed_bytes=0;rehash(&h);publish(fd,&h);rejected(fd);
 h=original;strcpy(h.app,"../escape");rehash(&h);publish(fd,&h);rejected(fd);
 h=original;h.crc^=1;publish(fd,&h);rejected(fd);
 h=original;h.files[0].crc^=1;rehash(&h);publish(fd,&h);rejected(fd);
 publish(fd,&original);unsigned char byte;off_t position=(off_t)(original.files[0].offset+sizeof(struct mp_startup_block));
 assert(pread(fd,&byte,1,position)==1);unsigned char corrupt=byte^0x80;assert(pwrite(fd,&corrupt,1,position)==1);rejected(fd);assert(pwrite(fd,&byte,1,position)==1);
 struct mp_startup_block block;assert(pread(fd,&block,sizeof block,(off_t)original.files[0].offset)==sizeof block);
 struct mp_startup_block bad=block;bad.flags=2;assert(pwrite(fd,&bad,sizeof bad,(off_t)original.files[0].offset)==sizeof bad);rejected(fd);assert(pwrite(fd,&block,sizeof block,(off_t)original.files[0].offset)==sizeof block);
 bad=block;bad.crc^=1;assert(pwrite(fd,&bad,sizeof bad,(off_t)original.files[0].offset)==sizeof bad);rejected(fd);assert(pwrite(fd,&block,sizeof block,(off_t)original.files[0].offset)==sizeof block);
 struct stat st;assert(!fstat(fd,&st));assert(!ftruncate(fd,st.st_size-1));rejected(fd);close(fd);
 puts("Startup capsule roundtrip, independent blocks, sealed output and malformed-input checks passed.");return 0;
}
