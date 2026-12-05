/* SPDX-License-Identifier: GPL-2.0-only */
#define _LARGEFILE64_SOURCE
#include "../crc32.h"
#include "../crc32-combine.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <zlib.h>
static uint32_t random_state=UINT32_C(0x31fd249b);
static uint32_t next(void)
{random_state^=random_state<<13;random_state^=random_state>>17;random_state^=random_state<<5;return random_state;}
int main(void)
{
 const char *vector="123456789";
 for(size_t split=0;split<=9;split++){
  uint32_t a=mp_crc32_ieee(vector,split),b=mp_crc32_ieee(vector+split,9-split);
  assert(mp_crc32_ieee_combine(a,b,9-split)==UINT32_C(0xcbf43926));
 }
 assert(mp_crc32_ieee_combine(123,456,0)==123);
 size_t capacity=2u*1024u*1024u+37u;unsigned char *data=malloc(capacity);assert(data);
 for(size_t i=0;i<capacity;i++)data[i]=(unsigned char)next();
 for(unsigned test=0;test<256;test++){
  size_t bytes=test==0?capacity:next()%capacity;
  uint32_t whole=mp_crc32_ieee(data,bytes),combined=0;
  assert(whole==(uint32_t)crc32(0,data,(uInt)bytes));
  size_t at=0;
  while(at<bytes){size_t n=1u+next()%65537u;if(n>bytes-at)n=bytes-at;
   uint32_t block=mp_crc32_ieee(data+at,n);
   combined=mp_crc32_ieee_combine(combined,block,n);at+=n;
  }
  assert(combined==whole);
 }
 /* Independent zlib oracle covers large shift counts without allocating or
  * claiming to have read imaginary multi-exabyte buffers. */
 const uint64_t lengths[]={1,7,8,255,256,65535,65536,1048576,UINT32_MAX,
  UINT64_C(1)<<32,UINT64_C(1)<<40,(UINT64_C(1)<<63)-1};
 for(unsigned i=0;i<sizeof lengths/sizeof *lengths;i++)for(unsigned test=0;test<8;test++){
  uint32_t a=next(),b=next(),op[32];mp_crc32_ieee_shift_operator(lengths[i],op);
  uint32_t actual=mp_crc32_ieee_combine(a,b,lengths[i]);
  assert(actual==(uint32_t)crc32_combine64(a,b,(z_off64_t)lengths[i]));
  assert(actual==(mp_crc32_matrix_apply(op,a)^b));
 }
 /* Full uint64 lengths obey operator composition without an overflowing sum. */
 uint32_t first[32],second[32],joined[32];uint64_t a=(UINT64_C(1)<<63),b=(UINT64_C(1)<<62)+17;
 mp_crc32_ieee_shift_operator(a,first);mp_crc32_ieee_shift_operator(b,second);mp_crc32_ieee_shift_operator(a+b,joined);
 for(unsigned bit=0;bit<32;bit++)assert(mp_crc32_matrix_apply(second,first[bit])==joined[bit]);
 free(data);puts("CRC composition: IEEE vectors,256random actual partitions,96independent zlib large-length checks and full-width operator composition passed.");return 0;
}
