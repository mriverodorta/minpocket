/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_HOME_CACHE_POLICY_H
#define MP_HOME_CACHE_POLICY_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#include "sdk/include/minpocket-theme.h"
#include "sdk/include/minpocket-style.h"
struct mp_home_cache_policy {unsigned theme,font,icons,hints;uint64_t fingerprint;};
static inline void mp_home_cache_hash(uint64_t *hash,const void *bytes,size_t count){
 const unsigned char *p=bytes;while(count--)*hash=(*hash^*p++)*1099511628211ull;
}
static inline unsigned mp_home_cache_value(const char *root,const char *name,unsigned fallback,unsigned maximum){
 char path[1024],text[32],extra;unsigned value;snprintf(path,sizeof path,"%s/System/Settings/%s",root,name);
 FILE *f=fopen(path,"r");if(!f)return fallback;int ok=fgets(text,sizeof text,f)!=NULL;fclose(f);
 return ok&&sscanf(text,"%u %c",&value,&extra)==1&&value<=maximum?value:fallback;
}
static inline void mp_home_cache_stat(uint64_t *hash,const char *path){
 struct stat s;mp_home_cache_hash(hash,path,strlen(path));
 if(stat(path,&s)){unsigned absent=0;mp_home_cache_hash(hash,&absent,sizeof absent);return;}
 uint64_t fields[]={s.st_ino,s.st_size,s.st_mtim.tv_sec,s.st_mtim.tv_nsec};mp_home_cache_hash(hash,fields,sizeof fields);
}
static inline void mp_home_cache_tree(uint64_t *hash,const char *path,unsigned depth,unsigned *budget){
 if(!*budget)return;
 --*budget;mp_home_cache_stat(hash,path);
 if(!depth)return;
 struct stat st;if(lstat(path,&st)||!S_ISDIR(st.st_mode))return;
 DIR *d=opendir(path);if(!d)return;struct dirent *e;
 while(*budget&&(e=readdir(d))){if(e->d_name[0]=='.')continue;char child[1024];int n=snprintf(child,sizeof child,"%s/%s",path,e->d_name);if(n>0&&n<(int)sizeof child)mp_home_cache_tree(hash,child,depth-1,budget);}
 closedir(d);
}
/* Called only after Data is mounted, never on the first two refreshes. */
static inline struct mp_home_cache_policy mp_home_cache_settings(const char *root){
 struct mp_home_cache_policy p={
  .theme=mp_home_cache_value(root,"appearance-theme",0,MP_THEME_MAX-1),
  .font=mp_home_cache_value(root,"appearance-typeface",0,MP_STYLE_FONT_MAX-1),
  .icons=mp_home_cache_value(root,"appearance-icons",0,MP_STYLE_ICON_MAX-1),
  .hints=mp_home_cache_value(root,"appearance-button-hints",1,1),
  .fingerprint=14695981039346656037ull};
 unsigned values[]={p.theme,p.font,p.icons,p.hints,2};mp_home_cache_hash(&p.fingerprint,values,sizeof values);
 return p;
}
static inline struct mp_home_cache_policy mp_home_cache_policy(const char *root){
 struct mp_home_cache_policy p=mp_home_cache_settings(root);
 char path[1024];const char *files[]={"theme.mpt","layout.mpl","resources.mpr","theme.json"};
 for(unsigned i=0;i<sizeof files/sizeof *files;i++){snprintf(path,sizeof path,"%s/System/Themes/%u/%s",root,p.theme,files[i]);mp_home_cache_stat(&p.fingerprint,path);}
 snprintf(path,sizeof path,"%s/System/Themes/%u",root,p.theme);unsigned budget=2048;mp_home_cache_tree(&p.fingerprint,path,3,&budget);
 snprintf(path,sizeof path,"/usr/share/minpocket-themes/%u.mpl",p.theme);mp_home_cache_stat(&p.fingerprint,path);
 snprintf(path,sizeof path,"/usr/share/minpocket-themes/%u.mpt",p.theme);mp_home_cache_stat(&p.fingerprint,path);
 return p;
}
#endif
