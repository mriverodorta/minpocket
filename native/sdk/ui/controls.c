/* SPDX-License-Identifier: GPL-2.0-only */
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include "../include/minpocket-controls.h"
#include "../../pixelarticons-font.generated.h"
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
static _Thread_local mp_ui_control_policy policy={0,400,80};
static _Thread_local int explicit_policy;
static _Thread_local uint64_t next_read;
void mp_ui_controls_configure(mp_ui_control_policy p)
{policy=mp_ui_controls_normalize(p);explicit_policy=1;}
mp_ui_control_policy mp_ui_controls_policy(void)
{
 if(explicit_policy)return policy;
 struct timespec ts;if(clock_gettime(CLOCK_MONOTONIC,&ts))return policy;
 uint64_t now=(uint64_t)ts.tv_sec*1000+ts.tv_nsec/1000000;if(now<next_read)return policy;next_read=now+250;
 int fd=open(MP_UI_CONTROLS_PATH,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return policy;
 struct stat st;char text[65]={0};ssize_t n=-1;
 if(!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==0&&st.st_size>0&&st.st_size<65)n=read(fd,text,64);
 close(fd);if(n<=0)return policy;
 unsigned format;mp_ui_control_policy p;char extra;
 if(sscanf(text,"%u %d %u %u %c",&format,&p.confirm_b,&p.delay_ms,&p.interval_ms,&extra)==4&&format==1){mp_ui_control_policy normalized=mp_ui_controls_normalize(p);if(normalized.confirm_b==p.confirm_b&&normalized.delay_ms==p.delay_ms&&normalized.interval_ms==p.interval_ms)policy=p;}
 return policy;
}
unsigned mp_ui_controls_code(unsigned code)
{return mp_ui_controls_policy().confirm_b&&(code==304||code==305)?code==304?305:304:code;}
const uint8_t *mp_ui_controls_confirm_glyph(void)
{return mp_ui_controls_policy().confirm_b?mp_icon_font_mp1_button_b_outline:mp_icon_font_mp1_button_a_outline;}
const uint8_t *mp_ui_controls_back_glyph(void)
{return mp_ui_controls_policy().confirm_b?mp_icon_font_mp1_button_a_outline:mp_icon_font_mp1_button_b_outline;}
const char *mp_ui_controls_confirm_label(void){return mp_ui_controls_policy().confirm_b?"B":"A";}
const char *mp_ui_controls_back_label(void){return mp_ui_controls_policy().confirm_b?"A":"B";}

#include "../include/minpocket-appearance.h"
static _Thread_local mp_ui_appearance_policy appearance_policy={1,0,1};
static _Thread_local int explicit_appearance;
static _Thread_local uint64_t appearance_next_read;
void mp_ui_appearance_configure(mp_ui_appearance_policy p)
{appearance_policy=(mp_ui_appearance_policy){!!p.animations,!!p.reduced_motion,!!p.button_hints};explicit_appearance=1;}
mp_ui_appearance_policy mp_ui_appearance(void)
{
 if(explicit_appearance)return appearance_policy;
 struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t))return appearance_policy;
 uint64_t now=(uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;if(now<appearance_next_read)return appearance_policy;appearance_next_read=now+250;
 int fd=open(MP_UI_APPEARANCE_PATH,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return appearance_policy;
 struct stat st;char text[65]={0};ssize_t n=-1;if(!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==0&&!(st.st_mode&0022)&&st.st_size>0&&st.st_size<65)n=read(fd,text,64);close(fd);
 int version;mp_ui_appearance_policy p;char extra;
 if(n>0&&sscanf(text,"%d %d %d %d %c",&version,&p.animations,&p.reduced_motion,&p.button_hints,&extra)==4&&version==1&&(unsigned)p.animations<=1&&(unsigned)p.reduced_motion<=1&&(unsigned)p.button_hints<=1)appearance_policy=p;
 return appearance_policy;
}
unsigned mp_ui_appearance_duration(unsigned ms,int spatial)
{mp_ui_appearance_policy p=mp_ui_appearance();return p.animations&&(!spatial||!p.reduced_motion)?ms:0;}
int mp_ui_button_hints(void){return mp_ui_appearance().button_hints;}
