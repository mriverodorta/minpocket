/* SPDX-License-Identifier: GPL-2.0-only */
#include "../crc32.h"
#include <assert.h>
#include <stdio.h>
static uint32_t reference(const void *data,size_t size)
{const unsigned char*p=data;uint32_t c=~0u;while(size--){c^=*p++;for(unsigned i=0;i<8;i++)c=(c>>1)^(0xedb88320u&-(c&1u));}return ~c;}
int main(void)
{
 assert(mp_crc32_ieee(NULL,0)==0);
 assert(mp_crc32_ieee("123456789",9)==0xcbf43926u);
 unsigned char bytes[65544];uint32_t seed=0x627af002u;
 for(size_t i=0;i<sizeof bytes;i++){seed=seed*1664525u+1013904223u;bytes[i]=(unsigned char)(seed>>24);}
 for(unsigned offset=0;offset<8;offset++){
  for(size_t n=0;n<513;n++)assert(mp_crc32_ieee(bytes+offset,n)==reference(bytes+offset,n));
  assert(mp_crc32_ieee(bytes+offset,65536)==reference(bytes+offset,65536));
 }
 puts("IEEE CRC32 vectors, unaligned buffers and byte tails passed.");
 return 0;
}
