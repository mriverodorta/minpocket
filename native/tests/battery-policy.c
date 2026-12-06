// SPDX-License-Identifier: GPL-2.0-only
#include "battery-policy.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned feed(struct mp_battery_policy *policy, uint64_t at, int level,
    int voltage)
{
    const struct mp_battery_sample sample = {
        .reading = {level, MP_BATTERY_DISCHARGING}, .online = 0,
        .voltage_uv = voltage, .minimum_uv = 3400000, .at_ms = at,
    };
    return mp_battery_policy_update(policy, &sample, at, 5);
}

static void startup_transient(void)
{
    struct mp_battery_policy policy = {0};
    /* Recorded boot ADC value, then the first refreshed healthy value. */
    for (uint64_t at = 300; at < 8300; at += 2000)
        assert(feed(&policy, at, 52, 3044190) == 0);
    assert(feed(&policy, 8300, 52, 3848280) == 0);
    assert(feed(&policy, 10300, 52, 3848280) == 0);
    assert(!policy.warned && !policy.low);
    /* Suppression must not consume the later genuine warning. */
    assert(feed(&policy, 12300, 5, 3500000) == MP_BATTERY_WARN);
}

static void low_capacity(void)
{
    for (int level = 0; level <= 5; ++level) {
        struct mp_battery_policy policy = {0};
        assert(feed(&policy, 300, level, 3600000) == MP_BATTERY_WARN);
        assert(feed(&policy, 2300, level, 3600000) == 0);
        assert(!policy.low);
    }
    struct mp_battery_policy policy = {0};
    assert(feed(&policy, 300, 6, 3600000) == 0);
    assert(feed(&policy, 2300, -1, 3600000) == 0);
}

static void critical_voltage(void)
{
    struct mp_battery_policy policy = {0};
    assert(feed(&policy, 300, 52, 3044190) == 0);
    for (uint64_t at = 2300; at <= 6300; at += 2000)
        assert(feed(&policy, at, 52, 3044190) == 0);
    assert(feed(&policy, 8299, 52, 3044190) == 0);
    assert(feed(&policy, 8300, 52, 3044190) ==
        (MP_BATTERY_WARN | MP_BATTERY_SHUTDOWN));
    assert(feed(&policy, 10300, 52, 3044190) == MP_BATTERY_SHUTDOWN);
    assert(feed(&policy, 12300, 52, 3848280) == 0);
    assert(!policy.low);

    /* A genuinely low percentage warns immediately, with the same cutoff. */
    policy = (struct mp_battery_policy){0};
    assert(feed(&policy, 300, 2, 3300000) == MP_BATTERY_WARN);
    for (uint64_t at = 2300; at < 8300; at += 2000)
        assert(feed(&policy, at, 2, 3300000) == 0);
    assert(feed(&policy, 8300, 2, 3300000) == MP_BATTERY_SHUTDOWN);
}

static void startup_boundary(void)
{
    struct mp_battery_policy policy = {0};
    assert(feed(&policy, 9999, 52, 3400000) == 0);
    assert(feed(&policy, 10000, 52, 3400000) == MP_BATTERY_WARN);
    assert(feed(&policy, 12000, 52, 3400001) == 0);
    assert(!policy.low);
    policy = (struct mp_battery_policy){0};
    assert(feed(&policy, 20000, 52, 3400000) == MP_BATTERY_WARN);
    for (uint64_t at = 22000; at < 28000; at += 2000)
        assert(feed(&policy, at, 52, 3400000) == 0);
    assert(feed(&policy, 28000, 52, 3400000) == MP_BATTERY_SHUTDOWN);
}

