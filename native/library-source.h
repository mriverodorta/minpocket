/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_LIBRARY_SOURCE_H
#define MP_LIBRARY_SOURCE_H
/* eMMC todo 7.2/7.3: when does the persistent library index (System/Library/catalog.mpl on `data`) need an SD
 * rescan, and is the games card there at all? Design: docs/superpowers/plans/2026-12-02-emmc-games-library-design.md.
 *
 * The games card is mounted read-only (todo 2.3); its contents change only (a) through a File Manager write window
 * (`minpocket-library storage games-writable`, which bumps the persistent generation below), or (b) elsewhere, while
 * the card is out of the device. The source signature therefore combines the card's exFAT volume serial, the write
 * generation and the modification times of the ROM folders (two levels: Roms/ and Roms/<system>/, where adding or
 * removing a game changes a folder's time). An unchanged signature means no rescan; the indexer then only
 * refreshes the per-game "on device" / "card missing" flags.
 *
 * Card missing (layout v2 marker present, /media/Games not an exFAT mount): the catalog is kept as it is (no prune,
 * no scan); games without a valid cached copy are flagged MP_LIBRARY_FLAG_MISSING.
 * Header-only; paths are macros so host tests can point them at fixtures. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/statfs.h>
#endif
#include "library-paths.h"

#ifndef MP_LIBRARY_V3_MARKER
#define MP_LIBRARY_V3_MARKER "/run/minpocket-storage-layout-v3"   /* = MP_STORAGE_V3_MARKER (storage-layout.h); overridable for tests */
#endif
#ifndef MP_PROC_MOUNTS
#define MP_PROC_MOUNTS "/proc/mounts"
#endif
#define MP_LIBRARY_SOURCE_FILE MP_DATA_LIBRARY "/catalog.source"
#define MP_LIBRARY_GENERATION_FILE MP_DATA_LIBRARY "/games.generation"
#define MP_LIBRARY_FLAG_CACHED 4u    /* a valid copy is on the device (rom-cache.h) */
#define MP_LIBRARY_FLAG_MISSING 8u   /* the games card is out and there is no cached copy */

struct mp_library_source { int v2,present; uint32_t serial,dirs; unsigned long long generation; };

/* Device of the exFAT mount at `games` from /proc/mounts, or "" when it is not mounted. */
static inline int mp_library_games_device(const char *games,char *device,size_t size)
{
 FILE *f=fopen(MP_PROC_MOUNTS,"re");if(!f)return -1;
 char line[1024],source[256],target[256],type[32];int found=-1;
 while(fgets(line,sizeof line,f))
  if(sscanf(line,"%255s %255s %31s",source,target,type)==3&&!strcmp(target,games)&&!strcmp(type,"exfat")){
   snprintf(device,size,"%s",source);found=0;}
 fclose(f);return found;
}

/* exFAT boot sector: "EXFAT   " at 3, VolumeSerialNumber (LE32) at 100. 0 when unreadable (needs root). */
static inline uint32_t mp_library_volume_serial(const char *device)
{
 unsigned char sector[512];int fd=open(device,O_RDONLY|O_CLOEXEC);if(fd<0)return 0;
 ssize_t n=pread(fd,sector,sizeof sector,0);close(fd);
 if(n!=(ssize_t)sizeof sector||memcmp(sector+3,"EXFAT   ",8))return 0;
 return (uint32_t)sector[100]|(uint32_t)sector[101]<<8|(uint32_t)sector[102]<<16|(uint32_t)sector[103]<<24;
}

static inline uint32_t mp_library_crc_step(uint32_t crc,const void *data,size_t n)
{
 const unsigned char *p=data;uint32_t c=~crc;
 while(n--){c^=*p++;for(int k=0;k<8;k++)c=(c>>1)^(0xedb88320u&-(c&1u));}
 return ~c;
}

/* CRC over (name, mtime) of the directories in `path` and, for depth > 0, of their subdirectories. Sorted. */
static inline uint32_t mp_library_dirs_crc(uint32_t crc,const char *path,int depth)
{
 struct dirent **list=NULL;int count=scandir(path,&list,NULL,alphasort);if(count<0)return mp_library_crc_step(crc,"-",1);
 for(int i=0;i<count;i++){
  char child[1024];struct stat st;const char *name=list[i]->d_name;
  unsigned char type=list[i]->d_type;   /* skip files without a stat: only folders matter */
  if(name[0]!='.'&&(type==DT_DIR||type==DT_UNKNOWN)&&snprintf(child,sizeof child,"%s/%s",path,name)<(int)sizeof child&&!lstat(child,&st)&&S_ISDIR(st.st_mode)){
   long long t[2]={(long long)st.st_mtim.tv_sec,(long long)st.st_mtim.tv_nsec};
   crc=mp_library_crc_step(crc,name,strlen(name)+1);crc=mp_library_crc_step(crc,t,sizeof t);
   if(depth>0)crc=mp_library_dirs_crc(crc,child,depth-1);
  }
  free(list[i]);
 }
 free(list);return crc;
}

