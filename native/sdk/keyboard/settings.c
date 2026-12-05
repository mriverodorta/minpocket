/* SPDX-License-Identifier: GPL-2.0-only */
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include "../include/minpocket-keyboard-settings.h"
#include "../../button-prompts-extended.h"
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
static const int keys[]={MP_KB_X,MP_KB_Y,MP_KB_L,MP_KB_R,MP_KB_L2,MP_KB_R2,MP_KB_START};
static const char *const labels[]={"X","Y","L","R","L2","R2","Start"};
static const char *const names[]={"Delete","Cut selection","Previous layout","Next layout","Text focus / selection","Space","Accept / next field"};
static const uint8_t *const glyphs[]={mp_icon_font_mp1_button_x_outline,mp_icon_font_mp1_button_y_outline,mp_icon_font_mp1_button_l1_outline,mp_icon_font_mp1_button_r1_outline,mp_icon_font_mp1_button_l2_outline,mp_icon_font_mp1_button_r2_outline,mp_icon_font_mp1_button_start_outline};
int mp_keyboard_settings_decode(unsigned packed,mp_keyboard_settings *out)
{
 mp_keyboard_settings p;unsigned seen=0;
 for(unsigned i=0;i<MP_KS_COUNT;i++){p.button[i]=packed%MP_KS_COUNT;packed/=MP_KS_COUNT;if(seen&(1u<<p.button[i]))return -1;seen|=1u<<p.button[i];}
 if(packed||!out)return -1;
 *out=p;return 0;
}
unsigned mp_keyboard_settings_encode(const mp_keyboard_settings *p)
{
 unsigned packed=0,factor=1,seen=0;if(!p)return MP_KEYBOARD_BINDINGS_DEFAULT;
 for(unsigned i=0;i<MP_KS_COUNT;i++){if(p->button[i]>=MP_KS_COUNT||(seen&(1u<<p->button[i])))return MP_KEYBOARD_BINDINGS_DEFAULT;seen|=1u<<p->button[i];packed+=p->button[i]*factor;factor*=MP_KS_COUNT;}return packed;
}
unsigned mp_keyboard_settings_swap(unsigned packed,unsigned action,unsigned button)
{
 mp_keyboard_settings p;if(mp_keyboard_settings_decode(packed,&p))mp_keyboard_settings_decode(MP_KEYBOARD_BINDINGS_DEFAULT,&p);
 if(action>=MP_KS_COUNT||button>=MP_KS_COUNT)return mp_keyboard_settings_encode(&p);
 for(unsigned i=0;i<MP_KS_COUNT;i++)if(p.button[i]==button){p.button[i]=p.button[action];break;}
 p.button[action]=button;return mp_keyboard_settings_encode(&p);
}
static _Thread_local unsigned current=MP_KEYBOARD_BINDINGS_DEFAULT;
static _Thread_local int explicit_config;
static _Thread_local uint64_t next_read;
void mp_keyboard_settings_configure(unsigned packed){mp_keyboard_settings p;current=mp_keyboard_settings_decode(packed,&p)?MP_KEYBOARD_BINDINGS_DEFAULT:packed;explicit_config=1;}
mp_keyboard_settings mp_keyboard_settings_read(void)
{
 struct timespec ts;mp_keyboard_settings p;
 if(!explicit_config&&!clock_gettime(CLOCK_MONOTONIC,&ts)){
  uint64_t now=(uint64_t)ts.tv_sec*1000+ts.tv_nsec/1000000;
  if(now>=next_read){next_read=now+250;int fd=open(MP_KEYBOARD_SETTINGS_PATH,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd>=0){struct stat st;char b[64]={0},extra;unsigned format,packed;ssize_t n=-1;if(!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==0&&st.st_size>0&&st.st_size<64)n=read(fd,b,63);close(fd);if(n>0&&sscanf(b,"%u %u %c",&format,&packed,&extra)==2&&format==1&&!mp_keyboard_settings_decode(packed,&p))current=packed;}}
 }
 mp_keyboard_settings_decode(current,&p);return p;
}
const char *mp_keyboard_shortcut_name(unsigned action){return action<MP_KS_COUNT?names[action]:"";}
const char *mp_keyboard_shortcut_label(const mp_keyboard_settings *p,unsigned action){return p&&action<MP_KS_COUNT&&p->button[action]<MP_KS_COUNT?labels[p->button[action]]:"";}
const uint8_t *mp_keyboard_shortcut_glyph(const mp_keyboard_settings *p,unsigned action){return p&&action<MP_KS_COUNT&&p->button[action]<MP_KS_COUNT?glyphs[p->button[action]]:NULL;}
int mp_keyboard_settings_key(const mp_keyboard_settings *p,int key){if(p)for(unsigned i=0;i<MP_KS_COUNT;i++)if(p->button[i]<MP_KS_COUNT&&keys[p->button[i]]==key)return keys[i];return key;}
