/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_GPU_UPLOAD_MAP
#define MP_GPU_UPLOAD_MAP
#include "protocol.h"
#include <stddef.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
struct gp_upload_mapping {void *data;dev_t device;ino_t inode;};
static inline void gp_upload_mapping_clear(struct gp_upload_mapping *m){if(m->data)munmap(m->data,GP_STAGE_BYTES);*m=(struct gp_upload_mapping){0};}
static inline void *gp_upload_mapping_get(struct gp_upload_mapping *m,int fd,const struct stat *st){
 int seals=fcntl(fd,F_GET_SEALS);if(st->st_size!=GP_STAGE_BYTES||seals<0||(seals&(F_SEAL_GROW|F_SEAL_SHRINK))!=(F_SEAL_GROW|F_SEAL_SHRINK))return NULL;
 if(!m->data||m->device!=st->st_dev||m->inode!=st->st_ino){gp_upload_mapping_clear(m);void *p=mmap(NULL,GP_STAGE_BYTES,PROT_READ,MAP_SHARED,fd,0);if(p==MAP_FAILED)return NULL;m->data=p;m->device=st->st_dev;m->inode=st->st_ino;}
 __atomic_thread_fence(__ATOMIC_ACQUIRE);return m->data;
}
#endif
