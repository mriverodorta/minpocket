/* SPDX-License-Identifier: GPL-2.0-only */
#define _POSIX_C_SOURCE 200809L
#include "../include/minpocket-theme.h"
#include <assert.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#define POLICY "/tmp/minpocket-test-theme-policy"
static void write_policy(const char *text,unsigned mode){unlink(POLICY);FILE *f=fopen(POLICY,"w");assert(f&&fputs(text,f)>=0&&!fclose(f));assert(!chmod(POLICY,mode));struct timespec t={0,260000000};nanosleep(&t,NULL);}
int main(void){
 assert(geteuid()==0);unlink(POLICY);assert(mp_theme_get()->id==0);
 write_policy("1 1\n",0600);assert(mp_theme_refresh()==1&&mp_theme_get()->id==1);uint64_t g=mp_theme_generation();
 write_policy("1 2\n",0666);assert(!mp_theme_refresh()&&mp_theme_generation()==g);
 write_policy("1 16\n",0600);assert(!mp_theme_refresh()&&mp_theme_get()->id==1);
 write_policy("2 2 extra\n",0600);assert(!mp_theme_refresh()&&mp_theme_get()->id==1);
 unlink(POLICY);assert(!symlink("/src/native/themes/1.json",POLICY));struct timespec t={0,260000000};nanosleep(&t,NULL);assert(!mp_theme_refresh());
 write_policy("1 2\n",0600);assert(mp_theme_refresh()==1&&mp_theme_get()->id==2);
 assert(!mp_theme_configure(3));write_policy("1 0\n",0600);assert(!mp_theme_refresh()&&mp_theme_get()->id==3);unlink(POLICY);
 puts("Theme policy: root publication, permissions, malformed policy, unavailable ID, symlink and explicit preview isolation passed.");return 0;
}
