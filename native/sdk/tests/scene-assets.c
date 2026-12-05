/* SPDX-License-Identifier: GPL-2.0-only */
#define _POSIX_C_SOURCE 200809L
#include "../ui/scene-assets.c"
#include "../ui/scene-raster.c"
#include <assert.h>
#include <errno.h>
static void fixture(const char *path,unsigned edge,int broken){
 unsigned bytes=edge*edge*4;unsigned char *data=calloc(1,bytes);assert(data);
 for(unsigned i=0;i<bytes;i+=4){data[i]=(unsigned char[]){255,128,0,255}[(i/4)%4];data[i+1]=0x12;data[i+2]=0x34;data[i+3]=0x56;}
 unsigned h[6];memcpy(h,"MPASSET1",8);h[2]=h[3]=edge;h[4]=bytes;h[5]=crc(data,bytes)^(unsigned)broken;
 FILE *f=fopen(path,"wb");assert(f);assert(fwrite(h,1,24,f)==24);assert(fwrite(data,1,bytes,f)==bytes);assert(!fclose(f));free(data);
}
int main(int argc,char **argv){
 assert(argc==2);char path[1024];snprintf(path,sizeof path,"%s/assets",argv[1]);assert(!mkdir(path,0700)||errno==EEXIST);
 mp_ui_scene *s=calloc(1,sizeof *s);assert(s);snprintf(s->path,sizeof s->path,"%s/layout.mpl",argv[1]);
 for(unsigned i=0;i<40;i++){snprintf(path,sizeof path,"%s/assets/image%u.mpa",argv[1],i);fixture(path,i<12?512:2,0);}
 snprintf(path,sizeof path,"%s/assets/corrupt.mpa",argv[1]);fixture(path,2,1);
 mp_ui_scene_value value={0};const void *first[8];
 for(unsigned i=0;i<8;i++){char name[32];snprintf(name,sizeof name,"image%u",i);assert(sc_asset(s,name,&value));first[i]=value.image.pixels;}
 assert(s->asset_bytes==MP_UI_SCENE_ASSET_BYTES);assert(!sc_asset(s,"image8",&value));
 uint32_t *canvas_pixels=calloc(512*512,4);assert(canvas_pixels);
 mp_ui_canvas canvas={canvas_pixels,512,512,1,512};
 assert(sc_asset(s,"image0",&value));assert(sc_raster_image(s,&canvas,(mp_ui_bounds){0,0,512,512},&value.image,0,0,512,512));
 assert(canvas_pixels[0]==0x563412&&canvas_pixels[1]==mp_pixel_blend(0,0x563412,128)&&canvas_pixels[2]==0);
 assert(s->raster_bytes>=512*512*5&&s->raster_bytes<=8*1024*1024);
 assert(sc_raster_image(s,&canvas,(mp_ui_bounds){0,0,256,256},&value.image,0,0,256,256));assert(s->raster_bytes>=256*256*5&&s->raster_bytes<=8*1024*1024);
 for(unsigned i=1;i<4;i++){char name[32];snprintf(name,sizeof name,"image%u",i);assert(sc_asset(s,name,&value));assert(sc_raster_image(s,&canvas,(mp_ui_bounds){0,0,1024,1024},&value.image,0,0,512,512));assert(s->raster_bytes<=8*1024*1024);}
 uint32_t mutable=0x12ab34ff;mp_ui_scene_image dynamic={&mutable,NULL,1,1,MP_UI_SCENE_RGBA,1,1};assert(!sc_raster_image(s,&canvas,(mp_ui_bounds){0,0,1,1},&dynamic,0,0,1,1));free(canvas_pixels);

 /* Current-frame pointers remain valid when the next image cannot fit. */
 for(unsigned i=0;i<8;i++)assert(*(const uint32_t *)first[i]==0x563412ff);
 for(unsigned i=0;i<32;i++)s->asset[i].pinned=0;
 assert(sc_asset(s,"image8",&value));assert(s->asset_bytes==MP_UI_SCENE_ASSET_BYTES);
 for(unsigned frame=0;frame<100;frame++){
  for(unsigned i=0;i<32;i++)s->asset[i].pinned=0;
  char name[32];snprintf(name,sizeof name,"image%u",frame%40);
  assert(sc_asset(s,name,&value));assert(s->asset_bytes<=MP_UI_SCENE_ASSET_BYTES);
 }
 assert(!sc_asset(s,"../image0",&value));assert(!sc_asset(s,"missing",&value));assert(!sc_asset(s,"corrupt",&value));
 uint64_t generation=atomic_load(&generations);sc_assets_clear(s);assert(s->asset_bytes==0&&s->raster_bytes==0);
 assert(sc_asset(s,"image0",&value));assert(s->asset[0].generation>=generation);
 uint64_t content=s->asset[0].content_id;assert(content);uint64_t previous=s->asset[0].generation;sc_assets_clear(s);assert(sc_asset(s,"image0",&value));assert(s->asset[0].generation>previous);assert(s->asset[0].content_id==content);
 sc_assets_clear(s);snprintf(path,sizeof path,"%s/assets/image0.mpa",argv[1]);fixture(path,2,0);assert(sc_asset(s,"image0",&value));assert(s->asset[0].content_id!=content);
 sc_assets_clear(s);free(s);
 puts("Scene assets: bounded LRU, frame pointer protection, slot eviction, invalid names, missing files and CRC rejection passed");
}
