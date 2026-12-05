/* SPDX-License-Identifier: GPL-2.0-only */
#include "runtime-home.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifdef MP_RUNTIME_RELOAD_TEST
int mp_asset_data_ready(void *context){(void)context;return 1;}
#endif
int main(int argc,char **argv)
{
 assert(argc==2||argc==4);assert(mp_crc32("123456789",9)==0xcbf43926);
 struct mp_home_state *home=calloc(1,sizeof *home);assert(home);mp_home_view_init(home);
#ifndef MP1_TEST_CATALOG
 struct mp_runtime *runtime=mp_runtime_boot(home);assert(runtime);
 if(!strcmp(argv[1],"invalid")){assert(!home->startup_background&&!home->startup_frame);assert(!strcmp(home->rows[0].cards[0].id,"library-empty"));puts("Invalid snapshot rejected");return 0;}
 assert(home->startup_background||home->startup_frame);assert(home->rows[0].count>0&&home->rows[0].count<=MP_HOME_VISIBLE_MAX);
#endif
#ifdef MP1_TEST_CATALOG
 if(argc==4){
  home->index[0]=home->previous[0]=(unsigned)strtoul(argv[2],NULL,10);home->captions[0].index=home->index[0];
  home->horizontal_px[0]=atoi(argv[3]);
 }
#endif
 uint32_t *pixels=calloc(960*720,4);assert(pixels);
 struct mp_font_surface surface={pixels,960,720,720,1};
 mp_home_view_draw(home,&mp_theme_default,&mp_home_layout_default,&surface,NULL,NULL);
 FILE *f=fopen(argv[1],"wb");assert(f);assert(fwrite(pixels,4,960*720,f)==960*720);fclose(f);
 #ifdef MP_RUNTIME_RELOAD_TEST
 for(unsigned generation=0;generation<6;generation++){
  FILE *source=fopen("/media/Data/System/Library/catalog.mpl","rb");assert(source);
  FILE *next=fopen("/media/Data/System/Library/catalog.next","wb");assert(next);unsigned char chunk[4096];size_t n;
  while((n=fread(chunk,1,sizeof chunk,source)))assert(fwrite(chunk,1,n,next)==n);
  fclose(source);fclose(next);assert(!rename("/media/Data/System/Library/catalog.next","/media/Data/System/Library/catalog.mpl"));
  if(!home->art_cache){home->art_cache=calloc(64,sizeof *home->art_cache);assert(home->art_cache);home->art_cached_art=home->rows[0].cards[0].art;}
  assert(mp_runtime_poll(runtime,home,1000+generation*1000));assert(!home->art_cache);assert(home->rows[0].count==5);assert(!home->startup_geometry);
  mp_home_view_draw(home,&mp_theme_default,&mp_home_layout_default,&surface,NULL,NULL);
 }
 mp_asset_cache_close(home->assets);home->assets=NULL;
#endif
 puts(home->rows[0].cards[0].title);return 0;
}
