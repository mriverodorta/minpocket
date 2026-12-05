/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_STARTUP_CACHE_H
#define MINPOCKET_STARTUP_CACHE_H
#include <stdint.h>
#define MP_STARTUP_FILES 8u
#define MP_STARTUP_BLOCK (1024u*1024u)
#define MP_STARTUP_FILE_LIMIT (64u*1024u*1024u)
#define MP_STARTUP_RAW_LIMIT (128u*1024u*1024u)
#define MP_STARTUP_PACKED_LIMIT (256u*1024u*1024u)
#define MP_STARTUP_METADATA_FD 8
#define MP_STARTUP_FIRST_FD 9
/* Version1 uses little-endian fixed-width fields on the supported aarch64
 * target. Labels are identifiers, never filesystem paths or commands. */
struct mp_startup_file {
 char name[64];
 uint64_t raw_bytes,offset,packed_bytes;
 uint32_t blocks,crc;
};
struct mp_startup_header {
 char magic[8];uint32_t version,count;
 char app[40],release[64];
 uint64_t bytes;uint32_t crc,reserved;
 struct mp_startup_file files[MP_STARTUP_FILES];
};
struct mp_startup_block {uint32_t packed_bytes,raw_bytes,crc,flags;};
#ifdef __cplusplus
static_assert(sizeof(struct mp_startup_file)==96,"startup file ABI");
static_assert(sizeof(struct mp_startup_header)==904,"startup header ABI");
static_assert(sizeof(struct mp_startup_block)==16,"startup block ABI");
extern "C" {
#else
_Static_assert(sizeof(struct mp_startup_file)==96,"startup file ABI");
_Static_assert(sizeof(struct mp_startup_header)==904,"startup header ABI");
_Static_assert(sizeof(struct mp_startup_block)==16,"startup block ABI");
#endif
/* Optional startup cache. Open returns a CLOEXEC descriptor at32 or above,
 * or-1 with errno. The caller owns it. Absence/staleness requires the normal
 * installed-file path. These functions never execute data or change focus. */
int mp_startup_header_valid(const struct mp_startup_header *);
int mp_startup_cache_inspect(int metadata_fd,struct mp_startup_header *);
int mp_startup_cache_open(const char *label);
#ifdef __cplusplus
}
#endif
#endif
