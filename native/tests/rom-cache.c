// SPDX-License-Identifier: GPL-2.0-only
/* Host test for native/rom-cache.h (eMMC todo 7.1). Linux only (st_mtim, utimensat).
 *   cc -O2 -Wall -Wextra -Werror -Inative native/tests/rom-cache.c -o /tmp/rom-cache && /tmp/rom-cache */
#define _GNU_SOURCE
#include "rom-cache.h"
#include "crc32.h"
#include <assert.h>
#include <stdarg.h>

static char root[64];

static void put(const char *rel,const char *text)
{
 char path[PATH_MAX];snprintf(path,sizeof path,"%s/%s",root,rel);
 for(char *p=path+strlen(root)+1;(p=strchr(p,'/'));p++){*p=0;(void)mkdir(path,0755);*p='/';}
 FILE *f=fopen(path,"w");assert(f);fputs(text,f);assert(!fclose(f));
}

static int same(const char *a,const char *b)
{
 char x[4096],y[4096];FILE *f=fopen(a,"r"),*g=fopen(b,"r");if(!f||!g)return 0;
 size_t n=fread(x,1,sizeof x,f),m=fread(y,1,sizeof y,g);fclose(f);fclose(g);
 return n==m&&!memcmp(x,y,n);
}

static void cached_path(const struct mp_rom_cache_entry *e,unsigned i,char *out)
{ char name[16];snprintf(name,sizeof name,"%u",i);assert(!mp_rom_cache_path(out,PATH_MAX,root,e->dir,name)); }

static int has(char (*m)[MP_ROM_CACHE_PATH],int n,const char *path)
{ for(int i=0;i<n;i++)if(!strcmp(m[i],path))return 1; return 0; }

static void set_mtime(const char *rel,long long sec)
{
 char path[PATH_MAX];snprintf(path,sizeof path,"%s/%s",root,rel);
 struct timespec t[2]={{sec,0},{sec,123456789}};assert(!utimensat(AT_FDCWD,path,t,0));
}

