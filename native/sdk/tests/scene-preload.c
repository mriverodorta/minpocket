/* SPDX-License-Identifier: GPL-2.0-only */
#include "../ui/scene-internal.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include "../../text-wrap.h"
static uint32_t props[MP_SCENE_NODE_WORDS];
static void compare(mp_ui_scene *s,uint64_t key,const char *text,int last){
 props[SC_FLAGS]=last?SC_LAST_LINE:0;mp_ui_bounds b={0,0,200,props[SC_H_MODE]==SC_FIT_CONTENT?0:58};uint64_t gen=mp_style_get().generation;sc_preparation_request(s,key,gen,props,text,b);unsigned w=0,h=0;unsigned char *mask=NULL;
 for(unsigned i=0;i<200&&!mask;i++){usleep(1000);mask=sc_preparation_take(s,key,gen,&w,&h);}struct mp_text_layout expected;mp_text_wrap(text,200,props[SC_FONT],props[SC_LINES],MP_TEXT_ELLIPSIS,&expected);unsigned expected_h=props[SC_H_MODE]==SC_FIT_CONTENT?expected.box_height:58+(last?mp_text_last_line_offset(&expected,props[SC_FONT]):0);assert(mask&&w==200&&h==expected_h);uint32_t *pixels=calloc(w*h,4);assert(pixels);b=(mp_ui_bounds){0,0,(int)w,(int)h};mp_scene_paint paint={.opacity=255};paint.value.text=text;assert(sc_glyph_render(NULL,&paint,props,&b,pixels));for(unsigned i=0;i<w*h;i++)assert(mask[i]==(unsigned char)pixels[i]);free(pixels);free(mask);
}
int main(void){
 assert(!mp_ui_scene_prepare(NULL,NULL,8));props[SC_KIND]=SC_TEXT;props[SC_FONT]=21;props[SC_LINES]=2;props[SC_OPACITY]=255;mp_ui_scene *s=calloc(1,sizeof *s);assert(s);compare(s,1,"Prepared glyph coverage",0);compare(s,2,"Two lines\nanchored upward",1);
 props[SC_H_MODE]=SC_FIT_CONTENT;compare(s,3,"Natural text height",0);compare(s,4,"Two lines\nanchored upward",1);props[SC_H_MODE]=SC_FIXED;
 for(unsigned font=1;font<6;font++){assert(!mp_style_configure(font,0));compare(s,10000+font,"Smooth face and prepared glyphs",0);}assert(!mp_style_configure(0,0));
 for(unsigned cycle=0;cycle<40;cycle++){for(unsigned i=0;i<48;i++)sc_preparation_request(s,100+cycle*48+i,mp_style_get().generation,props,"Bounded cancellation and ownership",(mp_ui_bounds){0,0,400,100});sc_preparation_destroy(s);assert(!s->preparation);}
 props[SC_FLAGS]=0;sc_preparation_request(s,9999,mp_style_get().generation+1,props,"Stale generation",(mp_ui_bounds){0,0,200,58});usleep(30000);unsigned w=0,h=0;assert(!sc_preparation_take(s,9999,mp_style_get().generation,&w,&h));sc_preparation_destroy(s);free(s);puts("Glyph preparation: exact coverage, last-line geometry, bounded queue, stale generation and repeated queued destruction passed");return 0;
}
