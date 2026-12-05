// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_ASSET_CODEC_H
#define MP_ASSET_CODEC_H
#include <stddef.h>
#include <stdint.h>
/* Exact palette construction for prepared artwork. Returns the color count,
 * or zero when more than 256 colors are needed. No quantization is performed.
 * The caller provides count index bytes and 256 palette entries. */
unsigned mp_asset_index(const uint32_t *pixels,size_t count,uint32_t palette[256],uint8_t *indices);
/* Preparation only: adaptive 256-color RGB palette, exact when possible.
 * max_mse bounds mean squared error per channel in 8-bit RGB units.
 * Returns zero on allocation failure, invalid input or excessive error.
 * Neither success nor failure modifies the source pixels. */
unsigned mp_asset_palette(const uint32_t *pixels,size_t count,uint32_t palette[256],uint8_t *indices,unsigned max_mse);
struct mp_asset_blocks {
 unsigned count;
 struct {unsigned compressed_bytes,raw_bytes;} block[4];
};
/* Preparation only: four independent HC12 dictionaries for >=1 MiB, otherwise
 * one. Thread limits fall back to the same deterministic blocks sequentially. */
int mp_asset_compress(const void *,size_t,void *,size_t,struct mp_asset_blocks *);
/* Validate every extent before allocating workers or accessing a block. */
int mp_asset_decompress(const void *,size_t,void *,size_t,const struct mp_asset_blocks *);
#endif
