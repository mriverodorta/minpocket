/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_GPU_UPLOAD_STAGE
#define MP_GPU_UPLOAD_STAGE
#include "protocol.h"
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
struct gp_upload_stage {void *data;int fd_plus_one;};
static inline void gp_upload_stage_clear(struct gp_upload_stage *s){if(s->data)munmap(s->data,GP_STAGE_BYTES);if(s->fd_plus_one)close(s->fd_plus_one-1);*s=(struct gp_upload_stage){0};}
/* One owning UI thread writes again only after the upload acknowledgement. */
static inline int gp_upload_stage_write(struct gp_upload_stage *s,const void *data,unsigned bytes){
 if(!s||!data||!bytes||bytes>GP_STAGE_BYTES)return -1;
 if(!s->data){int fd=memfd_create("minpocket-gpu-upload",MFD_CLOEXEC|MFD_ALLOW_SEALING);if(fd<0)return -1;if(ftruncate(fd,GP_STAGE_BYTES)||fcntl(fd,F_ADD_SEALS,F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL)){close(fd);return -1;}void *p=mmap(NULL,GP_STAGE_BYTES,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);if(p==MAP_FAILED){close(fd);return -1;}s->data=p;s->fd_plus_one=fd+1;}
 memcpy(s->data,data,bytes);__atomic_thread_fence(__ATOMIC_RELEASE);return s->fd_plus_one-1;
}
#endif
