/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_STORAGE_LAYOUT_H
#define MP_STORAGE_LAYOUT_H
/* Storage layout v3 (docs/superpowers/plans/2026-12-02-layout-v3-design.md).
 * The same table describes the MP1 eMMC and the SD card. Sectors are 512 bytes. Stage 1 (2026-12-02) boots slot A
 * only; `misc` holds the Home startup slots in its last 8 MiB. Layout v2 was retired on 2026-12-02. */
#include <glob.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define MP_STORAGE_BOOT_TYPE "A60B0000-0000-4C7E-8000-015E00004DB7"
#define MP_STORAGE_LINUX_TYPE "0FC63DAF-8483-4772-8E79-3D69D8477DE4"
#define MP_STORAGE_DATA_TYPE "EBD0A0A2-B9E5-4433-87C0-68B6B72699C7"
#define MP_STORAGE_V3_MARKER "/run/minpocket-storage-layout-v3"
#define MP_STORAGE_GAMES_ROOT "/media/Games"
#define MP_STORAGE_EXFAT_MAGIC 0x2011bab0UL
#define MP_STORAGE_EXT4_MAGIC 0xef53UL
/* Optional exFAT games partition directly after `data` (SD only). */
#define MP_STORAGE_V3_GAMES_START 15261696ULL
#define MP_STORAGE_V3_GAMES_MIN 16384ULL
#define MP_STORAGE_SD_PARTS "/sys/bus/platform/devices/fe2b0000.mmc/mmc_host/mmc*/mmc*:*/block/mmcblk*/mmcblk*p*"

struct mp_storage_part {
    const char *name, *type;
    uint64_t start, size;
};

static const struct mp_storage_part mp_storage_v3[] = {
    {"uboot", MP_STORAGE_BOOT_TYPE, 16384, 8192},
    {"misc", MP_STORAGE_LINUX_TYPE, 24576, 32768},
    {"recovery", MP_STORAGE_LINUX_TYPE, 57344, 131072},
    {"boot_a", MP_STORAGE_LINUX_TYPE, 188416, 65536},
    {"boot_b", MP_STORAGE_LINUX_TYPE, 253952, 65536},
    {"system_a", MP_STORAGE_LINUX_TYPE, 319488, 262144},
    {"system_b", MP_STORAGE_LINUX_TYPE, 581632, 262144},
    {"cache_a", MP_STORAGE_LINUX_TYPE, 843776, 262144},
    {"cache_b", MP_STORAGE_LINUX_TYPE, 1105920, 262144},
    {"hiber", MP_STORAGE_LINUX_TYPE, 1368064, 2097152},
    {"apps", MP_STORAGE_LINUX_TYPE, 3465216, 4194304},
    {"data", MP_STORAGE_LINUX_TYPE, 7659520, 7602176},
};
#define MP_STORAGE_V3_FIXED (sizeof mp_storage_v3 / sizeof mp_storage_v3[0])

/* Exact match of the fixed v3 table, optionally followed by `games` (basic data type)
 * starting at MP_STORAGE_V3_GAMES_START. A NULL type in `parts` skips the type check
 * (sysfs does not expose it). Returns 1 on match; *games tells whether games exists. */
static inline int mp_storage_v3_match(const struct mp_storage_part *parts, size_t count, int *games)
{
    if (games)
        *games = 0;
    if (count != MP_STORAGE_V3_FIXED && count != MP_STORAGE_V3_FIXED + 1)
        return 0;
    for (size_t i = 0; i < MP_STORAGE_V3_FIXED; ++i) {
        const struct mp_storage_part *want = &mp_storage_v3[i], *have = &parts[i];
        if (!have->name || strcmp(have->name, want->name) || have->start != want->start ||
            have->size != want->size || (have->type && strcasecmp(have->type, want->type)))
            return 0;
    }
    if (count == MP_STORAGE_V3_FIXED)
        return 1;
    const struct mp_storage_part *g = &parts[MP_STORAGE_V3_FIXED];
    if (!g->name || strcmp(g->name, "games") || g->start != MP_STORAGE_V3_GAMES_START ||
        g->size < MP_STORAGE_V3_GAMES_MIN || (g->type && strcasecmp(g->type, MP_STORAGE_DATA_TYPE)))
        return 0;
    if (games)
        *games = 1;
    return 1;
}

