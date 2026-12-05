/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SYSTEM_IMAGE_H
#define MP_SYSTEM_IMAGE_H
/* The /usr system image (2026-12-01, docs/superpowers/plans/2026-12-01-usr-system-image-plan.md).
 * A read-only EROFS image at the start of the `system_a` partition (layout v3, 128 MiB), built by
 * production/pack-system-image.py. It is mounted at /usr through dm-linear over the whole partition
 * right after the second display refresh (the session starts `minpocket-appctl --mount-system`; it does
 * not wait for Data): only pages in use are read, nothing is copied to RAM.
 * The boot archive keeps the first-frame closure in /sbin and /lib, so the mount shadows nothing. */
#define MP_SYSTEM_ROOT "/usr"
#define MP_SYSTEM_APPCTL "/usr/sbin/appctl"
#define MP_SYSTEM_E2FSCK "/usr/sbin/e2fsck"
#define MP_SYSTEM_MKFS_EROFS "/usr/bin/mkfs.erofs"
#define MP_SYSTEM_BUSYBOX "/usr/bin/busybox"
#define MP_SYSTEM_LIBRARY_TOOL "/usr/libexec/minpocket-library"
/* App launcher (apps/platform/app-exec.c): spawned by the session for every installed app. */
#define MP_SYSTEM_APP_EXEC "/usr/libexec/minpocket-app-exec"
/* Boot-image wrapper for platform jobs: mounts /usr if needed, then runs appctl (session/platform-command.c). */
#define MP_PLATFORM_COMMAND "/sbin/minpocket-appctl"
#define MP_SYSTEM_SHARE "/usr/share/minpocket"
/* System packages seeded into the store (system.json + archives). */
#define MP_SYSTEM_APPS MP_SYSTEM_SHARE "/system-apps"
/* Runtimes the OS provides from /usr: <id>.json descriptors, registry root "/usr". */
#define MP_SYSTEM_RUNTIMES MP_SYSTEM_SHARE "/runtimes"
#define MP_SYSTEM_PYTHON MP_SYSTEM_SHARE "/python"
#define MP_SYSTEM_CA "/etc/ssl/certs/ca-certificates.crt"
#define MP_SYSTEM_WINDOW_BYTES (128u * 1024 * 1024) /* the `system_a` partition */
/* Mount /usr (idempotent). Returns 0 when /usr holds the system image, otherwise -1 with errno. */
int mp_system_image_mount(void);
#endif
