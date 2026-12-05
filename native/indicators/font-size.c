// SPDX-License-Identifier: GPL-2.0-only
#include "font-size.h"
#include <stdio.h>
#include <string.h>
void mp_font_size_update_key(struct mp_font_size_indicator *s,const char *key,unsigned height,int visible,uint64_t now)
{
 visible=!!visible;if(s->visible!=visible){s->visible=visible;s->visibility_ms=now;++s->revision;}
 if(s->height!=height){s->height=height;++s->revision;}
 if(strncmp(s->key,key,2)){s->key[0]=key[0];s->key[1]=key[1];s->key[2]=0;++s->revision;}
}
void mp_font_size_update(struct mp_font_size_indicator *s,unsigned height,int visible,uint64_t now)
{mp_font_size_update_key(s,"T1",height,visible,now);}
static int measure(const void *ctx,const struct mp_theme *theme,struct mp_indicator_metrics *m)
{
 (void)ctx;*m=(struct mp_indicator_metrics){mp_font_width_px("T1 84px",18),theme->status.icon_height,mp_font_width_px("T1 84px",18)};return 0;
}
static void tick(void *ctx,const struct mp_theme *theme,struct mp_ui_clock *clock,struct mp_indicator_frame *f)
{
 (void)theme;(void)clock;struct mp_font_size_indicator *s=ctx;
 if(s->cached_height!=s->height||strcmp(s->cached_key,s->key)){
  char label[16];snprintf(label,sizeof label,s->key[1]==':'?"%s%upx":"%s %upx",s->key,s->height);
  s->width=mp_font_width_px(label,18);if(s->width>128)s->width=128;
  uint32_t rgb[128*30]={0};struct mp_font_surface surface={rgb,s->width,30,1,(ptrdiff_t)s->width};
  mp_font_draw_px(&surface,0,3,18,label,1);memset(s->pixels,0,sizeof s->pixels);
  for(unsigned i=0;i<s->width*30;i++)if(rgb[i])s->pixels[i]=MP_THEME_STATUS_TEXT;
  s->cached_height=s->height;memcpy(s->cached_key,s->key,sizeof s->key);
 }
 *f=(struct mp_indicator_frame){s->visible,s->revision,s->visibility_ms};
}
static void paint(const void *ctx,const struct mp_theme *theme,struct mp_ui_index_surface *surface)
{
 (void)theme;const struct mp_font_size_indicator *s=ctx;
 mp_ui_index_sprite(surface,0,0,s->pixels,s->width,30,s->width);
}
const struct mp_status_indicator_ops mp_font_size_indicator_ops={measure,tick,paint};
