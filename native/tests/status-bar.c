// SPDX-License-Identifier: GPL-2.0-only
#include "status-bar.h"
#include "status-theme.h"
#include "indicators/battery.h"
#include "indicators/wifi.h"
#include "status-bar-cases.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

static struct mp_theme test_theme;

enum { WIDTH = 960, HEIGHT = 720 };
static uint32_t storage[3][WIDTH * HEIGHT];
static struct mp_status_bar bar;
static struct mp_battery_indicator battery;
static struct mp_wifi_indicator wifi;
static int reference_layout;
static void setup(void) {
    mp_status_bar_dispose(&bar);
    struct mp_theme theme = test_theme;
    if (reference_layout) {
        /* Keep the archived appearance/animation hashes at their original
         * placement. Test the newly approved default geometry separately. */
        theme.status.box.border = (struct mp_ui_edges){0};
        theme.status.box.frame = (struct mp_pixel_frame){0};
        theme.status.box.background = theme.colors.surface;
        theme.status.layout.padding = (struct mp_ui_edges){4, 0, 4, 2};
        theme.status.layout.margin = (struct mp_ui_edges){84, 40, 0, 0};
    }
    assert(!mp_status_bar_init(&bar, &theme, WIDTH, HEIGHT));
    mp_battery_indicator_init(&battery);
    mp_wifi_indicator_init(&wifi);
    struct mp_status_indicator a = {"battery", &mp_battery_indicator_ops, &battery};
    struct mp_status_indicator b = {"wifi", &mp_wifi_indicator_ops, &wifi};
    assert(!mp_status_bar_register(&bar, &a, 0, 0));
    assert(!mp_status_bar_register(&bar, &b, 1, 0));
}
static unsigned battery_extent(void) { return bar.items[0].extent; }
static unsigned wifi_extent(void) { return bar.items[1].extent; }
static struct mp_ui_rect child_box(const char *id) {
    struct mp_ui_rect box; assert(!mp_status_bar_item_layout(&bar, id, &box)); return box;
}
static unsigned percentage_visible(void) { unsigned n=battery_extent(); return n<battery.percentage_width?n:battery.percentage_width; }
static unsigned battery_visible(void) { unsigned n=battery_extent(), before=battery.percentage_width+bar.theme.status.text_gap; return n>before?n-before:0; }


static struct mp_font_surface surface(unsigned i)
{
    return (struct mp_font_surface){.pixels = storage[i], .width = WIDTH, .height = HEIGHT,
        .x_stride = 1, .y_stride = WIDTH};
}

static struct mp_wifi_reading wifi_case(unsigned state)
{
    static const struct mp_wifi_reading cases[] = {
        {MP_WIFI_UNKNOWN, MP_WIFI_NO_SIGNAL}, {MP_WIFI_OFFLINE, MP_WIFI_NO_SIGNAL},
        {MP_WIFI_DISCONNECTED, MP_WIFI_NO_SIGNAL}, {MP_WIFI_CONNECTING, MP_WIFI_NO_SIGNAL},
        {MP_WIFI_CONNECTED, -42}, {MP_WIFI_CONNECTED, -62}, {MP_WIFI_CONNECTED, -85}
    };
    return cases[state];
}

static void golden_frame(void)
{
    struct mp_font_surface canvas = surface(0);
    mp_ui_fill(&canvas, (struct mp_ui_rect){0, 0, WIDTH, HEIGHT}, test_theme.colors.surface);
    struct mp_status_bar_cache cache = {0};
    assert(mp_status_bar_paint(&bar, &canvas, &cache));
    mp_status_bar_cache_dispose(&cache);
    for (unsigned y = 84; y < 112; ++y)
        for (unsigned x = 765; x < 920; ++x) {
            uint32_t c = storage[0][y * WIDTH + x];
            unsigned char rgba[] = {c >> 16, c >> 8, c, 255};
            assert(fwrite(rgba, 1, 4, stdout) == 4);
        }
}

