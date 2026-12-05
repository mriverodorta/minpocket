// SPDX-License-Identifier: GPL-2.0-only
#ifndef MINPOCKET_WIFI_PREVIEW_H
#define MINPOCKET_WIFI_PREVIEW_H
#include <stdint.h>

enum { MP_WIFI_HEIGHT = 20, MP_WIFI_MAX_WIDTH = 31,
       MP_WIFI_MAX_PIXELS = MP_WIFI_HEIGHT * MP_WIFI_MAX_WIDTH, MP_WIFI_STYLES = 2 };
enum mp_wifi_preview_state {
    MP_WIFI_OFF, MP_WIFI_LOST, MP_WIFI_ONE, MP_WIFI_TWO, MP_WIFI_THREE,
    MP_WIFI_FULL, MP_WIFI_JOIN, MP_WIFI_DATA, MP_WIFI_REVEAL, MP_WIFI_STATES
};
struct mp_wifi_preview_frame {
    unsigned width;
    uint8_t pixels[MP_WIFI_MAX_PIXELS];
};
/* Explicit synthetic preview. No network queries or radio-control operations. */
void mp_wifi_preview_frame(unsigned style, enum mp_wifi_preview_state state,
                           uint64_t now_ms, struct mp_wifi_preview_frame *out);
#endif
