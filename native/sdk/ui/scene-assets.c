/* SPDX-License-Identifier: GPL-2.0-only */
#define _POSIX_C_SOURCE 200809L
#include "scene-internal.h"
#include "../theme-file.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdatomic.h>
static atomic_uint_fast64_t generations=1;
static unsigned le(const unsigned char *p) {
  return (unsigned)p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 |
         (unsigned)p[3] << 24;
}
static unsigned crc(const unsigned char *p, size_t n) {
  unsigned table[256];
  for(unsigned i=0;i<256;i++){
    unsigned value=i;
    for(unsigned bit=0;bit<8;bit++)value=(value>>1)^((0u-(value&1))&0xedb88320u);
    table[i]=value;
  }
  unsigned c = ~0u;
  while(n--)c=table[(c^*p++)&255]^(c>>8);
  return ~c;
}
void sc_assets_clear(mp_ui_scene *s) {
  for (unsigned i = 0; i < 32; i++) {
    sc_raster_clear(s,i);
    free(s->asset[i].pixels);
    memset(&s->asset[i], 0, sizeof s->asset[i]);
  }
  s->asset_bytes = 0;
}
/* A frame's paint commands retain image pointers until document_end(). */
static int oldest(mp_ui_scene *s,unsigned except) {
 int found=-1;
 for(unsigned i=0;i<32;i++)if(i!=except&&s->asset[i].name[0]&&!s->asset[i].pinned&&
     (found<0||s->asset[i].age<s->asset[found].age))found=(int)i;
 return found;
}
static void evict(mp_ui_scene *s,unsigned slot){
 sc_raster_clear(s,slot);s->asset_bytes-=s->asset[slot].bytes;free(s->asset[slot].pixels);
 memset(&s->asset[slot],0,sizeof s->asset[slot]);
}
int sc_asset(mp_ui_scene *s,const char *name,mp_ui_scene_value *out){
 if(!name||!*name||strlen(name)>63)return 0;
 for(const char *p=name;*p;p++)if(!((*p>='a'&&*p<='z')||(*p>='A'&&*p<='Z')||
   (*p>='0'&&*p<='9')||*p=='_'||*p=='-'))return 0;
 unsigned slot=32;
 for(unsigned i=0;i<32;i++){
  if(!strcmp(s->asset[i].name,name)){slot=i;break;}
  if(!s->asset[i].name[0]&&slot==32)slot=i;
 }
 if(slot==32){int victim=oldest(s,32);if(victim<0)return 0;slot=(unsigned)victim;evict(s,slot);}
 struct mp_scene_asset *a=&s->asset[slot];
 if(!a->pixels){
  char path[640];snprintf(path,sizeof path,"%s",s->path);char *slash=strrchr(path,'/');
  if(!slash)return 0;
  snprintf(slash,(size_t)(path+sizeof path-slash),"/assets/%s.mpa",name);
  int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return 0;
  struct stat st;unsigned char h[24];
  if(fstat(fd,&st)||!mp_theme_file_safe(fd,&st)||read(fd,h,24)!=24||
    (memcmp(h,"MPASSET1",8)&&memcmp(h,"MPAMASK1",8))){close(fd);return 0;}
  int mask=!memcmp(h,"MPAMASK1",8);
  unsigned w=le(h+8),height=le(h+12),bytes=le(h+16);
  if(!w||!height||w>1920||height>1440||bytes!=(uint64_t)w*height*(mask?1:4)||
     bytes>4*1024*1024||st.st_size!=24+(off_t)bytes){close(fd);return 0;}
  while(bytes>MP_UI_SCENE_ASSET_BYTES-s->asset_bytes){
   int victim=oldest(s,slot);if(victim<0){close(fd);return 0;}evict(s,(unsigned)victim);
  }
  unsigned char *data=malloc(bytes);unsigned at=0;if(!data){close(fd);return 0;}
  while(at<bytes){ssize_t n=read(fd,data+at,bytes-at);if(n<=0)break;at+=(unsigned)n;}
  close(fd);
  if(at!=bytes||crc(data,bytes)!=le(h+20)){free(data);return 0;}
  snprintf(a->name,sizeof a->name,"%s",name);a->pixels=(uint32_t *)data;
  a->generation=atomic_fetch_add(&generations,1);
  uint32_t identity=2166136261u;for(const unsigned char *q=(const unsigned char *)path;*q;q++)identity=(identity^*q)*16777619u;
  a->content_id=((uint64_t)le(h+20)<<32)|identity;
  a->width=w;a->height=height;a->bytes=bytes;a->format=mask?MP_UI_SCENE_MASK:MP_UI_SCENE_RGBA;
  s->asset_bytes+=bytes;
 }
 a->pinned=1;a->age=++s->asset_clock;
 out->image=(mp_ui_scene_image){a->pixels,NULL,a->width,a->height,a->format,1,a->width};return 1;
}
