/* SPDX-License-Identifier: GPL-2.0-only */
#include "../indicators/activity.h"
#include "../status-bar.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
int main(void)
{
 struct mp_status_bar *bar=calloc(1,sizeof *bar);assert(bar);
 struct mp_theme theme=mp_theme_default;
 theme.status.indicator_order[0]="activity";theme.status.indicator_order_count=1;
 assert(!mp_status_bar_init(bar,&theme,960,720));
 struct mp_activity_indicator activity={0};
 struct mp_status_indicator item={"activity",&mp_activity_indicator_ops,&activity};
 assert(!mp_status_bar_register(bar,&item,0,0));
 mp_activity_update(&activity,"",1,1);activity.icon=1;
 mp_status_bar_tick(bar,1,0);
 struct mp_ui_rect box;assert(!mp_status_bar_item_layout(bar,"activity",&box)&&box.width>0&&box.height==theme.status.icon_height);
 uint32_t *pixels=calloc(960*720,sizeof *pixels);assert(pixels);
 struct mp_font_surface surface={pixels,960,720,1,960};struct mp_status_bar_cache cache={0};
 assert(mp_status_bar_paint(bar,&surface,&cache)>=0);
 unsigned changed=0;for(unsigned i=0;i<960*720;i++)if(pixels[i])changed++;
 assert(changed>0);
 mp_activity_update(&activity,"100%",1,2);mp_status_bar_tick(bar,2,0);
 assert(!mp_status_bar_item_layout(bar,"activity",&box)&&box.width>theme.status.icon_height);
 mp_activity_update(&activity,"",0,3);mp_status_bar_tick(bar,3,0);
 assert(!mp_status_bar_item_layout(bar,"activity",&box)&&!box.width);
 assert(mp_status_bar_paint(bar,&surface,&cache)>=0);
 for(unsigned i=0;i<960*720;i++)assert(!pixels[i]);
 mp_status_bar_cache_dispose(&cache);mp_status_bar_dispose(bar);free(pixels);free(bar);
 puts("Activity: icon-only, percentage, bounded layout, painting and tray removal passed.");
 return 0;
}
