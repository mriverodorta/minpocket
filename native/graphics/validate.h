/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_GPU_VALIDATE_H
#define MP_GPU_VALIDATE_H
#include "protocol.h"
static inline int gp_validate_upload(const struct gp_packet *p,uint64_t file_bytes){
 if(!p->key||!p->width||!p->height||p->width>1920||p->height>1440||p->pitch>(GP_UPLOAD_ALPHA|GP_UPLOAD_STAGED)||p->count>1048576)return 1;
 uint64_t bytes=(uint64_t)p->width*p->height*((p->pitch&GP_UPLOAD_ALPHA)?1u:4u);
 if((p->pitch&GP_UPLOAD_STAGED)&&(p->count||file_bytes!=GP_STAGE_BYTES))return 2;
 return bytes>8*1024*1024||file_bytes<(uint64_t)p->count+bytes?2:0;
}
/* Type 4 (T113): an NV12 dmabuf frame. file_bytes is the dmabuf's size. */
static inline int gp_validate_dmabuf(const struct gp_packet *p,const struct gp_dmabuf *d,uint64_t file_bytes){
 if(!p->key||p->width<2||p->height<2||p->width>1920||p->height>1440||p->pitch||p->count)return 40;
 if(d->fourcc!=GP_FOURCC_NV12||d->pitch[0]<p->width||d->pitch[1]<p->width||d->pitch[0]>8192||d->pitch[1]>8192||d->matrix>1||d->full_range>1)return 41;
 uint64_t luma=(uint64_t)d->offset[0]+(uint64_t)d->pitch[0]*p->height,chroma=(uint64_t)d->offset[1]+(uint64_t)d->pitch[1]*((p->height+1)/2);
 return luma>file_bytes||chroma>file_bytes?42:0;
}
static inline int gp_validate_frame(const struct gp_packet *p){
 if(p->width!=720||p->height!=960||p->pitch!=2880)return 9;
 if(!p->count||p->count>GP_LIMIT)return 10;
 for(unsigned i=0;i<p->count;i++){
  const struct gp_command *c=&p->commands[i];
  if(c->sampling>1||c->kind>GP_KIND_EXTERNAL||c->alpha>255||c->x < -8192||c->x>8192||c->y < -8192||c->y>8192||c->w<=0||c->w>8192||c->h<=0||c->h>8192||c->cx<0||c->cx>960||c->cy<0||c->cy>720||c->cw<0||c->cw>960||c->ch<0||c->ch>720||c->cx+c->cw>960||c->cy+c->ch>720)return 14;
  if((c->kind==5)!=!!c->palette)return 18;
  for(unsigned f=0;f<4;f++)if(c->fade[f]>100)return 16;
  if(c->kind&&(!c->key||!c->iw||c->iw>1920||!c->ih||c->ih>1440||c->sx<0||c->sy<0||c->sw<=0||c->sh<=0||(c->sampling?((unsigned)c->sw>8192||(unsigned)c->sh>8192||(uint64_t)c->sx+c->w>(unsigned)c->sw||(uint64_t)c->sy+c->h>(unsigned)c->sh):((uint64_t)c->sx+c->sw>c->iw||(uint64_t)c->sy+c->sh>c->ih))))return 15;
 }
 return 0;
}
#endif
