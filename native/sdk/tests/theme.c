/* SPDX-License-Identifier: GPL-2.0-only */
#define _POSIX_C_SOURCE 200809L
#include "../include/minpocket-theme.h"
#include "../include/minpocket-style.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifndef MP_THEME_ASSET_ROOT
#define MP_THEME_ASSET_ROOT "/usr/share/minpocket-themes"
#endif
static void save(const char *path,const unsigned char *data,size_t n,mode_t mode){FILE *f=fopen(path,"wb");assert(f&&fwrite(data,1,n,f)==n&&!fclose(f));assert(!chmod(path,mode));}
int main(void){
 assert(!mp_theme_configure(0));assert(mp_theme_get()->id==0&&mp_theme_metric(MP_TM_HOME_LAYOUT)==0);assert(mp_theme_count()==4);
 mp_style_selection style=mp_style_get();
 for(unsigned i=0;i<4;i++){
  assert(mp_theme_at(i)==i&&!mp_theme_configure(i));assert(mp_theme_get()->id==i&&mp_theme_metric(MP_TM_HOME_LAYOUT)==i);
  assert(mp_theme_color(MP_TC_TEXT)!=mp_theme_color(MP_TC_BACKGROUND));assert(strlen(mp_theme_name(i)));
  assert(mp_style_get().font==style.font&&mp_style_get().icons==style.icons);
  uint64_t g=mp_theme_generation();assert(mp_theme_configure(16)==-1&&g==mp_theme_generation());assert(mp_theme_configure(15)==-1&&g==mp_theme_generation());
 }
 unsigned char data[240];FILE *f=fopen(MP_THEME_ASSET_ROOT "/1.mpt","rb");assert(f&&fread(data,1,sizeof data,f)==sizeof data&&!fclose(f));
 char temp[]="/tmp/mp-theme-test.XXXXXX";int fd=mkstemp(temp);assert(fd>=0);close(fd);mp_theme_profile p,unchanged;
 save(temp,data,sizeof data,0600);assert(!mp_theme_read_file(temp,&p)&&p.id==1);unchanged=p;
 data[88]^=1;save(temp,data,sizeof data,0600);assert(mp_theme_read_file(temp,&p)==-1&&!memcmp(&p,&unchanged,sizeof p));data[88]^=1;
 save(temp,data,sizeof data-1,0600);assert(mp_theme_read_file(temp,&p)==-1);
 save(temp,data,sizeof data,0666);assert(mp_theme_read_file(temp,&p)==-1);
 char link[128];snprintf(link,sizeof link,"%s-link",temp);assert(!symlink(temp,link));assert(mp_theme_read_file(link,&p)==-1);unlink(link);unlink(temp);
 assert(!mp_theme_configure(0));puts("Themes: four profiles, independent styles, bounds, CRC, truncation, permissions, symlink rejection and last-valid fallback passed.");return 0;
}
