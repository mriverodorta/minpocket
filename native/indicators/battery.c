// SPDX-License-Identifier: GPL-2.0-only
#include "battery.h"
#include "../pixelarticons.h"
#include "../battery-glyphs.generated.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>

void mp_battery_indicator_show_percentage(struct mp_battery_indicator *s,int show)
{if(s->hide_percentage==!!show){s->hide_percentage=!show;s->label_level=INT_MIN;}}
void mp_battery_indicator_set_text_height(struct mp_battery_indicator *s,unsigned height)
{s->text_height_override=height>=14&&height<=30?height:0;}
void mp_battery_indicator_set_text_selected(struct mp_battery_indicator *s,int selected)
{s->text_selected=!!selected;}
static unsigned percentage_width(int level,unsigned height);
static unsigned maximum_percentage_width(unsigned height)
{unsigned width=percentage_width(0,height),two=percentage_width(10,height),full=percentage_width(100,height);if(two>width)width=two;if(full>width)width=full;return width;}
static unsigned text_height(const struct mp_battery_indicator *s,const struct mp_theme *theme)
{unsigned height=s->text_height_override?s->text_height_override:theme->status.text_height;while(height>8&&maximum_percentage_width(height)>MP_BATTERY_TEXT_WIDTH)height--;return height;}
void mp_battery_indicator_init(struct mp_battery_indicator *indicator)
{
    memset(indicator, 0, sizeof *indicator);
    indicator->critical_percent = 5;
    indicator->small_level = indicator->label_level = INT_MIN;
    indicator->sample = (struct mp_battery_reading){-1, MP_BATTERY_UNKNOWN};
    mp_battery_init(&indicator->battery);
}

/* Distinguish animation modes/ranges so repeated samples preserve phase. */
static unsigned blink_state(struct mp_battery_reading reading,int critical_percent)
{
    if (reading.level < 0 || reading.level > 100) return 0;
    if (reading.state == MP_BATTERY_CHARGING)
        return reading.level == 100 ? 0 : reading.level <= 33 ? 2 : reading.level <= 66 ? 3 : 4;
    return reading.level <= critical_percent ? 1 : 0;
}

void mp_battery_indicator_update(struct mp_battery_indicator *indicator,
                                 struct mp_battery_reading reading, uint64_t now_ms)
{
    int ready = reading.level >= 0 && reading.level <= 100;
    if (ready != indicator->ready) indicator->visibility_ms = now_ms;
    if (ready && (!indicator->ready || blink_state(reading,indicator->critical_percent) != blink_state(indicator->sample,indicator->critical_percent)))
        indicator->blink_epoch_ms = now_ms;
    indicator->critical = ready && reading.level <= indicator->critical_percent && reading.state != MP_BATTERY_CHARGING;
    indicator->ready = ready;
    indicator->sample = ready ? reading : (struct mp_battery_reading){-1, MP_BATTERY_UNKNOWN};
    if (!ready) reading = (struct mp_battery_reading){indicator->battery.reading.level, MP_BATTERY_UNKNOWN};
    mp_battery_update(&indicator->battery, reading, now_ms);
}

void mp_battery_indicator_set_critical_percent(struct mp_battery_indicator *indicator,int percent,uint64_t now_ms)
{
    percent=mp_battery_critical_percent(percent);
    if(indicator->critical_percent==percent)return;
    unsigned previous=blink_state(indicator->sample,indicator->critical_percent);
    indicator->critical_percent=percent;
    if(previous!=blink_state(indicator->sample,percent))indicator->blink_epoch_ms=now_ms;
    mp_battery_indicator_update(indicator,indicator->sample,now_ms);
}

static unsigned battery_icon_size(unsigned height)
{
    /* The battery silhouette occupies only the middle of the glyph canvas. */
    return height == MP_PIXELARTICON_STATUS_HEIGHT ? height : height - 6;
}

