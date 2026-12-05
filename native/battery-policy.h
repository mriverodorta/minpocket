// SPDX-License-Identifier: GPL-2.0-only
#ifndef MINPOCKET_BATTERY_POLICY_H
#define MINPOCKET_BATTERY_POLICY_H
#include "battery.h"

enum { MP_BATTERY_WARN = 1, MP_BATTERY_SHUTDOWN = 2 };
struct mp_battery_policy {
    uint64_t low_since_ms, last_sample_ms;
    int warned, low, critical_percent;
};

static inline unsigned mp_battery_policy_update(struct mp_battery_policy *policy,
    const struct mp_battery_sample *sample, uint64_t now, int critical_percent)
{
    critical_percent = mp_battery_critical_percent(critical_percent);
    if (policy->critical_percent != critical_percent) {
        policy->critical_percent = critical_percent;
        policy->warned = 0;
    }
    const struct mp_battery_reading reading = sample->reading;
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
