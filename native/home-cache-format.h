/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_HOME_CACHE_FORMAT_H
#define MP_HOME_CACHE_FORMAT_H
#define MP_HOME_SLOT_BYTES (4u*1024u*1024u)
#define MP_HOME_RESERVED_BLOCKS 16384u
/* The Home startup slots are the last MP_HOME_RESERVED_BLOCKS of the `misc` partition (layout v3 p2, 16 MiB).
 * Shared by U-Boot (boot/startup-cache.c) and the launcher (runtime-home.c). */
#define MP_HOME_RAW_MAX (4u*1024u*1024u)
#define MP_HOME_VISIBLE_MAX 8u
#define MP_LIBRARY_MAX 4096u
#define MP_HOME_ABI 1u
#define MP_HOME_BLOCKS 4u
/* Optional header metadata. Zero reserved bytes retain legacy single-block LZ4. */
struct mp_home_blocks {unsigned char magic[8];unsigned count;struct {unsigned compressed_bytes,raw_bytes;} block[MP_HOME_BLOCKS];};
struct mp_home_disk_header {
 unsigned char magic[8];unsigned version,header_bytes,compressed_bytes,raw_bytes,crc,header_crc;
 unsigned long long generation,abi;unsigned char reserved[464];
};
/* Optional descriptor follows the existing parallel block directory. Old
 * MPVIEW1/2/3 readers can ignore it. It adds no asset work to boot. */
struct mp_home_cache_theme {
 char magic[8];unsigned theme,font,icons,hints;
 unsigned long long fingerprint;char system[32];
};
/* Optional generic pending-application marker. This is not a playable frame. */
struct mp_home_cache_resume {char magic[8];};
struct mp_disk_game {char id[80],title[256],metadata[160],description[1536],rom[512],asset[80];unsigned flags;};
struct mp_catalog_header {char magic[8];unsigned version,count,bytes,crc;unsigned long long generation;};
struct mp_art_header {char magic[8];unsigned width,height,bytes,crc;char identity[64];unsigned reserved[2];};
/* MPVIEW2 adds these layout dependencies before its visible records. */
/* MPVIEW3 stores complete RGB pixels in logical column order. MPVIEW4 stores
 * the same pixels in the MP1's native scanout order for one contiguous copy. */
struct mp_home_startup_geometry {unsigned row_heading,row_height;};
struct mp_home_raw_header {char magic[8];unsigned count,selected;int scroll;unsigned background_bytes,first,reserved;unsigned long long abi;};
#endif
