// SPDX-License-Identifier: GPL-2.0-only
#ifndef MINPOCKET_BATTERY_POLICY_H
#define MINPOCKET_BATTERY_POLICY_H
#include "battery.h"
#include <stdlib.h>
#include <string.h>

enum { MP_BATTERY_WARN = 1, MP_BATTERY_SHUTDOWN = 2 };
/* T131 (2026-12-06): near empty the power bus fails (measured ~3.20 V under load); the gauge then freezes at its last
 * value, so the voltage rule alone can miss the cutoff. Errors stamped before MP_BATTERY_BUS_BOOT_MS belong to the
 * boot hold (power-hold.c), not to this policy. */
#define MP_BATTERY_BUS_BOOT_MS 20000
#define MP_BATTERY_BUS_HITS 3
#define MP_BATTERY_BUS_WINDOW_MS 10000
#define MP_BATTERY_FROZEN_MS 120000
#define MP_BATTERY_FROZEN_BELOW_UV 3600000
struct mp_battery_policy {
    uint64_t low_since_ms, last_sample_ms;
    int warned, low, critical_percent;
    unsigned bus_errors, bus_hits;
    uint64_t bus_hit_ms, frozen_since_ms;
    int frozen_uv, bus_failed, bus_primed;
};

/* One kernel log record ("prio,seq,usec,flags;text") about the power bus failing. Pure, for the monitor and tests. */
static inline int mp_battery_bus_error_record(const char *record, uint64_t *stamp_us)
{
    const char *text = strchr(record, ';');
    if (!text) return 0;
    unsigned long long us = 0;
    const char *field = strchr(record, ',');
    if (field && (field = strchr(field + 1, ','))) us = strtoull(field + 1, NULL, 10);
    if (stamp_us) *stamp_us = us;
    static const char *const devices[] = {"fdd40000.i2c", "0-0020", "0-001c", "rk808", "rk817", "rk8xx",
                                          "regulator voltages", "tcs4525", "fan53555"};
    static const char *const failures[] = {"-6", "-110", "-121", "unexpected irq", "ailed"};
    int device = 0, failure = 0;
    for (unsigned i = 0; i < sizeof devices / sizeof *devices; ++i) device |= strstr(text, devices[i]) != NULL;
    for (unsigned i = 0; i < sizeof failures / sizeof *failures; ++i) failure |= strstr(text, failures[i]) != NULL;
    return device && failure;
}

static inline unsigned mp_battery_policy_update(struct mp_battery_policy *policy,
    const struct mp_battery_sample *sample, uint64_t now, int critical_percent)
{
    critical_percent = mp_battery_critical_percent(critical_percent);
    if (policy->critical_percent != critical_percent) {
        policy->critical_percent = critical_percent;
        policy->warned = 0;
    }
    const struct mp_battery_reading reading = sample->reading;
    /* Bus failure away from the charger: shut down now and keep asking until the launcher has done it. */
    /* The first sample carries every earlier record (a restarted launcher re-reads the log): count only new ones. */
    if (!policy->bus_primed) {
        policy->bus_primed = 1;
        policy->bus_errors = sample->bus_errors;
    } else if (sample->bus_errors != policy->bus_errors) {
        unsigned fresh = sample->bus_errors - policy->bus_errors;
        policy->bus_errors = sample->bus_errors;
        if (sample->at_ms >= MP_BATTERY_BUS_BOOT_MS) {
            if (sample->at_ms - policy->bus_hit_ms > MP_BATTERY_BUS_WINDOW_MS) policy->bus_hits = 0;
            policy->bus_hits += fresh;
            policy->bus_hit_ms = sample->at_ms;
        }
    }
    if (sample->online != 1 && sample->voltage_uv > 0 && sample->voltage_uv < MP_BATTERY_FROZEN_BELOW_UV) {
        if (sample->voltage_uv != policy->frozen_uv) {
            policy->frozen_uv = sample->voltage_uv;
            policy->frozen_since_ms = sample->at_ms;
        }
    } else {
        policy->frozen_uv = 0;
    }
    if (sample->online != 1 && (policy->bus_failed || policy->bus_hits >= MP_BATTERY_BUS_HITS ||
        (policy->frozen_uv && sample->at_ms - policy->frozen_since_ms >= MP_BATTERY_FROZEN_MS))) {
        policy->bus_failed = 1;
        policy->last_sample_ms = sample->at_ms;
        unsigned actions = MP_BATTERY_SHUTDOWN;
        if (!policy->warned) { policy->warned = 1; actions |= MP_BATTERY_WARN; }
        return actions;
    }
    if (sample->online == 1) { policy->bus_failed = 0; policy->bus_hits = 0; }
    if (sample->online == 1 || reading.state == MP_BATTERY_FULL || reading.state == MP_BATTERY_CHARGING)
        policy->warned = 0;
    if (sample->online != 0 || reading.state != MP_BATTERY_DISCHARGING ||
        sample->voltage_uv < 2700000 || sample->voltage_uv > 4450000 ||
        sample->minimum_uv != 3400000 || now < sample->at_ms || now - sample->at_ms > 4500) {
        policy->low = 0;
        return 0;
    }
    uint64_t at = sample->at_ms;
    if (at < policy->last_sample_ms || at - policy->last_sample_ms > 4500)
        policy->low = 0;
    policy->last_sample_ms = at;
    int under_limit = sample->voltage_uv <= sample->minimum_uv;
    unsigned actions = 0;
    if (!under_limit) {
        policy->low = 0;
    } else if (!policy->low) {
        policy->low = 1;
        policy->low_since_ms = at;
    } else if (at - policy->low_since_ms >= 8000) {
        actions |= MP_BATTERY_SHUTDOWN;
    }
    /* The RK817's initial voltage can be unsettled until its eight-second
     * refresh reaches our two-second monitor. Only defer voltage-only boot
     * warnings. Low capacity still warns immediately, and a sustained low
     * voltage still warns and shuts down on the original eight-second timer.
     * at_ms uses CLOCK_BOOTTIME, so restarting the launcher adds no delay. */
    if (!policy->warned && ((reading.level >= 0 && reading.level <= critical_percent) ||
        (under_limit && at >= 10000) || (actions & MP_BATTERY_SHUTDOWN))) {
        policy->warned = 1;
        actions |= MP_BATTERY_WARN;
    }
    return actions;
}
#endif
