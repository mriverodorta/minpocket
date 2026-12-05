// SPDX-License-Identifier: GPL-2.0-only
#ifndef MINPOCKET_BOOT_PROFILE_H
#define MINPOCKET_BOOT_PROFILE_H

#include <stdint.h>
#include <time.h>

/* Runtime state of the system services (native/services.c), the network service and the launcher updater. */
#define MP_SYSTEM_RUN "/run/minpocket-system"

static inline uint64_t mp1_boot_ns(void)
{
    struct timespec value;
    clock_gettime(CLOCK_BOOTTIME, &value);
    return (uint64_t)value.tv_sec * 1000000000 + value.tv_nsec;
}

struct mp1_boot_profile {
    uint64_t entry, devtmpfs, home_start, home_ready, drm_start, drm_ready, draw_start, drawn, modeset, interfaces, refresh, boost_released, second_refresh;
    uint64_t first_counter, second_counter, frequency;
    uint32_t first_sequence, second_sequence;
    unsigned drm_attempts, modeset_attempts;
};

struct mp1_display_profile {
    uint64_t open, master, discovery, allocation, framebuffer, map_ioctl, mmap;
};

void mp1_launcher_report(const struct mp1_boot_profile *, const struct mp1_display_profile *);
void mp1_counter_sample(uint64_t *, uint64_t *);
/* Writes the boot timing reports from a short-lived child. The system services start from PID 1. */
void mp1_boot_reports(const struct mp1_boot_profile *, const struct mp1_display_profile *);
void mp1_dev_usb_visible(const char *, unsigned long long, unsigned long long);

#endif