static unsigned percentage_width(int level,unsigned height)
{
 mp_style_selection style=mp_style_get();if(!style.font)return mp_font_width_px(level==100?"100%":level>=10?"00%":"0%",height);
 static _Thread_local struct {uint64_t generation;unsigned height,width[3];} cache[2];static _Thread_local unsigned next;
 unsigned group=level==100?2:level>=10?1:0;
 for(unsigned k=0;k<2;k++)if(cache[k].generation==style.generation&&cache[k].height==height)return cache[k].width[group];
 unsigned k=next++%2;cache[k].generation=style.generation;cache[k].height=height;memset(cache[k].width,0,sizeof cache[k].width);
 for(unsigned i=0;i<=100;i++){char text[8];snprintf(text,sizeof text,"%u%%",i);unsigned g=i==100?2:i>=10?1:0,w=mp_font_width_px(text,height);if(w>cache[k].width[g])cache[k].width[g]=w;}
 return cache[k].width[group];
}
static int measure(const void *context, const struct mp_theme *theme, struct mp_indicator_metrics *metrics)
{
    const struct mp_battery_indicator *indicator = context;
    int level = indicator->battery.reading.level;
    unsigned height=text_height(indicator,theme),maximum=indicator->text_height_override?30:height;
    unsigned art_width = theme->status.icon_height >= 30 ?
        battery_icon_size(theme->status.icon_height) + MP_PIXELARTICON_SLOT - MP_PIXELARTICON_SIZE :
        MP_BATTERY_SMALL_WIDTH;
    unsigned width = level >= 0 && level <= 100 ?
        (indicator->hide_percentage&&!indicator->critical?0:(percentage_width(level,height)>MP_BATTERY_TEXT_WIDTH?MP_BATTERY_TEXT_WIDTH:percentage_width(level,height))+theme->status.text_gap)+art_width : 0;
    unsigned reserved_text=maximum_percentage_width(maximum);if(reserved_text>MP_BATTERY_TEXT_WIDTH)reserved_text=MP_BATTERY_TEXT_WIDTH;
    *metrics = (struct mp_indicator_metrics){width, theme->status.icon_height,
        reserved_text + theme->status.text_gap + art_width};
    return 0;
}

static void prepare(struct mp_battery_indicator *indicator, const struct mp_theme *theme)
{
    if (theme->status.icon_height < 30 &&
        (indicator->small_level != indicator->battery.reading.level ||
         indicator->art_height != theme->status.icon_height)) {
        for (unsigned i = 0; i < indicator->battery.frame_count; ++i)
            mp_battery_small_art(indicator->battery.frames[i], indicator->small_frames[i]);
        indicator->small_level = indicator->battery.reading.level;
        ++indicator->stats.battery_builds;
    }
    indicator->art_height = theme->status.icon_height;
    unsigned height = text_height(indicator,theme);
    int critical = theme->status.icon_height >= 30 && indicator->critical;
    uint64_t style=mp_style_get().generation;
    if (indicator->label_level == indicator->battery.reading.level && indicator->label_height == height && indicator->cached_selected == indicator->text_selected && indicator->cached_critical == critical && indicator->style_generation==style) return;
    indicator->style_generation=style;
    indicator->label_level = indicator->battery.reading.level;
    indicator->label_height = height;
    indicator->cached_selected = indicator->text_selected;
    indicator->cached_critical = critical;
    ++indicator->stats.label_builds;
    memset(indicator->percentage, 0, sizeof indicator->percentage);
    if (indicator->battery.reading.level < 0 || indicator->battery.reading.level > 100) {
        indicator->percentage_width = 0;
        return;
    }
    char label[8];
    snprintf(label, sizeof label, "%d%%", indicator->battery.reading.level);
    indicator->percentage_width = mp_font_width_px(label,height);
    int top,bottom;mp_font_ink_bounds_px(label,height,&top,&bottom);
    indicator->percentage_top=top;indicator->percentage_height=bottom>top?(unsigned)(bottom-top):height;
    if(indicator->percentage_width>MP_BATTERY_TEXT_WIDTH||indicator->percentage_height>MP_BATTERY_TEXT_HEIGHT){indicator->percentage_width=0;return;}
    struct mp_ui_index_surface surface={indicator->percentage,indicator->percentage_width,indicator->percentage_height,indicator->percentage_width};
    mp_ui_index_text_px(&surface,0,-top,height,label,critical?MP_THEME_STATUS_ALERT:indicator->text_selected?MP_THEME_DEBUG_TEXT:MP_THEME_STATUS_TEXT);
}

