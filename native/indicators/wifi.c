// SPDX-License-Identifier: GPL-2.0-only
#include "wifi.h"
#include <string.h>
#include "../pixelarticons.h"

void mp_wifi_indicator_init(struct mp_wifi_indicator *indicator)
{
    memset(indicator, 0, sizeof *indicator);
    mp_wifi_init(&indicator->wifi);
}

void mp_wifi_indicator_update(struct mp_wifi_indicator *indicator,
                              struct mp_wifi_reading reading, uint64_t now_ms)
{
    int was_visible = indicator->wifi.reading.state != MP_WIFI_UNKNOWN;
    mp_wifi_update(&indicator->wifi, reading, now_ms);
    if (was_visible != (indicator->wifi.reading.state != MP_WIFI_UNKNOWN)) indicator->visibility_ms = now_ms;
}

static int measure(const void *context, const struct mp_theme *theme, struct mp_indicator_metrics *metrics)
{
    (void)context;
    unsigned width = theme->status.icon_height >= 30 ?
        mp_pixelarticon_status_slot(theme->status.icon_height) : MP_WIFI_ICON_WIDTH;
    *metrics = (struct mp_indicator_metrics){width, theme->status.icon_height, width};
    return 0;
}

static void pixelart_wifi(enum mp_wifi_state state, unsigned level, unsigned stage,
                          uint8_t *pixels)
{
    static const uint8_t fade[] = {3, 12, 11, 10, 5};
    memset(pixels, 0, MP_PIXELARTICON_SIZE * MP_PIXELARTICON_SIZE);
    for (unsigned y = 0; y < MP_PIXELARTICON_SIZE; ++y) {
        uint32_t mask = mp_icon_wifi[y];
        while (mask) {
            unsigned x = (unsigned)__builtin_ctz(mask);
            mask &= mask - 1;
            /* Split the upstream silhouette into outer, middle, and inner arcs. */
            unsigned required = 1;
            if (y < 9 || x < 3 || x >= 21)
                required = 3;
            else if (y < 14 || (y == 14 && (x <= 5 || x >= 18)))
                required = 2;
            uint8_t ink = 3;
            if (state == MP_WIFI_CONNECTED && required <= level)
                ink = 5;
            else if (state == MP_WIFI_CONNECTING && required <= level)
                ink = required == level ? fade[stage] : 5;
            pixels[y * MP_PIXELARTICON_SIZE + x] = ink;
        }
    }
    if (state == MP_WIFI_OFFLINE) {
        for (unsigned y = 3; y < 21; ++y) {
            unsigned x = 22 - y;
            pixels[y * MP_PIXELARTICON_SIZE + x] = 6;
            pixels[y * MP_PIXELARTICON_SIZE + x + 1] = 6;
        }
    }
}

static void tick(void *context, const struct mp_theme *theme, struct mp_ui_clock *clock,
                 struct mp_indicator_frame *frame)
{
    struct mp_wifi_indicator *indicator = context;
    if (theme->status.icon_height >= 30 && indicator->native_revision != indicator->wifi.revision) {
        pixelart_wifi(indicator->wifi.reading.state, indicator->wifi.level, 4, indicator->native_frames[0]);
        for (unsigned i = 0; i < MP_WIFI_JOIN_FRAMES; ++i)
            pixelart_wifi(MP_WIFI_CONNECTING, i / 5, i % 5, indicator->native_frames[1 + i]);
        indicator->native_revision = indicator->wifi.revision;
    }
    struct mp_wifi_visual visual = mp_wifi_visual(&indicator->wifi, clock->now_ms, clock->animate);
    indicator->frame = visual.frame;
    mp_ui_clock_request(clock, mp_wifi_wait_ms(&indicator->wifi, clock->now_ms, clock->animate));
    *frame = (struct mp_indicator_frame){.visible = indicator->wifi.reading.state != MP_WIFI_UNKNOWN,
        .stamp = visual.stamp, .visibility_ms = indicator->visibility_ms};
}

static void paint(const void *context, const struct mp_theme *theme, struct mp_ui_index_surface *window)
{
    const struct mp_wifi_indicator *indicator = context;
    const uint8_t *full=mp_style_icon(MP_ICON_WIFI_3,48);
    if(full&&theme->status.icon_height>=30){
        unsigned size=theme->status.icon_height-6;int left=(MP_PIXELARTICON_SLOT-MP_PIXELARTICON_SIZE)/2,top=(int)(theme->status.icon_height-size)/2;
        mp_ui_index_mask(window,left,top,size,full,48,3,255);
        if(indicator->wifi.reading.state==MP_WIFI_OFFLINE){mp_ui_index_mask(window,left,top,size,mp_style_icon(MP_ICON_WIFI_OFFLINE,48),48,6,255);return;}
        unsigned level=indicator->wifi.level;
        if(indicator->wifi.reading.state==MP_WIFI_CONNECTING&&indicator->frame){unsigned frame=indicator->frame-1;level=frame/5;unsigned stage=frame%5;static const unsigned fade[]={0,64,128,192,255};
            if(level)mp_ui_index_mask(window,left,top,size,mp_style_icon((enum mp_style_glyph)(MP_ICON_WIFI_0+level-1),48),48,5,255);
            mp_ui_index_mask(window,left,top,size,mp_style_icon((enum mp_style_glyph)(MP_ICON_WIFI_0+level),48),48,5,fade[stage]);
        }else mp_ui_index_mask(window,left,top,size,mp_style_icon((enum mp_style_glyph)(MP_ICON_WIFI_0+level),48),48,5,255);
        return;
    }
    if (theme->status.icon_height >= 30)
        mp_pixelarticon_status_draw(window, 0, theme->status.icon_height,
                                    theme->status.icon_height - 6, indicator->native_frames[indicator->frame]);
    else
        mp_ui_index_sprite(window, 0, 0, indicator->wifi.frames[indicator->frame],
            MP_WIFI_ICON_WIDTH, MP_WIFI_ICON_HEIGHT, MP_WIFI_ICON_WIDTH);
}

const struct mp_status_indicator_ops mp_wifi_indicator_ops = {measure, tick, paint};
