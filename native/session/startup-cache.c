/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "startup-cache.h"
#include "../crc32.h"
#include "../crc32-combine.h"
#include "../vendor/lz4/lz4.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef MP_STARTUP_CRC_COMBINE
#define MP_STARTUP_CRC_COMBINE 0
#endif

static int read_at(int fd,void *bytes,size_t size,uint64_t offset)
{
 char *p=bytes;while(size){ssize_t n=pread(fd,p,size,(off_t)offset);if(n<0&&errno==EINTR)continue;
  if(n<=0)return n<0?errno:EBADMSG;
  p+=n;offset+=(uint64_t)n;size-=(size_t)n;}return 0;
}
struct decoder {
 pthread_t thread;pthread_mutex_t lock;pthread_cond_t ready;
 unsigned char *packed,*destination;struct mp_startup_block block;
 int busy,stop,error,started;
#if MP_STARTUP_CRC_COMBINE
 uint32_t *verified_crc;
#endif
};
static void *decode_job(void *context)
{
 struct decoder *d=context;pthread_mutex_lock(&d->lock);
 for(;;){while(!d->busy&&!d->stop)pthread_cond_wait(&d->ready,&d->lock);if(d->stop)break;
  struct mp_startup_block b=d->block;unsigned char *out=d->destination;
#if MP_STARTUP_CRC_COMBINE
  uint32_t *verified=d->verified_crc;
#endif
  pthread_mutex_unlock(&d->lock);
  int error=0;
  if(b.flags==1)memcpy(out,d->packed,b.raw_bytes);
  else if(LZ4_decompress_safe((char *)d->packed,(char *)out,(int)b.packed_bytes,(int)b.raw_bytes)!=(int)b.raw_bytes)error=EBADMSG;
#if MP_STARTUP_CRC_COMBINE
  if(!error){uint32_t actual=mp_crc32_ieee(out,b.raw_bytes);if(actual!=b.crc)error=EBADMSG;else *verified=actual;}
#else
  if(!error&&mp_crc32_ieee(out,b.raw_bytes)!=b.crc)error=EBADMSG;
#endif
  pthread_mutex_lock(&d->lock);if(error)d->error=error;d->busy=0;pthread_cond_broadcast(&d->ready);
 }
 pthread_mutex_unlock(&d->lock);return NULL;
}
static int wait_job(struct decoder *d)
{
 pthread_mutex_lock(&d->lock);while(d->busy)pthread_cond_wait(&d->ready,&d->lock);
 int error=d->error;pthread_mutex_unlock(&d->lock);return error;
}
int mp_startup_decode(int input,struct mp_startup_header *h,int output[MP_STARTUP_FILES])
{
 struct stat st;int error;for(unsigned i=0;i<MP_STARTUP_FILES;i++)output[i]=-1;
 if(fstat(input,&st))return errno;
 if(!S_ISREG(st.st_mode)||st.st_size<(off_t)sizeof *h)return EBADMSG;
 if((error=read_at(input,h,sizeof *h,0))||(error=mp_startup_header_valid(h)))return error;
 if((uint64_t)st.st_size!=h->bytes)return EBADMSG;
 struct decoder jobs[4]={0};unsigned created=0;void *mapped=MAP_FAILED;size_t mapped_bytes=0;
#if MP_STARTUP_CRC_COMBINE
 /* Function lifetime includes every worker's error cleanup/join. Never give a
  * worker a pointer into a file-loop scope that a failure can leave early. */
 uint32_t verified_crc[(MP_STARTUP_FILE_LIMIT+MP_STARTUP_BLOCK-1)/MP_STARTUP_BLOCK];
 uint32_t full_shift[32];int shift_ready=0;
#endif
 for(unsigned i=0;i<4;i++){
  struct decoder *d=&jobs[i];d->packed=malloc(MP_STARTUP_BLOCK);if(!d->packed){error=ENOMEM;goto done;}
  int e=pthread_mutex_init(&d->lock,NULL);if(e){free(d->packed);d->packed=NULL;error=e;goto done;}
  e=pthread_cond_init(&d->ready,NULL);if(e){pthread_mutex_destroy(&d->lock);free(d->packed);d->packed=NULL;error=e;goto done;}
  created++;e=pthread_create(&d->thread,NULL,decode_job,d);if(e){error=e;goto done;}d->started=1;
 }
 for(unsigned i=0;i<h->count;i++){
  const struct mp_startup_file *f=&h->files[i];
#if MP_STARTUP_CRC_COMBINE
  if(f->blocks>sizeof verified_crc/sizeof *verified_crc){error=EBADMSG;goto done;}
  memset(verified_crc,0,sizeof verified_crc);
#endif
  output[i]=memfd_create("minpocket-startup-file",MFD_CLOEXEC|MFD_ALLOW_SEALING);
  if(output[i]<0){error=errno;goto done;}
  if(ftruncate(output[i],(off_t)f->raw_bytes)){error=errno;goto done;}
  mapped_bytes=(size_t)f->raw_bytes;mapped=mmap(NULL,mapped_bytes,PROT_READ|PROT_WRITE,MAP_SHARED,output[i],0);
  if(mapped==MAP_FAILED){error=errno;goto done;}
  uint64_t offset=f->offset,raw=0;
  for(unsigned block=0;block<f->blocks;block++){
   struct decoder *d=&jobs[block%4];if((error=wait_job(d)))goto done;
   struct mp_startup_block b;
   if(offset>f->offset+f->packed_bytes||f->offset+f->packed_bytes-offset<sizeof b){error=EBADMSG;goto done;}
   if((error=read_at(input,&b,sizeof b,offset)))goto done;
   offset+=sizeof b;
   uint64_t remaining=f->raw_bytes-raw;unsigned expected=remaining>MP_STARTUP_BLOCK?MP_STARTUP_BLOCK:(unsigned)remaining;
   if(b.raw_bytes!=expected||!b.packed_bytes||b.packed_bytes>b.raw_bytes||b.flags>1||
      (b.flags==1&&b.packed_bytes!=b.raw_bytes)||b.packed_bytes>f->offset+f->packed_bytes-offset){error=EBADMSG;goto done;}
   if((error=read_at(input,d->packed,b.packed_bytes,offset)))goto done;
   offset+=b.packed_bytes;
   pthread_mutex_lock(&d->lock);d->destination=(unsigned char *)mapped+raw;d->block=b;d->busy=1;
#if MP_STARTUP_CRC_COMBINE
   d->verified_crc=&verified_crc[block];
#endif
   pthread_cond_signal(&d->ready);pthread_mutex_unlock(&d->lock);raw+=b.raw_bytes;
  }
  for(unsigned j=0;j<4;j++)if((error=wait_job(&jobs[j])))goto done;
#if MP_STARTUP_CRC_COMBINE
  if(offset!=f->offset+f->packed_bytes||raw!=f->raw_bytes){error=EBADMSG;goto done;}
  uint32_t combined=verified_crc[0];
  for(unsigned block=1;block<f->blocks;block++){
   uint64_t remaining=f->raw_bytes-(uint64_t)block*MP_STARTUP_BLOCK;
   if(remaining>=MP_STARTUP_BLOCK){
    if(!shift_ready){mp_crc32_ieee_shift_operator(MP_STARTUP_BLOCK,full_shift);shift_ready=1;}
    combined=mp_crc32_matrix_apply(full_shift,combined)^verified_crc[block];
   }else combined=mp_crc32_ieee_combine(combined,verified_crc[block],remaining);
  }
  if(combined!=f->crc){error=EBADMSG;goto done;}
#else
  if(offset!=f->offset+f->packed_bytes||raw!=f->raw_bytes||mp_crc32_ieee(mapped,mapped_bytes)!=f->crc){error=EBADMSG;goto done;}
#endif
  munmap(mapped,mapped_bytes);mapped=MAP_FAILED;
  if(fchmod(output[i],0500)||fcntl(output[i],F_ADD_SEALS,F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL)){error=errno;goto done;}
 }
 error=0;
done:
 for(unsigned i=0;i<created;i++){
  struct decoder *d=&jobs[i];if(d->started){(void)wait_job(d);pthread_mutex_lock(&d->lock);d->stop=1;pthread_cond_signal(&d->ready);pthread_mutex_unlock(&d->lock);pthread_join(d->thread,NULL);}
  pthread_cond_destroy(&d->ready);pthread_mutex_destroy(&d->lock);free(d->packed);
 }
 if(mapped!=MAP_FAILED)munmap(mapped,mapped_bytes);
 if(error)for(unsigned i=0;i<MP_STARTUP_FILES;i++)if(output[i]>=0){close(output[i]);output[i]=-1;}
 return error;
}
int mp_startup_seal_metadata(const struct mp_startup_header *h)
{
 int error=mp_startup_header_valid(h);if(error){errno=error;return -1;}
 int fd=memfd_create("minpocket-startup-metadata",MFD_CLOEXEC|MFD_ALLOW_SEALING);if(fd<0)return -1;
 if(write(fd,h,sizeof *h)!=(ssize_t)sizeof *h||fchmod(fd,0400)||fcntl(fd,F_ADD_SEALS,F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL)){
  int saved=errno;close(fd);errno=saved;return -1;
 }
 return fd;
}
