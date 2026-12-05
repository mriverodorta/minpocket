/* SPDX-License-Identifier: GPL-2.0-only */
#include "../include/minpocket-document.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../pixel.h"
static void *render(void *unused){
 (void)unused;mp_ui_document *d=mp_ui_document_create(64,64);assert(d);uint32_t *p=calloc(960*720+32,4);assert(p);
 mp_ui_canvas c={p+16,960,720,1,960};for(unsigned i=0;i<16;i++)p[i]=p[960*720+16+i]=0xdeadbeef;
 for(unsigned n=0;n<16;n++){
  assert(!mp_ui_document_begin(d,960,720));assert(mp_ui_document_begin(d,960,720)==-1);
  /* The layout adapter may nest inside an application document. */
  mp_ui_bounds bounds;mp_ui_layout_item item={30,0,30};assert(!mp_ui_layout_arrange((mp_ui_bounds){0,0,40,40},MP_UI_LAYOUT_ROW,0,0,0,0,&item,1,&bounds));
  CLAY({.layout={.sizing={CLAY_SIZING_FIXED(960),CLAY_SIZING_FIXED(720)}},.backgroundColor={10,20,30,255}}){CLAY_TEXT(CLAY_STRING("SDK document"),CLAY_TEXT_CONFIG({.fontSize=24,.textColor={240,240,240,255}}));}
  assert(!mp_ui_document_end(d,&c,NULL,NULL));assert(mp_ui_document_end(d,&c,NULL,NULL)==-1);
 }
 for(unsigned i=0;i<16;i++)assert(p[i]==0xdeadbeef&&p[960*720+16+i]==0xdeadbeef);
 assert(!mp_ui_document_begin(d,960,720));assert(mp_ui_document_end(d,NULL,NULL,NULL)==-1);assert(!mp_ui_document_begin(d,960,720));mp_ui_document_destroy(d);mp_ui_layout_release();free(p);return NULL;
}
static void blends(void){
 for(unsigned rotated=0;rotated<2;rotated++)for(unsigned alpha=0;alpha<=255;alpha++){
  uint32_t pixels[32*24+16];for(unsigned i=0;i<32*24+16;i++)pixels[i]=0x12345678;
  mp_ui_canvas c={pixels+8+(rotated?31*24:0),32,24,rotated?-24:1,rotated?1:32};
  mp_ui_document *d=mp_ui_document_create(64,64);assert(d);assert(!mp_ui_document_begin(d,32,24));
  CLAY({.layout={.sizing={CLAY_SIZING_FIXED(32),CLAY_SIZING_FIXED(24)}},.clip={.horizontal=true,.vertical=true}}){
   CLAY({.layout={.sizing={CLAY_SIZING_FIXED(20),CLAY_SIZING_FIXED(18)}},.floating={.offset={-3,-2},.attachTo=CLAY_ATTACH_TO_PARENT},.backgroundColor={30,90,170,(float)alpha}}){}
  }
  assert(!mp_ui_document_end(d,&c,NULL,NULL));
  for(unsigned y=0;y<24;y++)for(unsigned x=0;x<32;x++){
   uint32_t expected=x<17&&y<16?mp_pixel_blend(0x12345678,0x1e5aaa,alpha):0x12345678;
   assert(c.pixels[(ptrdiff_t)x*c.x_stride+(ptrdiff_t)y*c.y_stride]==expected);
  }
  for(unsigned i=0;i<8;i++)assert(pixels[i]==0x12345678&&pixels[32*24+8+i]==0x12345678);
  mp_ui_document_destroy(d);
 }
}
int main(void){mp_theme_configure(0);blends();pthread_t threads[2];for(unsigned i=0;i<2;i++)assert(!pthread_create(&threads[i],NULL,render,NULL));for(unsigned i=0;i<2;i++)assert(!pthread_join(threads[i],NULL));puts("SDK document: nested adapter, lifecycle recovery, concurrent contexts and canvas guards passed.");return 0;}