int main(void)
{
 snprintf(root,sizeof root,"%s","/tmp/mp-rom-cache-XXXXXX");assert(mkdtemp(root));

 /* safe paths */
 assert(mp_rom_cache_safe("Roms/gba/A.gba")&&mp_rom_cache_safe("Bios/scph5501.bin"));
 assert(!mp_rom_cache_safe("/Roms/a")&&!mp_rom_cache_safe("Roms/../Bios/x")&&!mp_rom_cache_safe("Roms/./a"));
 assert(!mp_rom_cache_safe("Saves/a.srm")&&!mp_rom_cache_safe("Roms//a")&&!mp_rom_cache_safe("Roms/a\tb"));

 /* members: m3u -> two cues -> their tracks, plus the PSX BIOS files that exist; no duplicates */
 put("Roms/psx/Game (Disc 1).bin","disc-one");put("Roms/psx/Game (Disc 2).bin","disc-two");
 put("Roms/psx/Game (Disc 1).cue","FILE \"Game (Disc 1).bin\" BINARY\r\n  TRACK 01 MODE2/2352\r\n");
 put("Roms/psx/Game (Disc 2).cue","\xef\xbb\xbf" "FILE \"Game (Disc 2).bin\" BINARY\n");
 put("Roms/psx/Game.m3u","# discs\nGame (Disc 1).cue\nGame (Disc 2).cue\nGame (Disc 1).cue\n");
 put("Bios/scph5501.bin","bios");put("Bios/gba_bios.bin","gba-bios");
 static char members[MP_ROM_CACHE_MAX_FILES][MP_ROM_CACHE_PATH];
 int n=mp_rom_cache_members(root,"Roms/psx/Game.m3u",members,MP_ROM_CACHE_MAX_FILES);
 assert(n==6);
 assert(!strcmp(members[0],"Roms/psx/Game.m3u")&&has(members,n,"Roms/psx/Game (Disc 1).cue")&&has(members,n,"Roms/psx/Game (Disc 2).bin"));
 assert(has(members,n,"Bios/scph5501.bin")&&!has(members,n,"Bios/gba_bios.bin"));
 /* a cue naming a path outside Roms/ or a Windows path is refused */
 put("Roms/psx/Bad.cue","FILE \"../../Saves/x.bin\" BINARY\n");
 assert(mp_rom_cache_members(root,"Roms/psx/Bad.cue",members,MP_ROM_CACHE_MAX_FILES)<0);
 put("Roms/psx/Win.cue","FILE \"sub\\x.bin\" BINARY\n");
 assert(mp_rom_cache_members(root,"Roms/psx/Win.cue",members,MP_ROM_CACHE_MAX_FILES)<0);
 /* a game without BIOS needs only itself */
 put("Roms/gb/Cart.gb","cart");
 assert(mp_rom_cache_members(root,"Roms/gb/Cart.gb",members,MP_ROM_CACHE_MAX_FILES)==1);

 /* add: copies, keeps the original times, records CRC-32 of the bytes */
 set_mtime("Roms/psx/Game (Disc 1).bin",1700000000);
 assert(mp_rom_cache_add(root,"Roms/psx/Game.m3u",100,0x1234abcd)==1);
 struct mp_rom_cache_entry e;assert(mp_rom_cache_lookup(root,"Roms/psx/Game.m3u",1,&e)==1);
 assert(e.count==6&&e.serial==0x1234abcd&&e.last_played==100);
 for(unsigned i=0;i<e.count;i++){
  char card[PATH_MAX],cached[PATH_MAX];struct stat a,b;snprintf(card,sizeof card,"%s/%s",root,e.files[i].path);cached_path(&e,i,cached);
  assert(same(card,cached)&&!stat(card,&a)&&!stat(cached,&b));
  assert(a.st_mtim.tv_sec==b.st_mtim.tv_sec&&a.st_mtim.tv_nsec==b.st_mtim.tv_nsec&&(b.st_mode&0222)==0);
 }
 for(unsigned i=0;i<e.count;i++)if(!strcmp(e.files[i].path,"Roms/psx/Game (Disc 1).bin")){
  assert(e.files[i].crc==mp_crc32_ieee("disc-one",8)&&e.files[i].crc==mp_rom_cache_crc(0,(const unsigned char *)"disc-one",8)&&e.files[i].mtime_sec==1700000000&&e.files[i].mtime_nsec==123456789);}
 /* adding again only refreshes last played */
 assert(mp_rom_cache_add(root,"Roms/psx/Game.m3u",150,0x1234abcd)==0);
 assert(mp_rom_cache_lookup(root,"Roms/psx/Game.m3u",1,&e)==1&&e.last_played==150);

 /* card absent: the cached copy is used even when the card file is gone */
 put("Roms/gba/Kept.gba","kept");assert(mp_rom_cache_add(root,"Roms/gba/Kept.gba",160,0)==1);
 char path[PATH_MAX];snprintf(path,sizeof path,"%s/Roms/gba/Kept.gba",root);assert(!unlink(path));
 assert(mp_rom_cache_lookup(root,"Roms/gba/Kept.gba",0,&e)==1&&e.count==2);   /* ROM + gba_bios.bin */
 /* card back but the file is different (or gone): the entry and its copies are dropped */
 assert(mp_rom_cache_lookup(root,"Roms/gba/Kept.gba",1,&e)==0);
 char dir[PATH_MAX];char gone[24];mp_rom_cache_dirname("Roms/gba/Kept.gba",gone);
 assert(!mp_rom_cache_path(dir,sizeof dir,root,gone,NULL)&&access(dir,F_OK)&&errno==ENOENT);
 /* changed on the card (same size, new mtime) is stale too */
 set_mtime("Roms/psx/Game (Disc 2).bin",1700000500);
 assert(mp_rom_cache_lookup(root,"Roms/psx/Game.m3u",1,&e)==0);

 /* LRU: six games, five slots; the least recently played goes */
 for(int i=0;i<6;i++){char rel[64],text[16];snprintf(rel,sizeof rel,"Roms/gb/G%d.gb",i);snprintf(text,sizeof text,"game-%d",i);put(rel,text);
  assert(mp_rom_cache_add(root,rel,1000+i,0)==1);}
 assert(mp_rom_cache_lookup(root,"Roms/gb/G0.gb",1,&e)==0);
 for(int i=1;i<6;i++){char rel[64];snprintf(rel,sizeof rel,"Roms/gb/G%d.gb",i);assert(mp_rom_cache_lookup(root,rel,1,&e)==1);}
 /* playing G1 again makes G2 the oldest */
 assert(mp_rom_cache_add(root,"Roms/gb/G1.gb",2000,0)==0);
 put("Roms/gb/G6.gb","game-6");assert(mp_rom_cache_add(root,"Roms/gb/G6.gb",2001,0)==1);
 assert(mp_rom_cache_lookup(root,"Roms/gb/G2.gb",1,&e)==0&&mp_rom_cache_lookup(root,"Roms/gb/G1.gb",1,&e)==1);
 /* Clock set back (the MP1 RTC ran 11 days ahead, then was corrected): games played now still count as the most
  * recent, so a game stamped while the clock ran ahead leaves first instead of staying forever. */
 assert(mp_rom_cache_add(root,"Roms/gb/G3.gb",900000,0)==0);                 /* played while the clock ran ahead */
 assert(mp_rom_cache_add(root,"Roms/gb/G4.gb",2002,0)==0&&mp_rom_cache_add(root,"Roms/gb/G5.gb",2003,0)==0&&
        mp_rom_cache_add(root,"Roms/gb/G6.gb",2004,0)==0&&mp_rom_cache_add(root,"Roms/gb/G1.gb",2005,0)==0);
 assert(mp_rom_cache_lookup(root,"Roms/gb/G1.gb",1,&e)==1&&e.last_played>900000);
 put("Roms/gb/G7.gb","game-7");assert(mp_rom_cache_add(root,"Roms/gb/G7.gb",2006,0)==1);
 assert(mp_rom_cache_lookup(root,"Roms/gb/G3.gb",1,&e)==0&&mp_rom_cache_lookup(root,"Roms/gb/G4.gb",1,&e)==1);

 /* too big for the cache: refused before any copy (sparse file) */
 snprintf(path,sizeof path,"%s/Roms/psx/Huge.bin",root);int fd=open(path,O_WRONLY|O_CREAT,0644);assert(fd>=0);
 assert(!ftruncate(fd,(off_t)MP_ROM_CACHE_MAX_BYTES+1));close(fd);
 assert(mp_rom_cache_add(root,"Roms/psx/Huge.bin",3000,0)<0);
 assert(mp_rom_cache_lookup(root,"Roms/gb/G6.gb",1,&e)==1);   /* nothing evicted */
 assert(mp_rom_cache_add(root,"Saves/x.srm",3000,0)<0&&mp_rom_cache_add(root,"Roms/../x",3000,0)<0);

 /* prune: unknown entry directories go, valid entries stay */
 char stray[PATH_MAX];assert(!mp_rom_cache_path(stray,sizeof stray,root,"g-0000000000000000",NULL)&&!mkdir(stray,0711));
 struct mp_rom_cache c;assert(!mp_rom_cache_load(root,&c));unsigned before=c.count;
 (void)mp_rom_cache_prune(root,&c,1);assert(c.count==before&&access(stray,F_OK));

 /* damaged index: load fails and starts empty */
 char index[PATH_MAX];assert(!mp_rom_cache_path(index,sizeof index,root,"index",NULL));
 FILE *f=fopen(index,"w");fputs("MPRC1\nG\tRoms/gb/x.gb\tg-1\t1\t0\t2\nF\tRoms/gb/x.gb\t1\t1\t1\t0\n",f);fclose(f);
 assert(mp_rom_cache_load(root,&c)<0&&c.count==0);
 f=fopen(index,"w");fputs("MPRC1\nG\tRoms/gb/x.gb\tg-1\t1\t0\t1\nF\t../etc/passwd\t1\t1\t1\t0\n",f);fclose(f);
 assert(mp_rom_cache_load(root,&c)<0&&c.count==0);

 /* copy requests: deduplicated, unsafe paths refused, removed one by one, file gone when empty */
 char rom[MP_ROM_CACHE_PATH],pending[PATH_MAX];assert(!mp_rom_cache_path(pending,sizeof pending,root,"pending",NULL));
 assert(!mp_rom_cache_pending_next(root,rom));
 assert(!mp_rom_cache_request(root,"Roms/gb/G3.gb")&&!mp_rom_cache_request(root,"Roms/gb/G4.gb")&&!mp_rom_cache_request(root,"Roms/gb/G3.gb"));
 assert(mp_rom_cache_request(root,"Bios/x.bin")<0&&mp_rom_cache_request(root,"Roms/../x")<0);
 assert(mp_rom_cache_pending_next(root,rom)&&!strcmp(rom,"Roms/gb/G3.gb"));
 assert(!mp_rom_cache_pending_done(root,"Roms/gb/G3.gb")&&mp_rom_cache_pending_next(root,rom)&&!strcmp(rom,"Roms/gb/G4.gb"));
 assert(!mp_rom_cache_pending_done(root,"Roms/gb/G4.gb")&&!mp_rom_cache_pending_next(root,rom)&&access(pending,F_OK));
 f=fopen(pending,"w");fputs("../bad\nRoms/gb/G5.gb\n",f);fclose(f);
 assert(mp_rom_cache_pending_next(root,rom)&&!strcmp(rom,"Roms/gb/G5.gb"));
 assert(!mp_rom_cache_pending_done(root,"Roms/gb/G5.gb")&&access(pending,F_OK));

 char command[PATH_MAX+16];snprintf(command,sizeof command,"rm -rf '%s'",root);assert(!system(command));
 puts("rom-cache: members, copy, validation, LRU, limits, prune, damaged index and requests passed");
 return 0;
}