static unsigned battery_glyph(const struct mp_battery_indicator *indicator, struct mp_ui_clock *clock)
{
    enum { HALF_MS = 500, CYCLE_MS = 1000 };
    int level = indicator->battery.reading.level;
    unsigned filled = level <= 5 ? 0 : level <= 33 ? 1 : level <= 66 ? 2 : 3;
    int charging = indicator->ready && indicator->sample.state == MP_BATTERY_CHARGING && level < 100;
    if (!indicator->ready || (!indicator->critical && !charging)) return filled;

    unsigned phase = 0;
    if (clock->animate) {
        uint64_t epoch = indicator->blink_epoch_ms;
        phase = clock->now_ms >= epoch ? (unsigned)((clock->now_ms - epoch) % CYCLE_MS) : 0;
        mp_ui_clock_request(clock, HALF_MS - phase % HALF_MS);
    }
    if (indicator->critical)
        return phase < HALF_MS ? 0 : MP_BATTERY_GLYPH_COUNT;
    unsigned active = level <= 33 ? 1 : level <= 66 ? 2 : 3;
    /* Only the active slot changes; completed slots and casing stay solid. */
    return phase < HALF_MS ? active : active - 1;
}

static void tick(void *context, const struct mp_theme *theme, struct mp_ui_clock *clock,
                 struct mp_indicator_frame *frame)
{
    struct mp_battery_indicator *indicator = context;
    prepare(indicator, theme);
    if (theme->status.icon_height >= 30) {
        indicator->frame = battery_glyph(indicator, clock);
    } else {
        indicator->frame = mp_battery_frame(&indicator->battery, clock->now_ms, clock->animate);
        mp_ui_clock_request(clock, mp_battery_wait_ms(&indicator->battery, clock->now_ms, clock->animate));
    }
    *frame = (struct mp_indicator_frame){.visible = indicator->ready,
        .stamp = ((uint64_t)indicator->battery.revision << 32) | ((uint64_t)indicator->stats.label_builds << 8) | indicator->frame,
        .visibility_ms = indicator->visibility_ms};
}

static void paint(const void *context, const struct mp_theme *theme, struct mp_ui_index_surface *window)
{
    const struct mp_battery_indicator *indicator = context;
    int text_y = theme->status.icon_height > 30 ?
        (int)(theme->status.icon_height - indicator->label_height) / 2 : 0;
    int show=!indicator->hide_percentage||indicator->critical;
    if(show)mp_ui_index_sprite(window, 0, text_y+indicator->percentage_top, indicator->percentage, indicator->percentage_width,
        indicator->percentage_height, indicator->percentage_width);
    int x = show&&indicator->percentage_width?(int)(indicator->percentage_width + theme->status.text_gap):0;
    if (theme->status.icon_height < 30) {
        mp_ui_index_sprite(window, x, 0, indicator->small_frames[indicator->frame],
            MP_BATTERY_SMALL_WIDTH, MP_BATTERY_SMALL_HEIGHT, MP_BATTERY_SMALL_WIDTH);
        return;
    }
    if (indicator->frame >= MP_BATTERY_GLYPH_COUNT) return;

    unsigned size = battery_icon_size(theme->status.icon_height);
    unsigned top = (theme->status.icon_height - size) / 2;
    x += (MP_PIXELARTICON_SLOT - MP_PIXELARTICON_SIZE) / 2;
    const uint8_t *smooth=mp_style_icon((enum mp_style_glyph)(MP_ICON_BATTERY_EMPTY+indicator->frame),48);
    if(smooth){mp_ui_index_mask(window,x,(int)top,size,smooth,48,indicator->critical?MP_THEME_STATUS_ALERT:5,255);return;}
    const uint8_t *glyph = mp_battery_glyphs[indicator->frame];
    for (unsigned row = 0; row < size && top + row < window->height; ++row) {
        uint8_t *dest = window->pixels + (top + row) * window->stride;
        const uint8_t *source = glyph + (row * MP_BATTERY_GLYPH_EDGE / size) * MP_BATTERY_GLYPH_EDGE;
        for (unsigned col = 0; col < size && (unsigned)x + col < window->width; ++col) {
            uint8_t ink = source[col * MP_BATTERY_GLYPH_EDGE / size];
            if (ink) dest[x + col] = indicator->critical ? MP_THEME_STATUS_ALERT : ink;
        }
    }
}

const struct mp_status_indicator_ops mp_battery_indicator_ops = {measure, tick, paint};
