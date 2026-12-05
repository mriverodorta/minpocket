/* SPDX-License-Identifier: GPL-2.0-only */
#define _POSIX_C_SOURCE 200809L
#include "../home-cache-policy.h"
#include <assert.h>
#include <stdlib.h>
#include <unistd.h>
static void setting(const char *root,const char *name,const char *value){char path[512];snprintf(path,sizeof path,"%s/System/Settings/%s",root,name);FILE *f=fopen(path,"w");assert(f);assert(fputs(value,f)>=0);assert(!fclose(f));}
int main(void){
 char root[]="/tmp/mp-home-policy-XXXXXX";assert(mkdtemp(root));char path[512];
 snprintf(path,sizeof path,"%s/System",root);assert(!mkdir(path,0700));snprintf(path,sizeof path,"%s/System/Settings",root);assert(!mkdir(path,0700));
 struct mp_home_cache_policy p=mp_home_cache_policy(root);assert(!p.theme&&!p.font&&!p.icons&&p.hints==1);
 const char *names[]={"appearance-theme","appearance-typeface","appearance-icons","appearance-button-hints"};
 const char *values[]={"4\n","4\n","1\n","0\n"};
 for(unsigned i=0;i<4;i++){setting(root,names[i],values[i]);struct mp_home_cache_policy next=mp_home_cache_policy(root);assert(p.fingerprint!=next.fingerprint);p=next;assert(mp_home_cache_policy(root).fingerprint==p.fingerprint);}
 assert(p.theme==4&&p.font==4&&p.icons==1&&!p.hints);
 setting(root,names[0],"999999\n");assert(!mp_home_cache_policy(root).theme);setting(root,names[0],"4 trailing\n");assert(!mp_home_cache_policy(root).theme);
 setting(root,names[0],"4\n");assert(mp_home_cache_policy(root).fingerprint==p.fingerprint);
 snprintf(path,sizeof path,"%s/System/Themes",root);assert(!mkdir(path,0700));snprintf(path,sizeof path,"%s/System/Themes/4",root);assert(!mkdir(path,0700));
 p=mp_home_cache_policy(root);snprintf(path,sizeof path,"%s/System/Themes/4/layout.mpl",root);FILE *f=fopen(path,"w");assert(f);fputs("synthetic layout",f);fclose(f);assert(mp_home_cache_policy(root).fingerprint!=p.fingerprint);unlink(path);
 snprintf(path,sizeof path,"%s/System/Themes/4",root);rmdir(path);snprintf(path,sizeof path,"%s/System/Themes",root);rmdir(path);
 for(unsigned i=0;i<4;i++){snprintf(path,sizeof path,"%s/System/Settings/%s",root,names[i]);unlink(path);}snprintf(path,sizeof path,"%s/System/Settings",root);rmdir(path);snprintf(path,sizeof path,"%s/System",root);rmdir(path);rmdir(root);
 puts("Home cache policy: theme, font, icons, hints, invalid values and layout changes passed");
}
