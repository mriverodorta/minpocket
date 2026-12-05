/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_GPU_TEXTURE_RECYCLE
#define MP_GPU_TEXTURE_RECYCLE
/* Reuse unreferenced GL storage without retaining an old public texture key.
 * Active plus recycled bytes must stay within GP_CACHE_BYTES in the caller. */
#define GP_RECYCLE_SLOTS 8u
struct gp_recycled_texture {unsigned texture,width,height,alpha,bytes,age;};
struct gp_texture_pool {struct gp_recycled_texture item[GP_RECYCLE_SLOTS];unsigned bytes,age;};
static unsigned gp_pool_evict(struct gp_texture_pool *p){unsigned oldest=GP_RECYCLE_SLOTS;for(unsigned i=0;i<GP_RECYCLE_SLOTS;i++)if(p->item[i].texture&&(oldest==GP_RECYCLE_SLOTS||p->item[i].age<p->item[oldest].age))oldest=i;if(oldest==GP_RECYCLE_SLOTS)return 0;unsigned t=p->item[oldest].texture;p->bytes-=p->item[oldest].bytes;p->item[oldest]=(struct gp_recycled_texture){0};return t;}
static unsigned gp_pool_keep(struct gp_texture_pool *p,struct gp_recycled_texture value){unsigned slot=GP_RECYCLE_SLOTS,discard=0;for(unsigned i=0;i<GP_RECYCLE_SLOTS;i++)if(!p->item[i].texture){slot=i;break;}if(slot==GP_RECYCLE_SLOTS){unsigned oldest=0;for(unsigned i=1;i<GP_RECYCLE_SLOTS;i++)if(p->item[i].age<p->item[oldest].age)oldest=i;slot=oldest;discard=p->item[slot].texture;p->bytes-=p->item[slot].bytes;}value.age=++p->age;p->item[slot]=value;p->bytes+=value.bytes;return discard;}
static unsigned gp_pool_take(struct gp_texture_pool *p,unsigned w,unsigned h,unsigned alpha){for(unsigned i=0;i<GP_RECYCLE_SLOTS;i++){struct gp_recycled_texture *v=&p->item[i];if(v->texture&&v->width==w&&v->height==h&&v->alpha==alpha){unsigned t=v->texture;p->bytes-=v->bytes;*v=(struct gp_recycled_texture){0};return t;}}return 0;}
#endif
