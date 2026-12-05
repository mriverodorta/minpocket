/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_CRC32_COMBINE_H
#define MINPOCKET_CRC32_COMBINE_H
#include <stdint.h>
#include <string.h>

/* Reflected IEEE CRC32, matching mp_crc32_ieee's initialized/finalized values.
 * This composes already checked corruption digests. It is not authentication. */
static inline uint32_t mp_crc32_matrix_apply(const uint32_t matrix[32],uint32_t value)
{
 uint32_t result=0;unsigned bit=0;
 while(value){if(value&1u)result^=matrix[bit];value>>=1;bit++;}
 return result;
}
static inline void mp_crc32_matrix_square(uint32_t result[32],const uint32_t matrix[32])
{for(unsigned bit=0;bit<32;bit++)result[bit]=mp_crc32_matrix_apply(matrix,matrix[bit]);}

/* Build the linear zero-byte shift once, then reuse it for equal-sized blocks.
 * Matrix columns are the images of the32basis vectors. Output is caller-owned. */
static inline void mp_crc32_ieee_shift_operator(uint64_t bytes,uint32_t result[32])
{
 uint32_t power[32],next[32];
 power[0]=UINT32_C(0xedb88320);
 for(unsigned bit=1;bit<32;bit++)power[bit]=UINT32_C(1)<<(bit-1);
 for(unsigned bit=0;bit<32;bit++)result[bit]=UINT32_C(1)<<bit;
 /* One bit -> two bits -> four bits -> one byte. */
 for(unsigned step=0;step<3;step++){mp_crc32_matrix_square(next,power);memcpy(power,next,sizeof power);}
 while(bytes){
  if(bytes&1u)for(unsigned bit=0;bit<32;bit++)result[bit]=mp_crc32_matrix_apply(power,result[bit]);
  bytes>>=1;
  if(bytes){mp_crc32_matrix_square(next,power);memcpy(power,next,sizeof power);}
 }
}
static inline uint32_t mp_crc32_ieee_combine(uint32_t first,uint32_t second,uint64_t second_bytes)
{
 if(!second_bytes)return first;
 uint32_t shift[32];mp_crc32_ieee_shift_operator(second_bytes,shift);
 return mp_crc32_matrix_apply(shift,first)^second;
}
#endif