static void invalid_samples(void)
{
    const struct mp_battery_sample valid = {
        .reading = {3, MP_BATTERY_DISCHARGING}, .online = 0,
        .voltage_uv = 3300000, .minimum_uv = 3400000, .at_ms = 20000,
    };
    for (unsigned test = 0; test < 9; ++test) {
        struct mp_battery_policy policy = {0};
        struct mp_battery_sample sample = valid;
        uint64_t now = sample.at_ms;
        switch (test) {
        case 0: sample.online = -1; break;
        case 1: sample.online = 1; break;
        case 2: sample.reading.state = MP_BATTERY_UNKNOWN; break;
        case 3: sample.reading.state = MP_BATTERY_CHARGING; break;
        case 4: sample.voltage_uv = 2699999; break;
        case 5: sample.voltage_uv = 4450001; break;
        case 6: sample.minimum_uv = 3399999; break;
        case 7: now = sample.at_ms - 1; break;
        case 8: now = sample.at_ms + 4501; break;
        }
        assert(mp_battery_policy_update(&policy, &sample, now, 5) == 0);
        assert(!policy.low && !policy.warned);
    }
    struct mp_battery_policy policy = {0};
    assert(mp_battery_policy_update(&policy, &valid, valid.at_ms + 4500, 5) ==
        MP_BATTERY_WARN);
}

static void continuity_and_charging(void)
{
    struct mp_battery_policy policy = {0};
    assert(feed(&policy, 20000, 52, 3300000) == MP_BATTERY_WARN);
    for (unsigned i = 0; i < 10; ++i)
        assert(feed(&policy, 20000, 52, 3300000) == 0);
    assert(feed(&policy, 22000, 52, 3300000) == 0);
    assert(feed(&policy, 28000, 52, 3300000) == 0); /* Missing samples reset. */
    assert(policy.low_since_ms == 28000);
    assert(feed(&policy, 27000, 52, 3300000) == 0); /* Reversed clock resets. */
    assert(policy.low_since_ms == 27000);
    const int states[] = {MP_BATTERY_CHARGING, MP_BATTERY_FULL};
    for (unsigned i = 0; i < sizeof states / sizeof *states; ++i) {
        struct mp_battery_sample sample = {
            .reading = {3, states[i]}, .online = 1, .voltage_uv = 3300000,
            .minimum_uv = 3400000, .at_ms = 29000 + i * 4000,
        };
        assert(mp_battery_policy_update(&policy, &sample, sample.at_ms, 5) == 0);
        assert(!policy.low && !policy.warned);
        assert(feed(&policy, sample.at_ms + 2000, 3, 3300000) == MP_BATTERY_WARN);
    }
}

static void configured_thresholds(void)
{
    const int thresholds[] = {5, 10, 15, 20};
    for (unsigned i = 0; i < 4; ++i) {
        int limit = thresholds[i];
        for (int level = 0; level <= 100; ++level) {
            struct mp_battery_policy policy = {0};
            struct mp_battery_sample sample = {
                .reading = {level, MP_BATTERY_DISCHARGING}, .online = 0,
                .voltage_uv = 3800000, .minimum_uv = 3400000, .at_ms = 20000,
            };
            assert(mp_battery_policy_update(&policy, &sample, sample.at_ms, limit) ==
                (level <= limit ? MP_BATTERY_WARN : 0));
            sample.at_ms += 2000;
            assert(!mp_battery_policy_update(&policy, &sample, sample.at_ms, limit));
            assert(!policy.low); /* Percentage alone cannot shut down. */
            sample.reading.state = MP_BATTERY_CHARGING; sample.online = 1;
            assert(!mp_battery_policy_update(&policy, &sample, sample.at_ms, limit));
            assert(!policy.warned && !policy.low);
        }
        /* Every selected percentage retains boot-voltage filtering and cutoff. */
        struct mp_battery_policy policy = {0};
        for (uint64_t at = 300; at <= 8300; at += 2000) {
            struct mp_battery_sample sample = {
                .reading = {52, MP_BATTERY_DISCHARGING}, .online = 0,
                .voltage_uv = 3300000, .minimum_uv = 3400000, .at_ms = at,
            };
            assert(mp_battery_policy_update(&policy, &sample, at, limit) ==
                (at == 8300 ? MP_BATTERY_WARN | MP_BATTERY_SHUTDOWN : 0));
        }
    }
    struct mp_battery_policy policy = {0};
    struct mp_battery_sample sample = {
        .reading = {12, MP_BATTERY_DISCHARGING}, .online = 0,
        .voltage_uv = 3800000, .minimum_uv = 3400000, .at_ms = 20000,
    };
    assert(!mp_battery_policy_update(&policy, &sample, 20000, 5));
    sample.at_ms = 22000;
    assert(mp_battery_policy_update(&policy, &sample, 22000, 15) == MP_BATTERY_WARN);
    sample.at_ms = 24000;
    assert(!mp_battery_policy_update(&policy, &sample, 24000, 15));
    sample.at_ms = 26000;
    assert(!mp_battery_policy_update(&policy, &sample, 26000, 10));
    sample.reading.level = 10; sample.at_ms = 28000;
    assert(mp_battery_policy_update(&policy, &sample, 28000, 10) == MP_BATTERY_WARN);
    /* Changing indication must not reset a sustained-low-voltage timer. */
    policy = (struct mp_battery_policy){0}; sample.reading.level = 52; sample.voltage_uv = 3300000;
    for (uint64_t at = 20000; at <= 28000; at += 2000) {
        sample.at_ms = at;
        unsigned action = mp_battery_policy_update(&policy, &sample, at, at < 24000 ? 5 : 20);
        assert(!!(action & MP_BATTERY_SHUTDOWN) == (at == 28000));
    }
}

