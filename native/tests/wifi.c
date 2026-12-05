// SPDX-License-Identifier: GPL-2.0-only
#include "wifi.h"
#include "wifi-preview.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    assert(mp_wifi_network_state(MP_WIFI_CONNECTED,1,1,0)==MP_WIFI_CONNECTING);
    assert(mp_wifi_network_state(MP_WIFI_CONNECTED,1,1,1)==MP_WIFI_CONNECTED);
    assert(mp_wifi_network_state(MP_WIFI_UNKNOWN,1,1,1)==MP_WIFI_CONNECTING);
    assert(mp_wifi_network_state(MP_WIFI_UNKNOWN,0,0,0)==MP_WIFI_DISCONNECTED);
    assert(mp_wifi_network_state(MP_WIFI_OFFLINE,0,1,1)==MP_WIFI_OFFLINE);
    assert(mp_wifi_parse_status("ssid=ignored\nwpa_state=COMPLETED\n") == MP_WIFI_CONNECTED);
    assert(mp_wifi_parse_status("wpa_state=SCANNING\n") == MP_WIFI_CONNECTING);
    assert(mp_wifi_parse_status("wpa_state=4WAY_HANDSHAKE\r\n") == MP_WIFI_CONNECTING);
    assert(mp_wifi_parse_status("wpa_state=DISCONNECTED\n") == MP_WIFI_DISCONNECTED);
    assert(mp_wifi_parse_status("wpa_state=INTERFACE_DISABLED\n") == MP_WIFI_OFFLINE);
    assert(mp_wifi_parse_status("wpa_state=COMPLETED_EXTRA\n") == MP_WIFI_UNKNOWN);
    assert(mp_wifi_parse_status("FAIL\n") == MP_WIFI_UNKNOWN);
    assert(mp_wifi_parse_signal("RSSI=-42\nLINKSPEED=72\n") == -42);
    assert(mp_wifi_parse_signal("AVG_RSSI=-42\n") == MP_WIFI_NO_SIGNAL);
    assert(mp_wifi_parse_signal("RSSI=0\n") == MP_WIFI_NO_SIGNAL);
    assert(mp_wifi_parse_signal("RSSI=-99999999999999999999999999999999999\n") == MP_WIFI_NO_SIGNAL);
    assert(mp_wifi_parse_signal("RSSI=-42junk\n") == MP_WIFI_NO_SIGNAL);
    assert(mp_wifi_parse_signal("FAIL\n") == MP_WIFI_NO_SIGNAL);

    static struct mp_wifi wifi;
    mp_wifi_init(&wifi);
    assert(mp_wifi_wait_ms(&wifi, 0, 1) == UINT_MAX);
    struct mp_wifi_reading reading = {.state = MP_WIFI_CONNECTING, .signal_dbm = MP_WIFI_NO_SIGNAL};
    mp_wifi_update(&wifi, reading, 100);
    for (unsigned t = 100; t <= 900; ++t) {
        struct mp_wifi_visual visual = mp_wifi_visual(&wifi, t, 1);
        assert(visual.frame >= 1 && visual.frame <= MP_WIFI_JOIN_FRAMES);
    }
    assert(mp_wifi_visual(&wifi, 900, 0).frame == 0);
    assert(mp_wifi_wait_ms(&wifi, 900, 0) == UINT_MAX);

    reading = (struct mp_wifi_reading){.state = MP_WIFI_CONNECTED, .signal_dbm = -42};
    mp_wifi_update(&wifi, reading, 1000);
    assert(wifi.level == 3);
    assert(mp_wifi_visual(&wifi, 1000, 1).frame == 0);
    assert(mp_wifi_wait_ms(&wifi, 1000, 1) == UINT_MAX);
    struct mp_wifi_preview_frame approved;
    mp_wifi_preview_frame(0, MP_WIFI_FULL, 0, &approved);
    assert(!memcmp(wifi.frames[0], approved.pixels, MP_WIFI_ICON_PIXELS));
    for (unsigned i = 0; i < MP_WIFI_JOIN_FRAMES; ++i) {
        mp_wifi_preview_frame(0, MP_WIFI_JOIN, i * 100, &approved);
        assert(!memcmp(wifi.frames[1 + i], approved.pixels, MP_WIFI_ICON_PIXELS));
    }
    unsigned revision = wifi.revision;
    reading.signal_dbm = -56;
    mp_wifi_update(&wifi, reading, 1100);
    assert(wifi.level == 3 && wifi.revision == revision);
    reading.signal_dbm = -59;
    mp_wifi_update(&wifi, reading, 1200);
    assert(wifi.level == 2 && wifi.revision != revision);
    mp_wifi_preview_frame(0, MP_WIFI_TWO, 0, &approved);
    assert(!memcmp(wifi.frames[0], approved.pixels, MP_WIFI_ICON_PIXELS));
    reading.signal_dbm = -74;
    mp_wifi_update(&wifi, reading, 1300);
    assert(wifi.level == 1);
    mp_wifi_preview_frame(0, MP_WIFI_ONE, 0, &approved);
    assert(!memcmp(wifi.frames[0], approved.pixels, MP_WIFI_ICON_PIXELS));

    /* Connected output stays static across repeated samples and all old sweep
     * phases. Connection-state changes never replay slot exit/entry motion. */
    uint64_t connected_stamp = mp_wifi_visual(&wifi, 2000, 1).stamp;
    for (unsigned t = 2000; t < 6900; t += 17) {
        mp_wifi_update(&wifi, reading, t);
        struct mp_wifi_visual visual = mp_wifi_visual(&wifi, t, 1);
        assert(visual.frame == 0);
        assert(visual.stamp == connected_stamp);
        assert(mp_wifi_wait_ms(&wifi, t, 1) == UINT_MAX);
        }
    reading.signal_dbm = MP_WIFI_NO_SIGNAL;
    mp_wifi_update(&wifi, reading, 7000);
    assert(!wifi.level);
    for (unsigned i = 0; i < MP_WIFI_ICON_PIXELS; ++i) assert(wifi.frames[0][i] < 4);

    for (unsigned i = 0; i < MP_WIFI_CACHE_FRAMES; ++i)
        for (unsigned j = 0; j < MP_WIFI_ICON_PIXELS; ++j) assert(wifi.frames[i][j] < 13);
    puts("Wi-Fi: parsing, signal levels, approved joining art, static connected output, cache reuse and direct association changes passed.");
    return 0;
}
