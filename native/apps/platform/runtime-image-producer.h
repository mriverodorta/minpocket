/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_PLATFORM_RUNTIME_IMAGE_PRODUCER_H
#define MP_PLATFORM_RUNTIME_IMAGE_PRODUCER_H
#include "runtime-image-declaration.h"
struct mp_image_bundle {
 unsigned count;
 int metadata,roots[MP_RUNTIME_IMAGE_ROOTS];
};
void mp_image_bundle_init(struct mp_image_bundle *);
void mp_image_bundle_close(struct mp_image_bundle *);
/* Root-only internal entry. Caller anchors manifest/rootfd to the exact
 * authoritative installed app/version generation. Never expose directly to
 * client-supplied JSON or capabilities. Success returns caller-owned FDs.
 * Failure returns-1/errno and leaves an empty bundle. Preparation is bounded
 * by a disposable worker; original rootfd/manifest remain caller-owned. */
int mp_image_prepare(int rootfd,json_object *manifest,const char *profile,
 struct mp_image_bundle *);
/* Root-only internal lifecycle operation. Scan protected /run ownership
 * records, skip live preparation leases, and schedule exact orphan cleanup.
 * Counts are optional. Invalid/ambiguous records remain untouched and return
 * -1/errno; other independently valid jobs can still be recovered. No polling. */
int mp_image_recover(unsigned *recovered,unsigned *busy);
/* Late exec setup only. Slots17–21 must be reserved by the caller. Installs
 * only the declared roots and metadata, retaining ownership in this bundle.
 * On failure closes all reserved image slots. No privileged operation. */
int mp_image_bundle_install(struct mp_image_bundle *);
#endif
