/* SPDX-License-Identifier: GPL-2.0-only */
#include "../runtime-home.h"
#include "../sdk/include/minpocket-theme.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
static int valid(struct mp_home_disk_header *h){h->header_crc=0;h->header_crc=mp_crc32(h,sizeof *h);return mp_home_header_valid(h);}
int main(void){
 struct mp_home_disk_header h={.magic="MPHOME1",.version=1,.header_bytes=512,.compressed_bytes=1,.raw_bytes=1,.abi=MP_HOME_ABI};assert(valid(&h));
 struct mp_home_cache_theme theme={.magic="MPTVIEW1",.theme=4,.font=4,.icons=1,.hints=1,.fingerprint=42,.system="gbc"};
 memcpy(h.reserved+sizeof(struct mp_home_blocks),&theme,sizeof theme);assert(valid(&h));
 theme.theme=MP_THEME_MAX;memcpy(h.reserved+sizeof(struct mp_home_blocks),&theme,sizeof theme);assert(!valid(&h));
 theme.theme=4;theme.hints=2;memcpy(h.reserved+sizeof(struct mp_home_blocks),&theme,sizeof theme);assert(!valid(&h));
 theme.hints=1;memset(theme.system,'x',sizeof theme.system);memcpy(h.reserved+sizeof(struct mp_home_blocks),&theme,sizeof theme);assert(!valid(&h));
 puts("Home cache header: legacy compatibility, tagged cache and malformed metadata rejection passed");
}
