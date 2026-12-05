/* SPDX-License-Identifier: GPL-2.0-only */
#define MP_LIBRARY_TOOL
#define main mp_library_tool_main
#include "../runtime-home.c"
#undef main
#include <assert.h>
int main(void){
 struct mp_home_disk_header h={.magic="MPHOME1",.version=1,.header_bytes=512,.compressed_bytes=1024,.raw_bytes=960*720*4,.crc=123,.generation=77,.abi=MP_HOME_ABI};
 struct mp_home_cache_resume marker={.magic="MPRSUM1"};memcpy(h.reserved+sizeof(struct mp_home_blocks)+sizeof(struct mp_home_cache_theme),&marker,sizeof marker);h.header_crc=mp_crc32(&h,sizeof h);assert(mp_home_header_valid(&h));struct mp_home_disk_header prior=h;
 assert(clear_resume_header(&h)==1&&mp_home_header_valid(&h));assert(h.generation==77&&h.crc==123&&h.compressed_bytes==1024);
 prior.header_crc=h.header_crc;memset(prior.reserved+sizeof(struct mp_home_blocks)+sizeof(struct mp_home_cache_theme),0,sizeof marker);assert(!memcmp(&prior,&h,sizeof h));prior=h;assert(!clear_resume_header(&h)&&!memcmp(&prior,&h,sizeof h));h.header_crc^=1;prior=h;assert(!clear_resume_header(&h)&&!memcmp(&prior,&h,sizeof h));
 puts("Resume cache marker: guarded clear preserves compressed data, generation and unrelated metadata; invalid headers stay unchanged.");return 0;
}
