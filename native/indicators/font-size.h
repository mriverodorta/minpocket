// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_FONT_SIZE_INDICATOR_H
#define MP_FONT_SIZE_INDICATOR_H
#include "../status-indicator.h"
struct mp_font_size_indicator {
 unsigned height,cached_height,width;int visible;uint64_t visibility_ms,revision;
 char key[3],cached_key[3];
 uint8_t pixels[128*30];
};
void mp_font_size_update(struct mp_font_size_indicator *,unsigned height,int visible,uint64_t now_ms);
void mp_font_size_update_key(struct mp_font_size_indicator *,const char *key,unsigned height,int visible,uint64_t now_ms);
extern const struct mp_status_indicator_ops mp_font_size_indicator_ops;
#endif