static void goldens(void)
{
    reference_layout = 1;
    for (unsigned l = 0; l < sizeof status_levels / sizeof status_levels[0]; ++l)
        for (unsigned charging = 0; charging < 2; ++charging)
            for (unsigned state = 0; state < 7; ++state)
                for (unsigned t = 0; t < sizeof status_times / sizeof status_times[0]; ++t) {
                    setup();
                    mp_battery_indicator_update(&battery, (struct mp_battery_reading){status_levels[l],
                        charging ? MP_BATTERY_CHARGING : MP_BATTERY_DISCHARGING}, 0);
                    mp_wifi_indicator_update(&wifi, wifi_case(state), 0);
                    mp_status_bar_tick(&bar, 18000 + status_times[t], 1);
                    golden_frame();
                }
    for (unsigned leaving = 0; leaving < 2; ++leaving)
        for (unsigned i = 0; i < sizeof status_motion_times / sizeof status_motion_times[0]; ++i) {
            setup();
            mp_battery_indicator_update(&battery, (struct mp_battery_reading){75, MP_BATTERY_CHARGING}, 0);
            /* Compare the established battery artwork while exercising only
             * the archived Wi-Fi transition. Battery readiness has its own tests. */
            mp_status_bar_tick(&bar, 0, 0);
            mp_wifi_indicator_update(&wifi, wifi_case(4), 0);
            unsigned base = 0;
            if (leaving) {
                mp_status_bar_tick(&bar, 1000, 1);
                mp_wifi_indicator_update(&wifi, wifi_case(0), 1000);
                base = 1000;
            }
            mp_status_bar_tick(&bar, base + status_motion_times[i], 1);
            golden_frame();
        }
}

static void primitives(void)
{
    struct mp_ui_clock clock;
    mp_ui_clock_begin(&clock, 1000, 1);
    assert(mp_ui_clock_wait(&clock, 1000) == UINT_MAX);
    mp_ui_clock_request(&clock, 100);
    mp_ui_clock_request(&clock, 20);
    mp_ui_clock_request(&clock, UINT_MAX);
    assert(mp_ui_clock_wait(&clock, 1007) == 13);
    assert(mp_ui_clock_wait(&clock, 1030) == 0);
    struct mp_ui_motion motion = {0};
    mp_ui_motion_to(&motion, 43, 800, &clock);
    int previous = 0;
    for (unsigned t = 1000; t <= 1800; ++t) {
        clock.now_ms = t;
        int value = mp_ui_motion_value(&motion, &clock);
        assert(value >= previous && value <= 43);
        previous = value;
    }
    assert(previous == 43);
    clock.now_ms = 1300;
    int before = mp_ui_motion_value(&motion, &clock);
    mp_ui_motion_to(&motion, 0, 800, &clock);
    assert(mp_ui_motion_value(&motion, &clock) == before);
    clock.animate = 0;
    assert(mp_ui_motion_value(&motion, &clock) == 0);
    struct mp_ui_row_item items[] = {{17, 18, 0}, {40, 20, 12}, {31, 20, 12}, {9, 16, 8}};
    struct mp_ui_rect boxes[4];
    assert(mp_ui_row_right(items, 4, 920, 88, boxes) == 791);
    assert(boxes[3].x == 911 && boxes[2].x == 872 && boxes[1].x == 820 && boxes[0].x == 791);
    /* Both clipping directions and the MP1's negative-X portrait addressing. */
    uint32_t guarded[18];
    for (unsigned i = 0; i < 18; ++i) guarded[i] = 0x12345678;
    struct mp_font_surface small = {.pixels = guarded + 1, .width = 4, .height = 4, .x_stride = 1, .y_stride = 4};
    mp_ui_fill(&small, (struct mp_ui_rect){-2, -2, 8, 8}, 0xaabbcc);
    assert(guarded[0] == 0x12345678 && guarded[17] == 0x12345678);
    for (unsigned i = 1; i < 17; ++i) assert(guarded[i] == 0xaabbcc);
    uint8_t index_pixels[4] = {1, 1, 1, 1};
    struct mp_ui_index_surface indexed = {index_pixels, 2, 2, 2};
    uint32_t palette[] = {0, 0x112233};
    small = (struct mp_font_surface){.pixels = guarded + 13, .width = 4, .height = 4, .x_stride = -4, .y_stride = 1};
    mp_ui_palette_paint(&small, 3, 3, &indexed, palette, 2, 0);
    assert(guarded[4] == 0x112233);
    assert(guarded[0] == 0x12345678 && guarded[17] == 0x12345678);
}

