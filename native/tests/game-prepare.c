/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "game-prepare.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
static struct mp_game_prepare_stats stats(struct mp_game_prepare *p){struct mp_game_prepare_stats s;mp_game_prepare_stats(p,&s);return s;}
static void wait_jobs(struct mp_game_prepare *p,unsigned n){for(unsigned i=0;i<500&&stats(p).jobs<n;i++)usleep(10000);assert(stats(p).jobs==n);}
static void file(const char *p,off_t size){int fd=open(p,O_WRONLY|O_CREAT|O_TRUNC,0600);assert(fd>=0);assert(!ftruncate(fd,size));assert(write(fd,"fixture",7)==7);close(fd);}
static double ms(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000.0+t.tv_nsec/1000000.0;}
int main(void)
{
 char dir[]="/tmp/mp-game-prepare-XXXXXX";assert(mkdtemp(dir));char roms[768],gb[768],disc[768],core[768],rom[768],pbp[768],link[768];
 snprintf(roms,sizeof roms,"%s/Roms",dir);assert(!mkdir(roms,0700));snprintf(gb,sizeof gb,"%s/Roms/gb",dir);assert(!mkdir(gb,0700));snprintf(disc,sizeof disc,"%s/Roms/psx",dir);assert(!mkdir(disc,0700));
 snprintf(core,sizeof core,"%s/core.so",dir);snprintf(rom,sizeof rom,"%s/Roms/gb/test.gb",dir);snprintf(pbp,sizeof pbp,"%s/Roms/psx/test.pbp",dir);snprintf(link,sizeof link,"%s/Roms/gb/link.gb",dir);
 file(core,6*1024*1024);file(rom,12*1024*1024);file(pbp,12*1024*1024);assert(!symlink(rom,link));
 struct mp_game_prepare *p=mp_game_prepare_create(dir,dir);assert(p);
 /* A moving selection performs no reads before the settling period. */
 mp_game_prepare_select(p,"Roms/gb/test.gb",core);mp_game_prepare_select(p,NULL,NULL);usleep(100000);assert(!stats(p).jobs&&!stats(p).rom_bytes&&!stats(p).core_bytes);
 mp_game_prepare_select(p,"Roms/gb/test.gb",core);wait_jobs(p,1);struct mp_game_prepare_stats s=stats(p);assert(s.core_bytes==4*1024*1024&&s.rom_bytes==8*1024*1024&&!s.active);
 /* Repeated idle ticks do not repeat requests or I/O. */
 for(unsigned i=0;i<1000;i++)mp_game_prepare_select(p,"Roms/gb/test.gb",core);usleep(100000);assert(stats(p).jobs==1&&stats(p).rom_bytes==s.rom_bytes);
 /* Leaving and revisiting uses file identities instead of rereading. */
 mp_game_prepare_select(p,NULL,NULL);mp_game_prepare_select(p,"Roms/gb/test.gb",core);wait_jobs(p,2);assert(stats(p).cache_hits>=2&&stats(p).rom_bytes==s.rom_bytes);
 /* A changed file invalidates the identity cache. */
 file(rom,10000);mp_game_prepare_select(p,NULL,NULL);mp_game_prepare_select(p,"Roms/gb/test.gb",core);wait_jobs(p,3);assert(stats(p).rom_bytes==s.rom_bytes+10000);
 mp_game_prepare_select(p,"Roms/psx/test.pbp",core);wait_jobs(p,4);assert(stats(p).rom_bytes==s.rom_bytes+10000+1024*1024);
 uint64_t before=stats(p).rom_bytes;
 mp_game_prepare_select(p,"Roms/gb/link.gb",core);wait_jobs(p,5);assert(stats(p).rom_bytes==before);
 mp_game_prepare_select(p,"Roms/gb/missing.gb",core);wait_jobs(p,6);assert(stats(p).rom_bytes==before);
 mp_game_prepare_select(p,"Roms/gb/../../outside.gb",core);wait_jobs(p,7);assert(stats(p).rom_bytes==before);
 /* Unsupported entries cancel and teardown never waits for debounce. */
 mp_game_prepare_select(p,"not-a-game.txt",core);mp_game_prepare_select(p,"Roms/gb/test.gb",core);double start=ms();mp_game_prepare_destroy(p);assert(ms()-start<500);
 /* A resident package owns its cores; the OS can still hint content only. */
 p=mp_game_prepare_create(dir,dir);assert(p);mp_game_prepare_select(p,"Roms/gb/test.gb","");wait_jobs(p,1);assert(stats(p).core_bytes==0&&stats(p).rom_bytes==10000);mp_game_prepare_destroy(p);
 assert(!unlink(link)&&!unlink(rom)&&!unlink(pbp)&&!unlink(core)&&!rmdir(gb)&&!rmdir(disc)&&!rmdir(roms)&&!rmdir(dir));
 puts("game preparation: debounce, limits, idle, identity invalidation, cancellation and path checks passed");return 0;
}
