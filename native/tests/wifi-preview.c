// SPDX-License-Identifier: GPL-2.0-only
#include "wifi-preview.h"
#include "battery.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    for (unsigned style = 0; style < MP_WIFI_STYLES; ++style) {
        for (unsigned state = 0; state < MP_WIFI_STATES; ++state) {
            struct mp_wifi_preview_frame first, frame;
            mp_wifi_preview_frame(style, state, 0, &first);
            assert(first.width == 31u);
            unsigned changed = 0;
            for (unsigned t = 0; t <= 8000; t += 17) {
                mp_wifi_preview_frame(style, state, t, &frame);
                assert(frame.width == first.width);
                for (unsigned i = 0; i < MP_WIFI_MAX_PIXELS; ++i) {
                    assert(frame.pixels[i] < MP_BATTERY_PALETTE_SIZE);
                    if (i >= frame.width * MP_WIFI_HEIGHT) assert(!frame.pixels[i]);
                }
                if (memcmp(&first, &frame, sizeof frame)) ++changed;
            }
            assert((changed != 0) == (state >= MP_WIFI_JOIN));
            if (state >= MP_WIFI_JOIN) {
                unsigned period = state == MP_WIFI_JOIN ? 2000 : state == MP_WIFI_DATA ? 3000 : 4000;
                mp_wifi_preview_frame(style, state, period, &frame);
                assert(!memcmp(&frame, &first, sizeof frame));
            }
        }
        struct mp_wifi_preview_frame full, hidden;
        mp_wifi_preview_frame(style, MP_WIFI_FULL, 0, &full);
        unsigned top = 20, bottom = 0;
        for (unsigned i = 0; i < full.width * MP_WIFI_HEIGHT; ++i)
            if (full.pixels[i] >= 4) {
                if (i / full.width < top) top = i / full.width;
                if (i / full.width > bottom) bottom = i / full.width;
            }
        assert(top == 0 && bottom == 17);
        mp_wifi_preview_frame(style, MP_WIFI_REVEAL, 1000, &hidden);
        assert(!memcmp(&full, &hidden, sizeof full));
        mp_wifi_preview_frame(style, MP_WIFI_REVEAL, 3500, &hidden);
        for (unsigned i = 0; i < MP_WIFI_MAX_PIXELS; ++i) assert(!hidden.pixels[i]);
    }
    puts("Wi-Fi preview: 18 state/style cases, proportional widths, 20px bounds, static states, animation loops and reveal checks passed.");
    return 0;
}