/* ROM roots of a library root (the same folder names the scanner uses), two levels deep. */
static inline uint32_t mp_library_roots_crc(uint32_t crc,const char *root)
{
 struct dirent **list=NULL;int count=scandir(root,&list,NULL,alphasort);if(count<0)return crc;
 for(int i=0;i<count;i++){
  const char *name=list[i]->d_name;char path[1024];
  if(mp_library_rom_directory(name,strlen(name))&&snprintf(path,sizeof path,"%s/%s",root,name)<(int)sizeof path){
   crc=mp_library_crc_step(crc,name,strlen(name)+1);crc=mp_library_dirs_crc(crc,path,1);
   struct stat st;if(!stat(path,&st)){long long t[2]={(long long)st.st_mtim.tv_sec,(long long)st.st_mtim.tv_nsec};crc=mp_library_crc_step(crc,t,sizeof t);}
  }
  free(list[i]);
 }
 free(list);return crc;
}

/* Games card usable: legacy layouts keep games on the data card (always present); v2 needs the exFAT mount. */
static inline int mp_library_games_present(const char *games)
{
 char device[256];
 return access(MP_LIBRARY_V3_MARKER,F_OK)||!mp_library_games_device(games,device,sizeof device);
}

static inline unsigned long long mp_library_generation(const char *data_root)
{
 char path[1024],text[32]={0};snprintf(path,sizeof path,"%s" MP_LIBRARY_GENERATION_FILE,data_root);
 int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return 0;
 ssize_t n=read(fd,text,sizeof text-1);close(fd);
 return n>0?strtoull(text,NULL,10):0;
}

/* Called when the games card becomes writable: any change made in the window forces one rescan afterwards. */
static inline int mp_library_generation_bump(const char *data_root)
{
 char path[1024],temporary[1040],text[32];snprintf(path,sizeof path,"%s" MP_LIBRARY_GENERATION_FILE,data_root);
 snprintf(temporary,sizeof temporary,"%s.tmp",path);
 int length=snprintf(text,sizeof text,"%llu\n",mp_library_generation(data_root)+1);
 int fd=open(temporary,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC|O_NOFOLLOW,0600);if(fd<0)return -1;
 int ok=write(fd,text,(size_t)length)==length&&!fsync(fd);
 if(close(fd))ok=0;
 if(!ok||rename(temporary,path)){(void)unlink(temporary);return -1;}
 return 0;
}

/* data_root: /media/Data (or a test root); games: MP_GAMES_ROOT; secondary: SD2 root or NULL. */
static inline void mp_library_source_read(const char *data_root,const char *games,const char *secondary,struct mp_library_source *s)
{
 memset(s,0,sizeof *s);
 s->v2=!access(MP_LIBRARY_V3_MARKER,F_OK);
 char device[256];
 s->present=!s->v2||!mp_library_games_device(games,device,sizeof device);
 if(s->v2&&s->present)s->serial=mp_library_volume_serial(device);
 s->generation=mp_library_generation(data_root);
 uint32_t crc=mp_library_roots_crc(0,data_root);
 if(secondary){
  struct dirent **list=NULL;int count=scandir(secondary,&list,NULL,alphasort);
  for(int i=0;i<count;i++){char path[1024];const char *v=list[i]->d_name;
   if(mp_library_sd2_volume(v)&&snprintf(path,sizeof path,"%s/%s",secondary,v)<(int)sizeof path){crc=mp_library_crc_step(crc,v,strlen(v)+1);crc=mp_library_roots_crc(crc,path);}
   free(list[i]);}
  free(list);
 }
 s->dirs=crc;
}

static inline void mp_library_source_text(const struct mp_library_source *s,char *out,size_t size)
{ snprintf(out,size,"MPSRC1 v2=%d present=%d serial=%08x dirs=%08x generation=%llu\n",s->v2,s->present,s->serial,s->dirs,s->generation); }

/* 1 when the recorded signature equals `s` (no rescan needed). */
static inline int mp_library_source_unchanged(const char *data_root,const struct mp_library_source *s)
{
 char path[1024],now[160],old[160]={0};snprintf(path,sizeof path,"%s" MP_LIBRARY_SOURCE_FILE,data_root);
 mp_library_source_text(s,now,sizeof now);
 int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return 0;
 ssize_t n=read(fd,old,sizeof old-1);close(fd);
 return n>0&&!strcmp(old,now);
}

static inline int mp_library_source_record(const char *data_root,const struct mp_library_source *s)
{
 char path[1024],temporary[1040],text[160];snprintf(path,sizeof path,"%s" MP_LIBRARY_SOURCE_FILE,data_root);
 snprintf(temporary,sizeof temporary,"%s.tmp",path);mp_library_source_text(s,text,sizeof text);
 int fd=open(temporary,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC|O_NOFOLLOW,0600);if(fd<0)return -1;
 size_t length=strlen(text);int ok=write(fd,text,length)==(ssize_t)length;
 if(close(fd))ok=0;
 if(!ok||rename(temporary,path)){(void)unlink(temporary);return -1;}
 return 0;
}
#endif
