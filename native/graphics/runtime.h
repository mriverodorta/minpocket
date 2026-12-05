/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_GRAPHICS_RUNTIME_H
#define MP_GRAPHICS_RUNTIME_H
/* The shared graphics runtime (Mali driver, its libdrm, compositor) is an app-store runtime. Its release
 * and root come from its registry record, like any app's runtime pin (2026-12-01: no release compiled into
 * the launcher, so a runtime update cannot leave the launcher pointing at a removed release).
 * glibc comes only from the shared glibc runtime at MP_GLIBC_ROOT (T023, ../glibc-runtime.h). */
#include "../glibc-runtime.h"
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#define MP_GRAPHICS_REGISTRY "/var/lib/minpocket/applications/registry/runtime-minpocket-graphics.json"
#define MP_GRAPHICS_STORE_PREFIX "/var/lib/minpocket/applications/runtimes/minpocket-graphics/1/"
#define MP_GRAPHICS_DRIVER_PARENT "/run/minpocket-graphics"
struct mp_graphics_paths {
    char release[64], root[192];
    char installed[256]; /* root/lib/libmali.so.1 */
    char driver_dir[160], driver_file[192]; /* per-boot driver directory /run/minpocket-graphics/<release> */
    char cache_lib[192]; /* cache slot copy: /run/minpocket-cache/graphics/<release>/lib */
    char binary[256], lib[224];
};

#define mp_graphics_json_string mp_registry_json_string

/* NULL until the app store is mounted and names an installed graphics runtime. Resolved once per process:
 * a graphics runtime update takes effect at the next boot. */
static inline const struct mp_graphics_paths *mp_graphics_paths(void)
{
    static struct mp_graphics_paths p;
    static int resolved;
    if (resolved)
        return &p;
    char text[4096] = {0};
    int fd = open(MP_GRAPHICS_REGISTRY, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return NULL;
    ssize_t n = read(fd, text, sizeof text - 1);
    close(fd);
    if (n <= 0 || mp_graphics_json_string(text, "version", p.release, sizeof p.release) ||
        mp_graphics_json_string(text, "root", p.root, sizeof p.root) ||
        strncmp(p.root, MP_GRAPHICS_STORE_PREFIX, strlen(MP_GRAPHICS_STORE_PREFIX)) ||
        strcmp(p.root + strlen(MP_GRAPHICS_STORE_PREFIX), p.release) ||
        strspn(p.release, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.+-") != strlen(p.release))
        return NULL;
    snprintf(p.installed, sizeof p.installed, "%s/lib/libmali.so.1", p.root);
    snprintf(p.driver_dir, sizeof p.driver_dir, MP_GRAPHICS_DRIVER_PARENT "/%s", p.release);
    snprintf(p.driver_file, sizeof p.driver_file, "%s/libmali.so.1", p.driver_dir);
    snprintf(p.cache_lib, sizeof p.cache_lib, "/run/minpocket-cache/graphics/%s/lib", p.release);
    snprintf(p.binary, sizeof p.binary, "%s/bin/minpocket-gpu-compositor", p.root);
    snprintf(p.lib, sizeof p.lib, "%s/lib", p.root);
    resolved = 1;
    return &p;
}

#endif
