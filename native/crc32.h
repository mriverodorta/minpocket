/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_CRC32_H
#define MINPOCKET_CRC32_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#if defined(__aarch64__)
/* MinPocket's fixed Cortex-A55 target supports IEEE CRC32 instructions. */
__attribute__((target("+crc")))
static inline uint32_t mp_crc32_ieee(const void *data,size_t size)
{
 const unsigned char *p=data;uint32_t c=~0u;
 while(size>=8){uint64_t value;memcpy(&value,p,8);__asm__("crc32x %w0, %w0, %x1":"+r"(c):"r"(value));p+=8;size-=8;}
 while(size--){unsigned value=*p++;__asm__("crc32b %w0, %w0, %w1":"+r"(c):"r"(value));}
 return ~c;
}
#else
static inline uint32_t mp_crc32_ieee(const void *data,size_t size)
{
 uint32_t table[256];
 for(unsigned i=0;i<256;i++){uint32_t c=i;for(unsigned j=0;j<8;j++)c=(c>>1)^(0xedb88320u&-(c&1u));table[i]=c;}
 const unsigned char *p=data;uint32_t c=~0u;
 while(size--)c=table[(c^*p++)&255]^(c>>8);
 return ~c;
}
#endif
#endif
