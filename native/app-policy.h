/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_APP_POLICY_H
#define MP_APP_POLICY_H
/* OS app policy (2026-12-01): capabilities the OS grants to specific app IDs, instead of app names
 * written into the code. Plain text so the launcher can read it without a JSON library:
 *   # comment
 *   <capability> <app-id>
 * Capabilities: direct-av (exclusive display/audio devices), game-launch (the app that opens ROMs
 * from Home), cache-slot (whole package served from the boot cache slot).
 * Source: native/apps/platform/app-policy, shipped in the /usr system image. A missing file grants nothing. */
#include "system-image.h"
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
/* T075: the Scraper's app ID. Before 1.6.0 it was "scraper"; installing the new ID retires the old app and moves its
 * state (appctl retire_renamed). The OS keeps recognizing the legacy ID until the new package is installed. */
#define MP_SCRAPER_APP_ID "org.minpocket.scraper"
#define MP_SCRAPER_LEGACY_APP_ID "scraper"
#ifndef MP_APP_POLICY
#define MP_APP_POLICY MP_SYSTEM_SHARE "/app-policy"
#endif

/* Copies the INDEX-th app ID granted CAPABILITY into OUT. Returns 0, or -1 when there is none. */
static inline int mp_app_policy_nth(const char *capability, unsigned index, char *out, size_t size)
{
    char text[4096];
    int fd = open(MP_APP_POLICY, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return -1;
    ssize_t n = read(fd, text, sizeof text - 1);
    close(fd);
    if (n <= 0)
        return -1;
    text[n] = 0;
    size_t want = strlen(capability);
    for (char *line = text, *next; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next)
            *next++ = 0;
        if (*line == '#' || strncmp(line, capability, want) || line[want] != ' ')
            continue;
        const char *id = line + want + 1;
        size_t length = strcspn(id, " \t\r");
        if (!length || length >= size || index--)
            continue;
        memcpy(out, id, length);
        out[length] = 0;
        return 0;
    }
    return -1;
}

static inline int mp_app_policy_allows(const char *capability, const char *id)
{
    char granted[96];
    for (unsigned i = 0; !mp_app_policy_nth(capability, i, granted, sizeof granted); ++i)
        if (!strcmp(granted, id))
            return 1;
    return 0;
}
#endif
