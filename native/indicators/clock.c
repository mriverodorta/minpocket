// SPDX-License-Identifier: GPL-2.0-only
#include "clock.h"
#include "../pixelarticons.h"
#include <string.h>
#include <stdio.h>

static unsigned text_width(unsigned height,int mode)
{
 unsigned maximum=mp_font_width_px(mode==1?"00:00 AM":"00:00",height);mp_style_selection style=mp_style_get();if(!style.font)return maximum;
 static _Thread_local struct {uint64_t generation;unsigned height,width;int mode;} cache[4];static _Thread_local unsigned next;
 for(unsigned k=0;k<4;k++)if(cache[k].generation==style.generation&&cache[k].height==height&&cache[k].mode==mode)return cache[k].width;
 for(unsigned d=0;d<10;d++)for(unsigned pm=0;pm<(mode==1?2u:1u);pm++){char label[16];if(mode==1)snprintf(label,sizeof label,"%u%u:%u%u %s",d,d,d,d,pm?"PM":"AM");else snprintf(label,sizeof label,"%u%u:%u%u",d,d,d,d);unsigned width=mp_font_width_px(label,height);if(width>maximum)maximum=width;}
 unsigned k=next++%4;cache[k].generation=style.generation;cache[k].height=height;cache[k].mode=mode;cache[k].width=maximum;return maximum;
}
void mp_clock_indicator_set_mode(struct mp_clock_indicator *s,int mode)
{if(mode<0||mode>2)mode=2;if(s->mode!=mode){s->mode=mode;s->cached_hour=-1;}}
void mp_clock_indicator_set_text_height(struct mp_clock_indicator *s,unsigned height)
{s->text_height_override=height>=14&&height<=30?height:0;}
void mp_clock_indicator_set_text_selected(struct mp_clock_indicator *s,int selected)
{s->text_selected=!!selected;}
static unsigned text_height(const struct mp_clock_indicator *s,const struct mp_theme *theme)
{unsigned height=s->text_height_override?s->text_height_override:theme->status.text_height;while(height>8&&text_width(height,s->mode)>MP_CLOCK_TEXT_WIDTH)height--;return height;}
void mp_clock_indicator_init(struct mp_clock_indicator *indicator)
{
    memset(indicator, 0, sizeof *indicator);
    indicator->mode=2;
    indicator->hour = indicator->minute = indicator->cached_hour = indicator->cached_minute = -1;
}
void mp_clock_indicator_update(struct mp_clock_indicator *indicator, int hour, int minute,
    unsigned next_minute_ms, uint64_t now_ms)
{
    int ready = hour >= 0 && hour < 24 && minute >= 0 && minute < 60;
    if (ready != indicator->ready) indicator->visibility_ms = now_ms;
    indicator->ready = ready;
    if (!ready) return;
    indicator->hour = hour; indicator->minute = minute;
    unsigned delay = !next_minute_ms ? 1 : next_minute_ms > 60000 ? 60000 : next_minute_ms;
    indicator->next_minute_ms = UINT64_MAX - now_ms < delay ? UINT64_MAX : now_ms + delay;
}
static int measure(const void *context, const struct mp_theme *theme, struct mp_indicator_metrics *metrics)
{
    const struct mp_clock_indicator *indicator = context;
    unsigned height=text_height(indicator,theme),maximum=indicator->text_height_override?30:height;
    unsigned width = text_width(height,indicator->mode);
    if (width > MP_CLOCK_TEXT_WIDTH || height > 30) return -1;
    unsigned reserved=text_width(maximum,1);if(reserved>MP_CLOCK_TEXT_WIDTH)reserved=MP_CLOCK_TEXT_WIDTH;
    *metrics = (struct mp_indicator_metrics){indicator->hour >= 0 ? width : 0, theme->status.icon_height, reserved};
    return 0;
}
static void tick(void *context, const struct mp_theme *theme, struct mp_ui_clock *clock,
    struct mp_indicator_frame *frame)
{
    struct mp_clock_indicator *indicator = context;
    unsigned height = text_height(indicator,theme);
    uint64_t style=mp_style_get().generation;
    if (indicator->hour >= 0 && (indicator->hour != indicator->cached_hour ||
        indicator->minute != indicator->cached_minute || height != indicator->text_height || indicator->cached_selected != indicator->text_selected || indicator->style_generation!=style)) {
        indicator->style_generation=style;
        unsigned hour=(unsigned)indicator->hour%24,minute=(unsigned)indicator->minute%60;
        if(indicator->mode==1)snprintf(indicator->label,sizeof indicator->label,"%02u:%02u %s",hour%12?hour%12:12,minute,hour<12?"AM":"PM");
        else snprintf(indicator->label,sizeof indicator->label,"%02u:%02u",hour,minute);
        indicator->cached_hour = indicator->hour; indicator->cached_minute = indicator->minute;
        indicator->cached_selected = indicator->text_selected;
        indicator->text_height = height; indicator->text_width = text_width(height,indicator->mode);
        memset(indicator->pixels, 0, sizeof indicator->pixels);
        int top,bottom;mp_font_ink_bounds_px(indicator->label,height,&top,&bottom);indicator->raster_top=top;indicator->raster_height=bottom>top?(unsigned)(bottom-top):height;
        if(indicator->text_width>MP_CLOCK_TEXT_WIDTH||indicator->raster_height>MP_CLOCK_TEXT_HEIGHT){indicator->text_width=0;indicator->raster_height=0;return;}
        struct mp_ui_index_surface surface={indicator->pixels,indicator->text_width,indicator->raster_height,indicator->text_width};
        mp_ui_index_text_px(&surface,0,-top,height,indicator->label,indicator->text_selected?MP_THEME_DEBUG_TEXT:MP_THEME_STATUS_TEXT);
        ++indicator->stats.label_builds;
    }
    if (indicator->ready) {
        uint64_t remaining = indicator->next_minute_ms > clock->now_ms ? indicator->next_minute_ms - clock->now_ms : 1000;
        mp_ui_clock_request(clock, remaining > 60000 ? 60000 : (unsigned)remaining);
    }
    *frame = (struct mp_indicator_frame){indicator->ready, indicator->stats.label_builds, indicator->visibility_ms};
}
static void paint(const void *context, const struct mp_theme *theme, struct mp_ui_index_surface *window)
{
    const struct mp_clock_indicator *indicator = context;
    int y = theme->status.icon_height > 30 ?
        (int)(theme->status.icon_height - indicator->text_height) / 2 : 0;
    mp_ui_index_sprite(window, 0, y+indicator->raster_top, indicator->pixels, indicator->text_width, indicator->raster_height, indicator->text_width);
}
const struct mp_status_indicator_ops mp_clock_indicator_ops = {measure, tick, paint};