static void battery_readiness(void)
{
    setup();
    mp_status_bar_tick(&bar, 0, 1);
    assert(!battery.ready && !battery_extent());
    assert(!percentage_visible() && !battery_visible());
    for (unsigned i = 0; i < bar.bounds.width * bar.bounds.height; ++i)
        assert(!bar.pixels[i]);
    uint64_t generation = bar.generation;
    mp_battery_indicator_update(&battery, (struct mp_battery_reading){-1, MP_BATTERY_UNKNOWN}, 1000);
    assert(!mp_status_bar_tick(&bar, 1500, 1));
    assert(bar.generation == generation && mp_status_bar_wait_ms(&bar, 1500) == UINT_MAX);

    struct mp_status_bar_cache caches[2] = {{0}, {0}};
    for (unsigned i = 0; i < 3; ++i)
        for (unsigned p = 0; p < WIDTH * HEIGHT; ++p) storage[i][p] = test_theme.colors.surface;
    mp_battery_indicator_update(&battery, (struct mp_battery_reading){75, MP_BATTERY_CHARGING}, 2000);
    mp_status_bar_tick(&bar, 2000, 1);
    assert(battery.ready && !battery_extent());
    unsigned previous = 0;
    for (unsigned t = 2000; t <= 5500; t += 10) {
        if (t == 2300) mp_wifi_indicator_update(&wifi, wifi_case(4), t);
        if (t == 4000) mp_battery_indicator_update(&battery, (struct mp_battery_reading){-1, MP_BATTERY_UNKNOWN}, t);
        if (t == 4500) {
            unsigned before = battery_extent();
            mp_status_bar_tick(&bar, t, 1);
            before = battery_extent();
            mp_battery_indicator_update(&battery, (struct mp_battery_reading){75, MP_BATTERY_CHARGING}, t);
            mp_status_bar_tick(&bar, t, 1);
            assert(battery_extent() == before);
        }
        mp_status_bar_tick(&bar, t, 1);
        assert(battery_extent() <= 95);
        if (t <= 2800) assert(battery_extent() >= previous);
        if (t >= 4000 && t < 4500) {
            assert(!battery.ready && battery.sample.level == -1);
            assert(battery.battery.reading.state == MP_BATTERY_UNKNOWN);
            assert(battery.battery.reading.level == 75); /* Last valid exit artwork. */
            assert(battery_extent() <= previous);
        }
        previous = battery_extent();
        unsigned back = (t / 10) % 2;
        struct mp_font_surface canvas = surface(back), reference = surface(2);
        mp_status_bar_paint(&bar, &canvas, &caches[back]);
        struct mp_status_bar_cache full = {0};
        mp_ui_fill(&reference, (struct mp_ui_rect){0, 0, WIDTH, HEIGHT}, test_theme.colors.surface);
        mp_status_bar_paint(&bar, &reference, &full);
        mp_status_bar_cache_dispose(&full);
        assert(!memcmp(storage[back], storage[2], sizeof storage[back]));
    }
    assert(battery_extent() == 95 && battery_visible() == 40);
    assert(percentage_visible() == 43 && child_box("wifi").x == 924);
    mp_battery_indicator_update(&battery, (struct mp_battery_reading){-1, MP_BATTERY_UNKNOWN}, 6000);
    mp_status_bar_tick(&bar, 6800, 1);
    assert(!battery_extent() && !percentage_visible() && !battery_visible());
    assert(child_box("wifi").x == 924 && child_box("wifi").width == 31);
    /* A measured zero is available data. It must show an honest 0%/empty icon. */
    mp_battery_indicator_update(&battery, (struct mp_battery_reading){0, MP_BATTERY_DISCHARGING}, 7000);
    mp_status_bar_tick(&bar, 7000, 0);
    assert(battery.ready && battery_extent() == 80 && battery_visible() == 40);
    assert(battery.percentage_width == 28);
    for (unsigned i=0;i<2;++i) mp_status_bar_cache_dispose(&caches[i]);
}