/* T131: a bus-failure sample (voltage, charger state, cumulative bus error count). */
static unsigned feed_bus(struct mp_battery_policy *policy, uint64_t at, int voltage, int online, unsigned errors,
    enum mp_battery_state state)
{
    const struct mp_battery_sample sample = {
        .reading = {50, state}, .online = online, .voltage_uv = voltage, .minimum_uv = 3400000,
        .at_ms = at, .bus_errors = errors,
    };
    return mp_battery_policy_update(policy, &sample, at, 5);
}

static void bus_records(void)
{
    uint64_t us = 0;
    /* Real records from the MP1 on 2026-12-06 (localdev/device-tests-20261206/t131). */
    assert(mp_battery_bus_error_record("3,812,303944,-;rk817-codec rk817-codec.4.auto: error -6: Failed to initialize codec register 0x31", &us) && us == 303944);
    assert(mp_battery_bus_error_record("3,900,1343291,-;rk8xx-i2c 0-0020: Failed to sync masks in f9", NULL));
    assert(mp_battery_bus_error_record("4,901,314463,-;rk3x-i2c fdd40000.i2c: unexpected irq in STOP: 0x10", NULL));
    assert(mp_battery_bus_error_record("3,902,765509958,-;cpu cpu0: Failed to set regulator voltages: -6", &us) && us == 765509958);
    assert(mp_battery_bus_error_record("3,903,4414631,-;mali fde60000.gpu: Failed to set regulator voltages: -110", NULL));
    /* Ordinary boot lines name the same devices without failing. */
    assert(!mp_battery_bus_error_record("6,10,72254,-;/i2c@fdd40000/pmic@20: Fixed dependency cycle(s) with /i2c@fdd40000/pmic@20/regulators/BOOST", NULL));
    assert(!mp_battery_bus_error_record("6,11,315106,-;rk817-charger rk817-charger.5.auto: MinPocket RK817 v4: counter 317340 uAh, saved soc 7516, fcc 4000 mAh, battery 3794640 uV, off_cnt 0", NULL));
    assert(!mp_battery_bus_error_record("6,12,386295,-;rk808-rtc rk808-rtc.3.auto: registered as rtc0", NULL));
    assert(!mp_battery_bus_error_record("6,13,121690,-;input: rk805 pwrkey as /devices/platform/fdd40000.i2c/i2c-0/0-0020/rk805-pwrkey.2.auto/input/input0", NULL));
    assert(!mp_battery_bus_error_record("no separator", NULL));
}

