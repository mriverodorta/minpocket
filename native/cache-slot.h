/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_CACHE_SLOT_H
#define MP_CACHE_SLOT_H
/* Cache slots (layout v2, todo 1.6/1.7): read-only EROFS-LZ4 images on the raw `cache_a` and
 * `cache_b` partitions, built on the Mac by production/build-cache-slot.sh. The active slot is
 * mounted at MP_CACHE_SLOT_ROOT. Contents: /slot.json and /graphics/<release>/{bin,lib}.
 *
 * A/B updates (appctl cache-slot install): the image goes to the inactive slot, the selector names
 * it and MP_CACHE_SLOT_TRIAL records the previous slot. At boot a trial slot that does not mount
 * falls back to the previous one; appctl then restores the selector (fallback) or drops the trial
 * file (commit) before sealing the application store. */
#define MP_CACHE_SLOT_ROOT "/run/minpocket-cache"
#define MP_CACHE_SLOT_SELECTOR "/var/lib/minpocket/applications/cache-slot"
#define MP_CACHE_SLOT_TRIAL "/var/lib/minpocket/applications/cache-slot.trial"
/* This boot's outcome: "ok <slot>", "fallback <failed> <used>", or "none <errno>". */
#define MP_CACHE_SLOT_STATE "/run/minpocket-cache-slot.state"
#define MP_CACHE_SLOT_EROFS_MAGIC 0xE0F5E1E2UL
/* Mount once (idempotent). Returns 0 when MP_CACHE_SLOT_ROOT holds a mounted EROFS slot,
 * otherwise a positive errno (ENOENT: no cache partition, as on layout v1). */
int mp_cache_slot_mount(void);
/* 'a' or 'b': the slot the selector names. */
char mp_cache_slot_active(void);
/* 'a' or 'b': the slot mounted this boot (after any fallback), or 0. */
char mp_cache_slot_mounted(void);
/* 'a' or 'b' when an update is on trial (the slot to return to), otherwise 0. */
char mp_cache_slot_trial(void);
/* Block device of slot 'a' or 'b' (0 on success). */
int mp_cache_slot_device(char slot, char *device, unsigned length);
#endif