int main(int argc, char **argv)
{
    test_theme = mp_test_legacy_status_theme();

    if (argc == 2 && !strcmp(argv[1], "--golden")) { goldens(); mp_status_bar_dispose(&bar); return 0; }
    primitives();
    battery_readiness();
    setup();
    assert(!memcmp(bar.theme.icon_palette, mp_battery_palette, sizeof bar.theme.icon_palette));
    mp_battery_indicator_update(&battery, (struct mp_battery_reading){100, MP_BATTERY_DISCHARGING}, 0);
    mp_wifi_indicator_update(&wifi, wifi_case(3), 100);
    unsigned previous = 0;
    for (unsigned t = 100; t <= 900; ++t) {
        mp_status_bar_tick(&bar, t, 1);
        assert(wifi_extent() >= previous && wifi_extent() <= 43);
        previous = wifi_extent();
    }
    assert(previous == 43);
    assert(bar.bounds.x == 789 && bar.bounds.y == 0 && bar.bounds.width == 171 && bar.bounds.height == 38);
    assert(child_box("wifi").y == 5 && child_box("wifi").x + (int)child_box("wifi").width == WIDTH - 5);
    assert((child_box("battery").x + (int)battery.percentage_width + (int)bar.theme.status.text_gap) == 872 && child_box("wifi").x == 924);
    assert(child_box("battery").x + (int)percentage_visible() + 12 == (child_box("battery").x + (int)battery.percentage_width + (int)bar.theme.status.text_gap));
    uint64_t arrival = bar.items[1].visibility.start_ms;
    mp_wifi_indicator_update(&wifi, wifi_case(4), 1000);
    mp_status_bar_tick(&bar, 1000, 1);
    assert(wifi_extent() == 43 && bar.items[1].visibility.start_ms == arrival && wifi.frame == 0);
    uint64_t generation = bar.generation;
    for (unsigned t = 1001; t < 5000; t += 17) {
        assert(!mp_status_bar_tick(&bar, t, 1));
        assert(bar.generation == generation && mp_status_bar_wait_ms(&bar, t) == UINT_MAX);
    }
    unsigned labels = battery.stats.label_builds, battery_builds = battery.stats.battery_builds;
    mp_battery_indicator_update(&battery, (struct mp_battery_reading){100, MP_BATTERY_CHARGING}, 5000);
    mp_status_bar_tick(&bar, 5300, 1);
    assert(battery.stats.label_builds == labels && battery.stats.battery_builds == battery_builds);

    struct mp_status_bar_cache caches[2] = {{0}, {0}};
    for (unsigned i = 0; i < 3; ++i)
        for (unsigned p = 0; p < WIDTH * HEIGHT; ++p) storage[i][p] = test_theme.colors.surface;
    mp_battery_indicator_update(&battery, (struct mp_battery_reading){75, MP_BATTERY_CHARGING}, 5400);
    for (unsigned t = 5400; t < 10500; t += 31) {
        if (t == 6423) mp_wifi_indicator_update(&wifi, wifi_case(0), t);
        if (t == 7446) mp_wifi_indicator_update(&wifi, wifi_case(3), t);
        mp_status_bar_tick(&bar, t, 1);
        unsigned back = (t / 31) % 2;
        struct mp_font_surface canvas = surface(back), reference = surface(2);
        mp_status_bar_paint(&bar, &canvas, &caches[back]);
        struct mp_status_bar_cache full = {0};
        mp_ui_fill(&reference, (struct mp_ui_rect){0, 0, WIDTH, HEIGHT}, test_theme.colors.surface);
        mp_status_bar_paint(&bar, &reference, &full);
        mp_status_bar_cache_dispose(&full);
        assert(!memcmp(storage[back], storage[2], sizeof storage[back]));
        assert(!mp_status_bar_paint(&bar, &canvas, &caches[back]));
    }
    assert(battery.stats.label_builds == labels + 1 && battery.stats.battery_builds == battery_builds + 1);
    /* A slow buffer can miss more generations than the bounded history.
     * Its next paint must recover from the complete current raster. */
    for (unsigned t = 10500; t < 12000; t += 100) {
        mp_status_bar_tick(&bar, t, 1);
        struct mp_font_surface fast = surface(1);
        mp_status_bar_paint(&bar, &fast, &caches[1]);
    }
    struct mp_font_surface slow = surface(0), current = surface(2);
    mp_status_bar_paint(&bar, &slow, &caches[0]);
    mp_ui_fill(&current, (struct mp_ui_rect){0, 0, WIDTH, HEIGHT}, test_theme.colors.surface);
    struct mp_status_bar_cache current_cache = {0};
    mp_status_bar_paint(&bar, &current, &current_cache);
    mp_status_bar_cache_dispose(&current_cache);
    assert(!memcmp(storage[0], storage[2], sizeof storage[0]));
    struct mp_theme variant = test_theme;
    variant.status.layout.margin.right = 20;
    variant.status.layout.margin.top = 44;
    variant.status.text_gap = 8;
    variant.status.layout.gap = 8;
    variant.status.text_height = 16;
    variant.colors.status_text = 0xffcc00;
    variant.icon_palette[5] = 0xff8800;
    assert(!mp_status_bar_set_theme(&bar, &variant));
    mp_status_bar_tick(&bar, 12000, 0);
    assert(mp_status_bar_wait_ms(&bar, 12000) == UINT_MAX);
    struct mp_font_surface canvas = surface(0), reference = surface(2);
    assert(mp_status_bar_paint(&bar, &canvas, &caches[0]));
    mp_ui_fill(&reference, (struct mp_ui_rect){0, 0, WIDTH, HEIGHT}, variant.colors.surface);
    struct mp_status_bar_cache full = {0};
    mp_status_bar_paint(&bar, &reference, &full);
        mp_status_bar_cache_dispose(&full);
    assert(!memcmp(storage[0], storage[2], sizeof storage[0]));
    assert(child_box("wifi").x + (int)child_box("wifi").width == WIDTH - 20 - 5);
    assert(bar.theme.status.text_height == 16 && child_box("battery").height == 20);
    unsigned settled_slot = wifi_extent();
    mp_status_bar_tick(&bar, 12001, 1);
    assert(wifi_extent() == settled_slot); /* Re-enabling motion must not rewind a completed transition. */
    variant.status.icon_height = 40;
    assert(mp_status_bar_set_theme(&bar, &variant) == -1);
    mp_status_bar_dispose(&bar);
    assert(!mp_status_bar_init(&bar, &test_theme, 100, HEIGHT));
    struct mp_status_indicator oversized = {"battery", &mp_battery_indicator_ops, &battery};
    assert(mp_status_bar_register(&bar, &oversized, 0, 0) == MP_STATUS_OVERFLOW);
    for (unsigned i=0;i<2;++i) mp_status_bar_cache_dispose(&caches[i]);
    mp_status_bar_dispose(&bar);
    puts("Status bar: variable layout, shared deadlines, clipping, independent buffers, idle caching, approved motion, reduced motion and theme relocation passed.");
    return 0;
}