static void bus_failure(void)
{
    struct mp_battery_policy policy = {0};
    /* Errors already in the log when the launcher starts (boot window, or a restarted launcher) do not count. */
    assert(feed_bus(&policy, 30000, 3700000, 0, 13, MP_BATTERY_DISCHARGING) == 0);
    /* Two fresh errors: not yet. A third within ten seconds: shut down, warn once, and keep asking. */
    assert(feed_bus(&policy, 32000, 3690000, 0, 15, MP_BATTERY_DISCHARGING) == 0);
    assert(feed_bus(&policy, 34000, 3680000, 0, 16, MP_BATTERY_DISCHARGING) == (MP_BATTERY_SHUTDOWN | MP_BATTERY_WARN));
    /* The gauge then freezes: the readings no longer matter, the shutdown request stays. */
    assert(feed_bus(&policy, 36000, 3680000, 0, 16, MP_BATTERY_NOT_CHARGING) == MP_BATTERY_SHUTDOWN);
    assert(feed_bus(&policy, 38000, 3680000, 0, 40, MP_BATTERY_NOT_CHARGING) == MP_BATTERY_SHUTDOWN);
    /* The charger clears it. */
    assert(feed_bus(&policy, 40000, 3900000, 1, 40, MP_BATTERY_CHARGING) == 0);
    assert(!policy.bus_failed);

    /* Single errors spread out are glitches, not a failure. */
    struct mp_battery_policy sparse = {0};
    assert(feed_bus(&sparse, 30000, 3700000, 0, 0, MP_BATTERY_DISCHARGING) == 0);
    for (unsigned i = 1; i <= 5; ++i)
        assert(feed_bus(&sparse, 30000 + i * 20000, 3700000 - (int)i * 1000, 0, i, MP_BATTERY_DISCHARGING) == 0);

    /* Errors during the boot window belong to the boot hold. */
    struct mp_battery_policy boot = {0};
    assert(feed_bus(&boot, 300, 3700000, 0, 0, MP_BATTERY_DISCHARGING) == 0);
    for (unsigned i = 1; i <= 5; ++i)
        assert(feed_bus(&boot, 300 + i * 1000, 3700000, 0, i * 3, MP_BATTERY_DISCHARGING) == 0);

    /* On the charger, errors never shut down here. */
    struct mp_battery_policy charging = {0};
    assert(feed_bus(&charging, 30000, 3700000, 1, 0, MP_BATTERY_CHARGING) == 0);
    assert(feed_bus(&charging, 32000, 3700000, 1, 10, MP_BATTERY_CHARGING) == 0);
}

static void frozen_gauge(void)
{
    struct mp_battery_policy policy = {0};
    /* Same reading below 3.60 V on battery for two minutes: the gauge is frozen. */
    uint64_t at = 30000;
    for (; at < 30000 + MP_BATTERY_FROZEN_MS; at += 2000)
        assert(feed_bus(&policy, at, 3550000, 0, 0, MP_BATTERY_DISCHARGING) == 0);
    assert(feed_bus(&policy, at, 3550000, 0, 0, MP_BATTERY_DISCHARGING) & MP_BATTERY_SHUTDOWN);

    /* A changing reading never counts; neither does a steady one on the charger or above 3.60 V. */
    struct mp_battery_policy moving = {0}, charger = {0}, high = {0};
    for (at = 30000; at < 30000 + 2 * MP_BATTERY_FROZEN_MS; at += 2000) {
        assert(feed_bus(&moving, at, 3550000 - (int)((at / 2000) % 2), 0, 0, MP_BATTERY_DISCHARGING) == 0);
        assert(feed_bus(&charger, at, 3550000, 1, 0, MP_BATTERY_CHARGING) == 0);
        assert(!(feed_bus(&high, at, 3700000, 0, 0, MP_BATTERY_DISCHARGING) & MP_BATTERY_SHUTDOWN));
    }
}

int main(void)
{
    bus_records();
    bus_failure();
    frozen_gauge();
    configured_thresholds();
    startup_transient();
    low_capacity();
    critical_voltage();
    startup_boundary();
    invalid_samples();
    continuity_and_charging();
    puts("Battery policy: boot transient, configurable inclusive capacity warnings, unchanged eight-second cutoff, voltage boundary, freshness, continuity and charging, T131 bus failure and frozen gauge passed.");
    return 0;
}
