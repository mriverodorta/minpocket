/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_PLATFORM_RUNTIME_IMAGE_DECLARATION_H
#define MP_PLATFORM_RUNTIME_IMAGE_DECLARATION_H
#include "../../sdk/include/minpocket-runtime-image.h"
#include <json-c/json.h>
#include <stdint.h>
#define MP_IMAGE_PROFILES 64u
#define MP_IMAGE_BYTES_LIMIT (512ull*1024*1024)
#define MP_IMAGE_TOTAL_LIMIT (1024ull*1024*1024)
struct mp_image_declared_object {
 const char *label,*path;
 uint64_t bytes;
 uint32_t kind,root;
};
struct mp_image_declared_root {
 const char *data,*tree,*root_hash,*salt;
 uint64_t data_bytes,tree_bytes;
};
/* String pointers borrow the immutable parsed manifest's lifetime. */
struct mp_image_profile {
 unsigned roots,objects;
 struct mp_image_declared_root mounts[MP_RUNTIME_IMAGE_ROOTS];
 struct mp_image_declared_object entries[MP_RUNTIME_IMAGE_ENTRIES];
};
/* Semantic validation only. Caller rejects JSON duplicate keys first.
 * Validate every profile even when requesting only one. Absence is optional
 * for NULL request; missing named profile returns-1/ENOENT. Never authority
 * for a client-supplied Root request. Errors zero the optional output. */
int mp_image_metadata(json_object *manifest,const char *profile,struct mp_image_profile *out);
/* The Root caller obtains rootfd from authoritative installed metadata and
 * validates its app/version/generation. This function pins exact readonly
 * regular backing descriptors through Root-owned non-writable ancestry.
 * Fixed verity geometry: format1, SHA256, 4096-byte data/hash blocks,
 * hash_start0 and no hash superblock. No full-image read/hash or mount.
 * Inputs remain caller-owned; all output FDs are owned by caller. */
int mp_image_open_backings(int rootfd,const struct mp_image_profile *,
 int data[MP_RUNTIME_IMAGE_ROOTS],int tree[MP_RUNTIME_IMAGE_ROOTS]);
int mp_image_validate_files(int rootfd,json_object *manifest);
#endif
