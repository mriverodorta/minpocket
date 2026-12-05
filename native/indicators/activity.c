/* SPDX-License-Identifier: GPL-2.0-only */
#include "activity.h"
#include "../font.h"
#include <stdio.h>
#include <string.h>
void mp_activity_update(struct mp_activity_indicator *s,const char *label,int visible,uint64_t now)
{
 if(s->visible!=visible)s->visibility_ms=now;
 if(s->visible!=visible||strcmp(s->label,label)){snprintf(s->label,sizeof s->label,"%s",label);s->visible=visible;++s->stamp;}
}
/* Authored native status glyphs: three-pixel strokes at the default 30px
 * height, matching the battery/Wi-Fi status family rather than 7px UI symbols. */
static const char glyphs[3][10][10]={
 {".#######.",".#.....#.",".#.###.#.",".#.....#.",".#.###.#.",".#.....#.",".#.###.#.",".#.....#.",".#.....#.",".#######."},
 {"....#....","....#....","....#....",".#..#..#.","..#.#.#..","...###...","....#....","#.......#","#.......#","#########"},
 {"....#....","...#.#...","...#.#...","..#...#..","..#.#.#..",".#..#..#.",".#..#..#.","#.......#","#...#...#","#########"}
};
static unsigned glyph_scale(const struct mp_theme *theme){unsigned scale=theme->status.icon_height/10;return scale>3?3:scale?scale:1;}
static int measure(const void *context,const struct mp_theme *theme,struct mp_indicator_metrics *metrics)
{
 const struct mp_activity_indicator *s=context;unsigned text=mp_font_width_px(s->label,theme->status.text_height),width=text+(text?theme->status.text_gap:0)+9*glyph_scale(theme);
 *metrics=(struct mp_indicator_metrics){s->visible?width:0,theme->status.icon_height,160};return width>160?-1:0;
}
static void tick(void *context,const struct mp_theme *theme,struct mp_ui_clock *clock,struct mp_indicator_frame *frame)
{(void)theme;(void)clock;struct mp_activity_indicator *s=context;*frame=(struct mp_indicator_frame){s->visible,s->stamp,s->visibility_ms};}
static void paint(const void *context,const struct mp_theme *theme,struct mp_ui_index_surface *window)
{
 const struct mp_activity_indicator *s=context;unsigned scale=glyph_scale(theme),height=10*scale;
 unsigned text=mp_font_width_px(s->label,theme->status.text_height),left=text+(text?theme->status.text_gap:0),top=theme->status.icon_height>height?(theme->status.icon_height-height)/2:0;
 unsigned which=s->icon>=0&&s->icon<3?(unsigned)s->icon:0;
 const uint8_t *smooth=mp_style_icon((enum mp_style_glyph)(MP_ICON_TASK+which),48);
 if(smooth)mp_ui_index_mask(window,(int)left,(int)(theme->status.icon_height-9*scale)/2,9*scale,smooth,48,5,255);
 else for(unsigned y=0;y<height&&top+y<window->height;y++)for(unsigned x=0;x<9*scale&&left+x<window->width;x++)if(glyphs[which][y/scale][x/scale]=='#')window->pixels[(top+y)*window->stride+left+x]=5;
 int text_y=theme->status.icon_height>theme->status.text_height?(int)(theme->status.icon_height-theme->status.text_height)/2:0;
 mp_ui_index_text_px(window,0,text_y,theme->status.text_height,s->label,MP_THEME_STATUS_TEXT);
}
const struct mp_status_indicator_ops mp_activity_indicator_ops={measure,tick,paint};
