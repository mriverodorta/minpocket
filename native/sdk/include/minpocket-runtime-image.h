/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_RUNTIME_IMAGE_H
#define MINPOCKET_RUNTIME_IMAGE_H
#include <stdint.h>
#define MP_RUNTIME_IMAGE_ROOTS 4u
#define MP_RUNTIME_IMAGE_ENTRIES 16u
#define MP_RUNTIME_IMAGE_FILE_LIMIT (256u*1024u*1024u)
/* Optional managed-launch transport. Legacy startup capsules occupy8–16.
 * An application uses this metadata only when MP_APP_IMAGE_FD is supplied. */
#define MP_RUNTIME_IMAGE_METADATA_FD 17
#define MP_RUNTIME_IMAGE_FIRST_ROOT_FD 18
enum mp_runtime_image_kind {
 MP_RUNTIME_IMAGE_FILE=1,
 MP_RUNTIME_IMAGE_DIRECTORY=2
};
/* V1 is fixed-width little-endian on supported AArch64 targets. The trusted
 * OS producer, not this structure, authenticates installed roots and mounts.
 * The reader accepts the descriptors in each header. Optional managed launch
 * uses the transport constants above; standalone callers can use other slots. */
struct mp_runtime_image_root {
 uint32_t descriptor,reserved;
 uint64_t mount_id,inode;
 uint32_t device_major,device_minor;
 unsigned char verity_root[32];
};
struct mp_runtime_image_entry {
 char label[64],path[256];
 uint64_t bytes,inode;
 uint32_t root,kind;
};
struct mp_runtime_image_header {
 char magic[8];
 uint32_t version,roots,entries,reserved;
 char app[40],release[64];
 unsigned char declaration_sha256[32];
 struct mp_runtime_image_root mounts[MP_RUNTIME_IMAGE_ROOTS];
 struct mp_runtime_image_entry objects[MP_RUNTIME_IMAGE_ENTRIES];
};
struct mp_runtime_image_object {
 int fd;
 uint32_t kind;
 uint64_t bytes;
};
#ifdef __cplusplus
static_assert(sizeof(struct mp_runtime_image_root)==64,"image root ABI");
static_assert(sizeof(struct mp_runtime_image_entry)==344,"image entry ABI");
static_assert(sizeof(struct mp_runtime_image_header)==5920,"image metadata ABI");
static_assert(sizeof(struct mp_runtime_image_object)==16,"image object ABI");
extern "C" {
#else
_Static_assert(sizeof(struct mp_runtime_image_root)==64,"image root ABI");
_Static_assert(sizeof(struct mp_runtime_image_entry)==344,"image entry ABI");
_Static_assert(sizeof(struct mp_runtime_image_header)==5920,"image metadata ABI");
_Static_assert(sizeof(struct mp_runtime_image_object)==16,"image object ABI");
#endif
/* Header validation is structural only. Inspect additionally checks sealed
 * Root-owned metadata and the supplied readonly SquashFS root capabilities.
 * Both return0 or a positive error. Neither authorizes a Root operation. */
int mp_runtime_image_header_valid(const struct mp_runtime_image_header *);
int mp_runtime_image_inspect(int metadata_fd,struct mp_runtime_image_header *);
/* Open returns0 or-1/errno. Success supplies a caller-owned readonly CLOEXEC
 * descriptor >=32 with explicit kind/bytes. Failure resets the object.
 * Caller closes previous returned objects before reuse. Input descriptors
 * remain caller-owned. No full-file read/hash, execution, mount or fallback. */
int mp_runtime_image_open(int metadata_fd,const char *expected_app,
 const char *expected_release,const char *label,struct mp_runtime_image_object *);
#ifdef __cplusplus
}
#endif
#endif
