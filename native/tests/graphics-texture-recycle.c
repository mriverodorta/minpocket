/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include "../graphics/texture-recycle.h"
int main(void){struct gp_texture_pool p={0};assert(!gp_pool_take(&p,10,20,0));for(unsigned i=1;i<=8;i++)assert(!gp_pool_keep(&p,(struct gp_recycled_texture){i,10,20,i%2,800,0}));assert(p.bytes==6400);assert(!gp_pool_take(&p,20,10,0));assert(gp_pool_take(&p,10,20,1)==1);assert(p.bytes==5600);assert(!gp_pool_keep(&p,(struct gp_recycled_texture){9,10,20,0,800,0}));assert(gp_pool_keep(&p,(struct gp_recycled_texture){10,30,20,0,2400,0})==2);assert(p.bytes==8000);unsigned total=0,t;while((t=gp_pool_evict(&p))){assert(t>=3&&t<=10);total++;}assert(total==8&&!p.bytes);assert(!gp_pool_evict(&p));return 0;}
