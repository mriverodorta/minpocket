// SPDX-License-Identifier: GPL-2.0-only
#include "home.h"
#include "status-bar.h"
#include "indicators/battery.h"
#include "indicators/wifi.h"
#include "indicators/clock.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint32_t normal[960*720], portrait[960*720];
int main(int argc,char **argv)
{
    assert(mp_home_focus_move(0,1,1)==0);
    assert(mp_home_focus_move(0,0,1)==1);
    assert(mp_home_focus_move(1,1,-1)==3);
    assert(mp_home_focus_move(3,1,1)==1);
    assert(mp_home_focus_move(3,0,-1)==0);
    assert(mp_home_activate(0)==MP_HOME_OPEN_GAME);
    assert(mp_home_activate(1)==MP_HOME_OPEN_LIBRARY);
    assert(mp_home_activate(2)==MP_HOME_OPEN_DISPLAY);
    assert(mp_home_activate(3)==MP_HOME_OPEN_POWER);
    assert(mp_home_activate(4)==MP_HOME_NONE);
    struct mp_font_surface a={normal,960,720,1,960};
    struct mp_font_surface b={portrait+959*720,960,720,-720,1};
    for(int view=MP_HOME;view<=MP_HOME_GAME;view++)for(unsigned focus=0;focus<4;focus++) {
        mp_home_draw(&a,&mp_theme_default,view,focus);
        mp_home_draw(&b,&mp_theme_default,view,focus);
        for(int y=0;y<720;y++)for(int x=0;x<960;x++)
            assert(normal[y*960+x]==portrait[(959-x)*720+y]);
    }
    if(argc<2) { puts("Home navigation and portrait pixels passed"); return 0; }
    enum mp_home_view view=argc>2?(enum mp_home_view)atoi(argv[2]):MP_HOME;
    unsigned focus=argc>3?(unsigned)atoi(argv[3]):0;
    mp_home_draw(&a,&mp_theme_default,view,focus);
    struct mp_status_bar bar;struct mp_status_bar_cache cache={0};
    struct mp_battery_indicator battery;struct mp_wifi_indicator wifi;struct mp_clock_indicator clock;
    assert(!mp_status_bar_init(&bar,&mp_theme_default,960,720));
    mp_battery_indicator_init(&battery);mp_wifi_indicator_init(&wifi);mp_clock_indicator_init(&clock);
    struct mp_status_indicator providers[]={
      {"battery",&mp_battery_indicator_ops,&battery},
      {"wifi",&mp_wifi_indicator_ops,&wifi},{"clock",&mp_clock_indicator_ops,&clock}};
    for(int i=0;i<3;i++)assert(!mp_status_bar_register(&bar,&providers[i],i,0));
    mp_battery_indicator_update(&battery,(struct mp_battery_reading){75,MP_BATTERY_CHARGING},0);
    mp_wifi_indicator_update(&wifi,(struct mp_wifi_reading){MP_WIFI_CONNECTED,-42},0);
    mp_clock_indicator_update(&clock,21,48,60000,0);
    mp_status_bar_tick(&bar,2000,0);assert(mp_status_bar_paint(&bar,&a,&cache)>=0);
    FILE *f=fopen(argv[1],"wb");assert(f);
    for(unsigned i=0;i<960*720;i++) {
        uint32_t c=normal[i];unsigned char px[]={c>>16,c>>8,c,255};
        assert(fwrite(px,1,4,f)==4);
    }
    fclose(f);mp_status_bar_cache_dispose(&cache);mp_status_bar_dispose(&bar);
    return 0;
}
