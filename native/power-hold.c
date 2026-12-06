// SPDX-License-Identifier: GPL-2.0-only
#include "power-hold.h"
#include "display.h"
#include "battery.h"
#include "sdk/ui/charging-screen.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/reboot.h>
#include <time.h>
#include <unistd.h>

#define PMIC "/sys/bus/i2c/devices/0-0020"
#define BATTERY "/sys/class/power_supply/rk817-battery"
#define CHARGER "/sys/class/power_supply/rk817-charger"

int mp_power_hold_needed(void)
{
    /* No i2c device at all means a different kernel or DT: never hold on that. */
    if (access(PMIC, F_OK)) return 0;
    return access(PMIC "/driver", F_OK) != 0;
}

static int read_number(const char *path)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    char text[32];
    ssize_t size = read(fd, text, sizeof text - 1);
    close(fd);
    if (size <= 0) return -1;
    text[size] = 0;
    char *end;
    long value = strtol(text, &end, 10);
    return end == text || value < 0 || value > 100000000 ? -1 : (int)value;
}

/* The kernel log reaches pstore, so a hold leaves evidence for the next boot. */
static void note(const char *format, ...) __attribute__((format(printf, 1, 2)));
static void note(const char *format, ...)
{
    char line[256];
    va_list args;
    va_start(args, format);
    int size = vsnprintf(line, sizeof line, format, args);
    va_end(args);
    if (size <= 0) return;
    if (size >= (int)sizeof line) size = sizeof line - 1;
    int fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
    if (fd >= 0) { (void)!write(fd, line, (size_t)size); close(fd); }
    fd = open("/run/minpocket-power-hold.log", O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (fd >= 0) { (void)!write(fd, line, (size_t)size); (void)!write(fd, "\n", 1); close(fd); }
}

static uint64_t now_ms(void)
{
    struct timespec now;
    clock_gettime(CLOCK_BOOTTIME, &now);
    return (uint64_t)now.tv_sec * 1000 + (uint64_t)now.tv_nsec / 1000000;
}

/* A failed rk8xx probe does not retry by itself; ask the driver core again. */
static void rebind_pmic(void)
{
    DIR *drivers = opendir("/sys/bus/i2c/drivers");
    if (!drivers) return;
    struct dirent *entry;
    while ((entry = readdir(drivers))) {
        if (strncmp(entry->d_name, "rk8", 3)) continue;
        char path[300];
        snprintf(path, sizeof path, "/sys/bus/i2c/drivers/%s/bind", entry->d_name);
        int fd = open(path, O_WRONLY | O_CLOEXEC);
        if (fd < 0) continue;
        int result = (int)write(fd, "0-0020", 6);
        note("minpocket-power-hold: bind %s: %s", entry->d_name, result == 6 ? "ok" : strerror(errno));
        close(fd);
    }
    closedir(drivers);
}

static int voltage_uv = -1, level = -1, online = -1;
static int bus_mode;            /* 1: driver bound, bus errors (mp_power_hold_bus) */
static uint64_t bus_quiet_from; /* ms of the last bus error seen */

static void paint_surface(const struct mp_font_surface *surface, uint64_t elapsed_ms, unsigned next_check_s)
{
    char status[96], detail[96];
    int bound = bus_mode || !mp_power_hold_needed();
    if (bound && voltage_uv > 0)
        snprintf(status, sizeof status, "%d.%02d V - %s - next check in %u s", voltage_uv / 1000000,
                 voltage_uv / 10000 % 100, online == 1 ? "charging" : "not charging", next_check_s);
    else
        snprintf(status, sizeof status, "Next check in %u s", next_check_s);
    if (bus_mode)
        snprintf(detail, sizeof detail, "Power chip: errors - quiet for %llu s of %u",
                 (unsigned long long)((elapsed_ms > bus_quiet_from ? elapsed_ms - bus_quiet_from : 0) / 1000),
                 MP_POWER_HOLD_QUIET_MS / 1000);
    else if (bound)
        snprintf(detail, sizeof detail, "Power chip: responding - starts at %d.%02d V",
                 MP_POWER_HOLD_START_UV / 1000000, MP_POWER_HOLD_START_UV / 10000 % 100);
    else
        snprintf(detail, sizeof detail, "Power chip: not responding - waiting %llu s",
                 (unsigned long long)(elapsed_ms / 1000));
    const mp_ui_charging_screen screen = {
        .title = "Battery too low to start", .status = status, .detail = detail,
        .level = bound ? level : -1, .charging = online != 0,
    };
    (void)mp_charging_screen_draw(&screen, surface, NULL, elapsed_ms);
}

void mp_power_hold_paint(struct mp1_frame *frame, uint64_t elapsed_ms, unsigned next_check_s)
{
    const struct mp_font_surface surface = {
        .pixels = (uint32_t *)((char *)frame->pixels + (MP1_WIDTH - 1) * frame->pitch),
        .width = MP1_WIDTH, .height = MP1_HEIGHT,
        .x_stride = -(ptrdiff_t)(frame->pitch / sizeof(uint32_t)), .y_stride = 1
    };
    paint_surface(&surface, elapsed_ms, next_check_s);
}

void mp_power_hold_run(struct mp1_display *display)
{
    uint64_t start = now_ms(), next_check = start + MP_POWER_HOLD_CHECK_MS;
    note("minpocket-power-hold: power chip driver not bound; holding the boot");
    for (;;) {
        uint64_t now = now_ms();
        if (now >= next_check) {
            if (mp_power_hold_needed()) rebind_pmic();
            int bound = !mp_power_hold_needed();
            voltage_uv = read_number(BATTERY "/voltage_avg");
            level = read_number(BATTERY "/capacity");
            online = read_number(CHARGER "/online");
            note("minpocket-power-hold: check: bound=%d uv=%d level=%d online=%d", bound, voltage_uv, level, online);
            /* Without the charger the voltage cannot recover here; the normal boot's low-battery shutdown takes over. */
            if (bound && (voltage_uv >= MP_POWER_HOLD_START_UV || online == 0)) {
                /* Everything that probed without the power chip is suspect: start again cleanly. */
                note("minpocket-power-hold: power chip back, restarting");
                sync();
                reboot(RB_AUTOBOOT);
            }
            next_check = now + MP_POWER_HOLD_CHECK_MS;
        }
        struct mp1_frame *back = mp1_display_back_buffer(display);
        if (back) {
            mp_power_hold_paint(back, now - start, (unsigned)((next_check - now + 999) / 1000));
            (void)mp1_display_flip(display);
        }
        /* About four frames a second; finish each flip before the next. */
        uint64_t frame_end = now + 250;
        while ((now = now_ms()) < frame_end) {
            unsigned wait = mp1_display_flip_wait(display);
            if (wait > frame_end - now) wait = (unsigned)(frame_end - now);
            struct pollfd refresh = {display->fd, POLLIN, 0};
            if (poll(&refresh, 1, (int)wait) > 0 && (refresh.revents & POLLIN)) mp1_display_dispatch(display);
            else (void)mp1_display_service_flip(display);
        }
    }
}

static void wait_frame(struct mp1_display *display, uint64_t now)
{
    uint64_t frame_end = now + 250;
    while ((now = now_ms()) < frame_end) {
        unsigned wait = mp1_display_flip_wait(display);
        if (wait > frame_end - now) wait = (unsigned)(frame_end - now);
        struct pollfd refresh = {display->fd, POLLIN, 0};
        if (poll(&refresh, 1, (int)wait) > 0 && (refresh.revents & POLLIN)) mp1_display_dispatch(display);
        else (void)mp1_display_service_flip(display);
    }
}

void mp_power_hold_bus(struct mp1_display *display, int battery_fd, void (*finish)(int power_off))
{
    uint64_t start = now_ms(), next_check = start + MP_POWER_HOLD_CHECK_MS;
    unsigned errors = 0;
    int primed = 0;
    bus_mode = 1;
    bus_quiet_from = 0;
    note("minpocket-power-hold: power bus errors during boot; holding");
    for (;;) {
        uint64_t now = now_ms();
        struct mp_battery_sample sample;
        while (battery_fd >= 0 && read(battery_fd, &sample, sizeof sample) == sizeof sample) {
            voltage_uv = sample.voltage_uv;
            level = sample.reading.level;
            online = sample.online;
            if (primed && sample.bus_errors != errors) bus_quiet_from = now - start;
            errors = sample.bus_errors;
            primed = 1;
        }
        if (now >= next_check) {
            uint64_t quiet = now - start - bus_quiet_from;
            note("minpocket-power-hold: check: errors=%u quiet_ms=%llu uv=%d level=%d online=%d", errors,
                 (unsigned long long)quiet, voltage_uv, level, online);
            if (online == 0) {
                note("minpocket-power-hold: no charger, powering off");
                finish(1);
            } else if (quiet >= MP_POWER_HOLD_QUIET_MS && voltage_uv >= MP_POWER_HOLD_START_UV) {
                note("minpocket-power-hold: bus quiet, restarting");
                finish(0);
            }
            next_check = now + MP_POWER_HOLD_CHECK_MS;
        }
        struct mp1_frame *back = mp1_display_back_buffer(display);
        if (back) {
            mp_power_hold_paint(back, now - start, (unsigned)((next_check - now + 999) / 1000));
            (void)mp1_display_flip(display);
        }
        wait_frame(display, now);
    }
}