static inline const struct mp_storage_part *mp_storage_v3_find(const char *name)
{
    for (size_t i = 0; i < MP_STORAGE_V3_FIXED; ++i)
        if (!strcmp(mp_storage_v3[i].name, name))
            return &mp_storage_v3[i];
    return NULL;
}

/* Find the SD partition with PARTNAME=name (exactly one). If expected is non-NULL its start
 * and size must match sysfs. Writes /dev/mmcblkNpM to device. Returns 0 on success. */
static inline int mp_storage_sd_partition(const char *name, const struct mp_storage_part *expected,
                                          char *device, size_t length)
{
    glob_t paths = {0};
    if (glob(MP_STORAGE_SD_PARTS, 0, NULL, &paths)) {
        globfree(&paths);
        return -1;
    }
    char path[640], line[256], want[96];
    unsigned matches = 0;
    snprintf(want, sizeof want, "PARTNAME=%s\n", name);
    for (size_t i = 0; i < paths.gl_pathc; ++i) {
        int named = 0;
        snprintf(path, sizeof path, "%s/uevent", paths.gl_pathv[i]);
        FILE *f = fopen(path, "r");
        if (!f)
            continue;
        while (fgets(line, sizeof line, f))
            if (!strcmp(line, want))
                named = 1;
        fclose(f);
        if (!named)
            continue;
        if (expected) {
            unsigned long long start = 0, size = 0;
            snprintf(path, sizeof path, "%s/start", paths.gl_pathv[i]);
            if ((f = fopen(path, "r"))) { if (fscanf(f, "%llu", &start) != 1) start = 0; fclose(f); }
            snprintf(path, sizeof path, "%s/size", paths.gl_pathv[i]);
            if ((f = fopen(path, "r"))) { if (fscanf(f, "%llu", &size) != 1) size = 0; fclose(f); }
            if (start != expected->start || size != expected->size)
                continue;
        }
        const char *base = strrchr(paths.gl_pathv[i], '/');
        if (base && snprintf(device, length, "/dev/%s", base + 1) < (int)length)
            matches++;
    }
    globfree(&paths);
    return matches == 1 ? 0 : -1;
}

/* First boot only: minpocket-data publishes a new partition with BLKPG before the GPT name is
 * visible in sysfs. Find the single unnamed SD partition starting exactly at `start`. */
static inline int mp_storage_sd_unnamed_at(uint64_t start, char *device, size_t length)
{
    glob_t paths = {0};
    if (glob(MP_STORAGE_SD_PARTS, 0, NULL, &paths)) {
        globfree(&paths);
        return -1;
    }
    char path[640], line[256];
    unsigned matches = 0;
    for (size_t i = 0; i < paths.gl_pathc; ++i) {
        unsigned long long at = 0;
        int named = 0;
        snprintf(path, sizeof path, "%s/start", paths.gl_pathv[i]);
        FILE *f = fopen(path, "r");
        if (f) { if (fscanf(f, "%llu", &at) != 1) at = 0; fclose(f); }
        if (at != start)
            continue;
        snprintf(path, sizeof path, "%s/uevent", paths.gl_pathv[i]);
        if ((f = fopen(path, "r"))) {
            while (fgets(line, sizeof line, f))
                if (!strncmp(line, "PARTNAME=", 9))
                    named = 1;
            fclose(f);
        }
        const char *base = strrchr(paths.gl_pathv[i], '/');
        if (!named && base && snprintf(device, length, "/dev/%s", base + 1) < (int)length)
            matches++;
    }
    globfree(&paths);
    return matches == 1 ? 0 : -1;
}

/* v3 card/disk present: `apps` and `data` partitions at their fixed extents. */
static inline int mp_storage_sd_is_v3(void)
{
    char device[80];
    return !mp_storage_sd_partition("apps", mp_storage_v3_find("apps"), device, sizeof device) &&
           !mp_storage_sd_partition("data", mp_storage_v3_find("data"), device, sizeof device);
}
#endif
