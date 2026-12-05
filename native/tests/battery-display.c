// SPDX-License-Identifier: GPL-2.0-only
/* Runs only under the existing display guardian. Uses the production drawing
 * functions, with visibly labeled fixture levels. Never starts PID 1 services. */
#define main mp1_launcher_main
#include "../launcher.c"
#undef main
#include <stdlib.h>

static void snapshot(const struct mp1_frame *frame, const char *path)
{
    FILE *file = fopen(path, "wb");
    if (!file) {
        perror("snapshot");
        exit(1);
    }
    for (unsigned y = 0; y < MP1_HEIGHT; ++y) {
        for (unsigned x = 0; x < MP1_WIDTH; ++x) {
            const uint32_t *row = (const uint32_t *)((const char *)frame->pixels +
                                   (MP1_WIDTH - 1 - x) * frame->pitch);
            uint32_t color = row[y];
            uint8_t rgba[] = {(uint8_t)(color >> 16), (uint8_t)(color >> 8), (uint8_t)color, 255};
            if (fwrite(rgba, 1, 4, file) != 4)
                exit(1);
        }
    }
    if (fclose(file))
        exit(1);
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fputs("Usage: battery-display SNAPSHOT_RGBA\n", stderr);
        return 2;
    }
    struct mp1_display display;
    if (mp1_display_open(&display)) {
        fputs("Cannot open guarded display\n", stderr);
        return 1;
    }
    static struct mp_status_bar status_bar;
    if (mp_status_bar_init(&status_bar, &mp_theme_default, MP1_WIDTH, MP1_HEIGHT)) return 1;
    static struct mp_battery_indicator battery_indicator;
    mp_battery_indicator_init(&battery_indicator);
    struct mp_status_indicator indicator = {"battery", &mp_battery_indicator_ops, &battery_indicator};
    if (mp_status_bar_register(&status_bar, &indicator, 0, 0)) return 1;
    mp_battery_indicator_update(&battery_indicator, (struct mp_battery_reading){70, MP_BATTERY_CHARGING}, 0);
    draw(&display.front, &display, HOME, 0, 0, "");
    text(&display.front, 62, 220, 3, "BATTERY COMPONENT TEST", 0xc0caf5);
    mp_status_bar_tick(&status_bar, 1360, 1);
    struct mp_font_surface front_surface = {
        .pixels = (uint32_t *)((char *)display.front.pixels + (MP1_WIDTH - 1) * display.front.pitch),
        .width = MP1_WIDTH, .height = MP1_HEIGHT,
        .x_stride = -(ptrdiff_t)(display.front.pitch / sizeof(uint32_t)), .y_stride = 1
    };
    struct mp_status_bar_cache front_cache = {0};
    mp_status_bar_paint(&status_bar, &front_surface, &front_cache);
    snapshot(&display.front, argv[1]);
    if (mp1_display_show(&display) || mp1_display_confirm_first(&display))
        return 1;
    uint32_t initialized = 0;
    struct mp_status_bar_cache back_cache = {0};
    uint64_t start = mp1_boot_ns() / 1000000, submitted = UINT64_MAX;
    unsigned stage = 0, flips[3] = {0}, unexpected_pixels = 0;
    uint64_t max_draw_ns = 0;
    uint32_t *reference = malloc(display.front.size);
    if (!reference)
        return 1;
    memcpy(reference, display.front.pixels, display.front.size);
    for (;;) {
        uint64_t elapsed = mp1_boot_ns() / 1000000 - start;
        if (elapsed >= 8000 && !display.flip_pending)
            break;
        unsigned next_stage = elapsed < 4000 ? 0 : elapsed < 6000 ? 1 : 2;
        if (next_stage != stage) {
            stage = next_stage;
            mp_battery_indicator_update(&battery_indicator, (struct mp_battery_reading){stage == 1 ? 100 : 33,
                              stage == 1 ? MP_BATTERY_FULL : MP_BATTERY_DISCHARGING}, elapsed);
        }
        mp_status_bar_tick(&status_bar, elapsed, 1);
        uint64_t stamp = status_bar.generation;
        if (stamp != submitted) {
            struct mp1_frame *back = mp1_display_back_buffer(&display);
            if (back) {
                if (!initialized) {
                    draw(back, &display, HOME, 0, 0, "");
                    text(back, 62, 220, 3, "BATTERY COMPONENT TEST", 0xc0caf5);
                    initialized = back->fb;
                }
                uint64_t before = mp1_boot_ns();
                struct mp_font_surface back_surface = {
                    .pixels = (uint32_t *)((char *)back->pixels + (MP1_WIDTH - 1) * back->pitch),
                    .width = MP1_WIDTH, .height = MP1_HEIGHT,
                    .x_stride = -(ptrdiff_t)(back->pitch / sizeof(uint32_t)), .y_stride = 1
                };
                mp_status_bar_paint(&status_bar, &back_surface,
                    back->fb == display.front.fb ? &front_cache : &back_cache);
                uint64_t draw_ns = mp1_boot_ns() - before;
                if (draw_ns > max_draw_ns)
                    max_draw_ns = draw_ns;
                for (unsigned x = 0; x < MP1_WIDTH; ++x) {
                    const uint32_t *actual = (const uint32_t *)((const char *)back->pixels +
                                             (MP1_WIDTH - 1 - x) * back->pitch);
                    const uint32_t *expected = (const uint32_t *)((const char *)reference +
                                               (MP1_WIDTH - 1 - x) * display.front.pitch);
                    for (unsigned y = 0; y < MP1_HEIGHT; ++y)
                        if ((x < (unsigned)status_bar.bounds.x ||
                             x >= (unsigned)status_bar.bounds.x + status_bar.bounds.width ||
                             y < (unsigned)status_bar.bounds.y ||
                             y >= (unsigned)status_bar.bounds.y + status_bar.bounds.height) && actual[y] != expected[y])
                            ++unexpected_pixels;
                }
                if (mp1_display_flip(&display))
                    return 1;
                submitted = stamp;
                flips[stage]++;
            }
        }
        unsigned timeout = mp_status_bar_wait_ms(&status_bar, elapsed);
        if (timeout > 100)
            timeout = 100;
        struct pollfd fd = {.fd = display.fd, .events = POLLIN};
        if (poll(&fd, 1, (int)timeout) > 0 && fd.revents & POLLIN)
            mp1_display_dispatch(&display);
    }
    free(reference);
    printf("charging_flips=%u full_flips=%u discharging_flips=%u outside_region_pixel_errors=%u max_battery_draw_us=%llu\n",
           flips[0], flips[1], flips[2], unexpected_pixels, (unsigned long long)(max_draw_ns / 1000));
    return unexpected_pixels || flips[1] != 1 || flips[2] != 1 || flips[0] < 5;
}
