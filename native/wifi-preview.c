// SPDX-License-Identifier: GPL-2.0-only
#include "wifi-preview.h"
#include <string.h>

struct wifi_art {
    unsigned width, bars;
    const uint8_t *pixels, *bands;
};
#include "wifi-preview-art.h"

static unsigned reveal_width(unsigned width, uint64_t now_ms)
{
    unsigned phase = now_ms % 4000;
    if (phase >= 3000) return 0;
    if (phase >= 800 && phase < 2200) return width;
    /* Cubic ease-out for arrival, cubic ease-in for departure. Integer-only. */
    unsigned remaining = phase < 800 ? 800 - phase : phase - 2200;
    uint64_t cube = (uint64_t)remaining * remaining * remaining;
    return width - (unsigned)(((uint64_t)width * cube + 256000000) / 512000000);
}

void mp_wifi_preview_frame(unsigned style, enum mp_wifi_preview_state state,
                           uint64_t now_ms, struct mp_wifi_preview_frame *out)
{
    memset(out, 0, sizeof *out);
    if (style >= MP_WIFI_STYLES || state >= MP_WIFI_STATES) return;
    const struct wifi_art *art = &wifi_artwork[style];
    out->width = art->width;
    unsigned level = state >= MP_WIFI_ONE && state <= MP_WIFI_THREE
        ? (unsigned)(state - MP_WIFI_ONE + 1) : art->bars;
    unsigned joining_phase = now_ms % 2000;
    if (state == MP_WIFI_JOIN) level = joining_phase * (art->bars + 1) / 2000;
    unsigned visible = state == MP_WIFI_REVEAL ? reveal_width(art->width, now_ms) : art->width;
    unsigned offset = art->width - visible;
    static const uint8_t fade[] = {3, 12, 11, 10, 5};
    static const uint8_t sweep[] = {5, 5, 10, 10, 11, 11, 12, 12, 3, 3};
    int sweep_x = (int)((now_ms % 3000) * (art->width + sizeof sweep) / 3000) - (int)sizeof sweep;
    for (unsigned y = 0; y < MP_WIFI_HEIGHT; ++y) {
        for (unsigned x = 0; x < visible; ++x) {
            unsigned at = y * art->width + x;
            uint8_t color = art->pixels[at], band = art->bands[at];
            unsigned requirement = band + 1u;
            if (color >= 3) {
                if (state == MP_WIFI_OFF || state == MP_WIFI_LOST || requirement > level)
                    color = 3;
                else if (state == MP_WIFI_JOIN && requirement == level && band != 255) {
                    unsigned local = joining_phase * (art->bars + 1) % 2000;
                    color = fade[local * 5 / 2000];
                } else if (state == MP_WIFI_DATA) {
                    int shade = (int)x - sweep_x;
                    if (shade >= 0 && shade < (int)sizeof sweep) color = sweep[shade];
                }
            }
            out->pixels[y * art->width + x + offset] = color;
        }
    }
    if (state == MP_WIFI_OFF) {
        /* A visible slash distinguishes switched-off from lost association. */
        for (unsigned y = 0; y < 18; ++y) {
            unsigned x = (17 - y) * (art->width - 2) / 17;
            out->pixels[y * art->width + x] = 6;
            out->pixels[y * art->width + x + 1] = 6;
        }
    }
}
