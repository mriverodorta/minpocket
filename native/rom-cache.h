/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_ROM_CACHE_H
#define MP_ROM_CACHE_H
/* eMMC todo 7.1: recent-games cache on the internal `data` partition.
 * Design: docs/superpowers/plans/2026-12-02-emmc-games-library-design.md.
 *
 * When a game starts from the games card, the game launcher records a request (mp_rom_cache_request); while Home
 * is idle the launcher runs `minpocket-library idle-jobs`, which copies the game (and the files it
 * needs: .cue/.m3u members, the system's BIOS files) into MP_ROM_CACHE_DIR at idle CPU/I/O priority:
 * temp file -> fsync -> byte compare with the card -> original timestamps -> atomic rename. The index records each
 * file's card path, size and mtime (ns) and CRC-32, the card's volume serial and the last-played time.
 * LRU: at most MP_ROM_CACHE_MAX_GAMES games and MP_ROM_CACHE_MAX_BYTES.
 *
 * A cached game is used only when every member still matches: with the card present, the card file must have the
 * recorded size and mtime (else the entry is dropped); without the card the cached copy is used as is.
 * The launcher binds the cached files over the original paths inside the game's private mount namespace
 * (mp_rom_cache_bind), so RetroArch sees the same path, size and mtime (its checkpoint validation requires that)
 * and no RetroArch change is needed. Saves and states stay keyed by file name under /media/Data.
 *
 * Header-only (static functions), like storage-maintenance.h, so no package file list changes. Every function takes
 * the data root (MP_DATA_ROOT on the device, a temporary directory in tests). */
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/mount.h>
#endif

#define MP_ROM_CACHE_DIR "/System/RomCache"          /* under the data root */
#define MP_ROM_CACHE_MAX_GAMES 5u
#define MP_ROM_CACHE_MAX_BYTES (1ull<<30)
#define MP_ROM_CACHE_MAX_FILES 16u
#define MP_ROM_CACHE_PATH 512

struct mp_rom_cache_file {
 char path[MP_ROM_CACHE_PATH];        /* relative to the data root: Roms/psx/Game.bin, Bios/scph5501.bin */
 unsigned long long size;
 long long mtime_sec; long mtime_nsec;
 uint32_t crc;
};
struct mp_rom_cache_entry {
 char rom[MP_ROM_CACHE_PATH];         /* catalog ROM path (Roms/...) */
 char dir[24];                        /* entry directory: g-<16 hex> */
 long long last_played;
 uint32_t serial;                     /* games card volume serial when copied (0 unknown) */
 unsigned count;
 struct mp_rom_cache_file files[MP_ROM_CACHE_MAX_FILES];
};
struct mp_rom_cache { unsigned count; struct mp_rom_cache_entry entries[MP_ROM_CACHE_MAX_GAMES]; };

static inline int mp_rom_cache_path(char *out,size_t size,const char *root,const char *a,const char *b)
{
 int n=snprintf(out,size,"%s" MP_ROM_CACHE_DIR "%s%s%s%s",root,a?"/":"",a?a:"",b?"/":"",b?b:"");
 return n<0||(size_t)n>=size?-1:0;
}

/* Bounded copy: -1 when `text` does not fit (GCC cannot prove snprintf bounds here). */
static inline int mp_rom_cache_text(char *out,size_t size,const char *text)
{ size_t k=strlen(text);if(k>=size)return -1;memcpy(out,text,k+1);return 0; }

/* A member path is safe when it is relative, has no "." / ".." components and starts in Roms/ or Bios/. */
static inline int mp_rom_cache_safe(const char *path)
{
 if(!path||!*path||path[0]=='/'||strlen(path)>=MP_ROM_CACHE_PATH||strchr(path,'\t')||strchr(path,'\n'))return 0;
 if(strncmp(path,"Roms/",5)&&strncmp(path,"Bios/",5))return 0;
 for(const char *p=path;*p;){
  const char *slash=strchr(p,'/');size_t n=slash?(size_t)(slash-p):strlen(p);
  if(!n||(n==1&&p[0]=='.')||(n==2&&p[0]=='.'&&p[1]=='.'))return 0;
  p+=n;if(*p=='/')p++;
 }
 return 1;
}

static inline void mp_rom_cache_dirname(const char *rom,char out[24])
{
 unsigned long long h=14695981039346656037ull;
 for(const unsigned char *p=(const unsigned char *)rom;*p;p++)h=(h^*p)*1099511628211ull;
 snprintf(out,24,"g-%016llx",h);
}

/* ---- index file: text, one record per line, tab separated ----
 * MPRC1
 * G <rom> <dir> <last_played> <serial> <count>
 * F <path> <size> <mtime_sec> <mtime_nsec> <crc>        (count lines) */
static inline int mp_rom_cache_load(const char *root,struct mp_rom_cache *c)
{
 memset(c,0,sizeof *c);
 char path[PATH_MAX];if(mp_rom_cache_path(path,sizeof path,root,"index",NULL))return -1;
 FILE *f=fopen(path,"re");if(!f)return errno==ENOENT?0:-1;
 char line[1400];int ok=fgets(line,sizeof line,f)&&!strcmp(line,"MPRC1\n");
 struct mp_rom_cache_entry *e=NULL;unsigned want=0;
 while(ok&&fgets(line,sizeof line,f)){
  char *nl=strchr(line,'\n');if(!nl){ok=0;break;}*nl=0;
  char *field[7];unsigned n=0;for(char *s=line;n<7;){field[n++]=s;char *t=strchr(s,'\t');if(!t)break;*t=0;s=t+1;}
  if(!strcmp(field[0],"G")&&n==6&&!want&&c->count<MP_ROM_CACHE_MAX_GAMES){
   e=&c->entries[c->count];memset(e,0,sizeof *e);
   if(strlen(field[1])>=sizeof e->rom||strlen(field[2])>=sizeof e->dir||strncmp(field[2],"g-",2)){ok=0;break;}
   strcpy(e->rom,field[1]);strcpy(e->dir,field[2]);e->last_played=strtoll(field[3],NULL,10);
   e->serial=(uint32_t)strtoul(field[4],NULL,16);want=(unsigned)strtoul(field[5],NULL,10);
   if(!want||want>MP_ROM_CACHE_MAX_FILES){ok=0;break;}
  }else if(!strcmp(field[0],"F")&&n==6&&e&&want){
   struct mp_rom_cache_file *m=&e->files[e->count];
   if(!mp_rom_cache_safe(field[1])){ok=0;break;}
   strcpy(m->path,field[1]);m->size=strtoull(field[2],NULL,10);m->mtime_sec=strtoll(field[3],NULL,10);
   m->mtime_nsec=strtol(field[4],NULL,10);m->crc=(uint32_t)strtoul(field[5],NULL,16);
   if(++e->count==want){want=0;c->count++;e=NULL;}
  }else ok=0;
 }
 fclose(f);
 if(!ok||want){memset(c,0,sizeof *c);return -1;}   /* damaged index: start empty (the copies are re-validated anyway) */
 return 0;
}

static inline int mp_rom_cache_save(const char *root,const struct mp_rom_cache *c)
{
 char path[PATH_MAX],temporary[PATH_MAX];
 if(mp_rom_cache_path(path,sizeof path,root,"index",NULL)||mp_rom_cache_path(temporary,sizeof temporary,root,"index.tmp",NULL))return -1;
 FILE *f=fopen(temporary,"we");if(!f)return -1;
 int ok=fputs("MPRC1\n",f)>=0;
 for(unsigned i=0;ok&&i<c->count;i++){
  const struct mp_rom_cache_entry *e=&c->entries[i];
  ok=fprintf(f,"G\t%s\t%s\t%lld\t%08x\t%u\n",e->rom,e->dir,e->last_played,e->serial,e->count)>0;
  for(unsigned j=0;ok&&j<e->count;j++){const struct mp_rom_cache_file *m=&e->files[j];
   ok=fprintf(f,"F\t%s\t%llu\t%lld\t%ld\t%08x\n",m->path,m->size,m->mtime_sec,m->mtime_nsec,m->crc)>0;}
 }
 if(fflush(f)||fsync(fileno(f)))ok=0;
 if(fclose(f))ok=0;
 if(!ok||rename(temporary,path)){(void)unlink(temporary);return -1;}
 return 0;
}

static inline int mp_rom_cache_find(const struct mp_rom_cache *c,const char *rom)
{ for(unsigned i=0;i<c->count;i++)if(!strcmp(c->entries[i].rom,rom))return (int)i; return -1; }

static inline unsigned long long mp_rom_cache_bytes(const struct mp_rom_cache_entry *e)
{ unsigned long long total=0; for(unsigned i=0;i<e->count;i++)total+=e->files[i].size; return total; }

/* ---- members: the ROM, the files a .cue / .m3u names, and the system's BIOS files that exist ---- */
static inline int mp_rom_cache_member_add(char (*out)[MP_ROM_CACHE_PATH],unsigned *n,unsigned max,const char *path)
{
 if(!mp_rom_cache_safe(path))return -1;
 for(unsigned i=0;i<*n;i++)if(!strcmp(out[i],path))return 0;
 if(*n>=max)return -1;
 return mp_rom_cache_text(out[(*n)++],MP_ROM_CACHE_PATH,path);
}

/* Lines of a .cue (FILE "name" TYPE) or .m3u (one relative path per line, '#' comments). */
static inline int mp_rom_cache_list_file(const char *root,const char *list,char (*out)[MP_ROM_CACHE_PATH],unsigned *n,unsigned max,int depth)
{
 char full[PATH_MAX];if(snprintf(full,sizeof full,"%s/%s",root,list)>=(int)sizeof full)return -1;
 FILE *f=fopen(full,"re");if(!f)return -1;
 const char *slash=strrchr(list,'/');size_t base=slash?(size_t)(slash-list)+1:0;
 const char *dot=strrchr(list,'.');int cue=dot&&!strcasecmp(dot,".cue");
 char line[1024];int rc=0;
 while(!rc&&fgets(line,sizeof line,f)){
  char *s=line;while(*s==' '||*s=='\t'||*s=='\xef'||*s=='\xbb'||*s=='\xbf')s++;
  char *end=s+strcspn(s,"\r\n");*end=0;
  char name[512];
  if(cue){
   if(strncasecmp(s,"FILE",4)||(s[4]!=' '&&s[4]!='\t'))continue;
   s+=5;while(*s==' '||*s=='\t')s++;
   if(*s=='"'){char *q=strchr(s+1,'"');if(!q)continue;snprintf(name,sizeof name,"%.*s",(int)(q-s-1),s+1);}
   else{size_t k=strcspn(s," \t");snprintf(name,sizeof name,"%.*s",(int)k,s);}
  }else{if(!*s||*s=='#')continue;if(mp_rom_cache_text(name,sizeof name,s)){rc=-1;break;}}
  char member[MP_ROM_CACHE_PATH];
  if(strchr(name,'\\')||snprintf(member,sizeof member,"%.*s%s",(int)base,list,name)>=(int)sizeof member){rc=-1;break;}
  rc=mp_rom_cache_member_add(out,n,max,member);
  const char *d=strrchr(member,'.');
  if(!rc&&depth==0&&d&&!strcasecmp(d,".cue"))rc=mp_rom_cache_list_file(root,member,out,n,max,1);
 }
 fclose(f);return rc;
}

/* BIOS files each system's default core can use (only the ones present in Bios/ are copied). */
static inline const char *const *mp_rom_cache_bios(const char *rom)
{
 static const char *const psx[]={"scph5501.bin","scph5500.bin","scph5502.bin","scph1001.bin","scph7001.bin","psxonpsp660.bin",NULL};
 static const char *const gba[]={"gba_bios.bin",NULL},*const gb[]={"gb_bios.bin",NULL},*const gbc[]={"gbc_bios.bin",NULL};
 static const char *const none[]={NULL};
 const char *system=strchr(rom,'/');if(!system)return none;system++;
 size_t n=strcspn(system,"/");char key[32];if(!n||n>=sizeof key||!system[n])return none;
 for(size_t i=0;i<n;i++){key[i]=(char)tolower((unsigned char)system[i]);}
 key[n]=0;
 if(!strcmp(key,"psx")||!strcmp(key,"ps1")||!strcmp(key,"ps")||!strcmp(key,"playstation"))return psx;
 if(!strcmp(key,"gba"))return gba;
 if(!strcmp(key,"gb"))return gb;
 if(!strcmp(key,"gbc"))return gbc;
 return none;
}

static inline int mp_rom_cache_members(const char *root,const char *rom,char (*out)[MP_ROM_CACHE_PATH],unsigned max)
{
 unsigned n=0;
 if(mp_rom_cache_member_add(out,&n,max,rom))return -1;
 const char *dot=strrchr(rom,'.');
 if(dot&&(!strcasecmp(dot,".cue")||!strcasecmp(dot,".m3u"))&&mp_rom_cache_list_file(root,rom,out,&n,max,0))return -1;
 for(const char *const *b=mp_rom_cache_bios(rom);*b;b++){
  char path[MP_ROM_CACHE_PATH],full[PATH_MAX];struct stat st;
  snprintf(path,sizeof path,"Bios/%s",*b);
  if(snprintf(full,sizeof full,"%s/%s",root,path)<(int)sizeof full&&!stat(full,&st)&&S_ISREG(st.st_mode)&&mp_rom_cache_member_add(out,&n,max,path))return -1;
 }
 return (int)n;
}

/* ---- validation ---- */
static inline int mp_rom_cache_valid(const char *root,const struct mp_rom_cache_entry *e,int card_present)
{
 if(!e->count)return 0;
 for(unsigned i=0;i<e->count;i++){
  const struct mp_rom_cache_file *m=&e->files[i];char name[16],cached[PATH_MAX],card[PATH_MAX];struct stat st;
  snprintf(name,sizeof name,"%u",i);
  if(mp_rom_cache_path(cached,sizeof cached,root,e->dir,name)||stat(cached,&st)||!S_ISREG(st.st_mode)||(unsigned long long)st.st_size!=m->size)return 0;
  if(!card_present)continue;
  if(snprintf(card,sizeof card,"%s/%s",root,m->path)>=(int)sizeof card||stat(card,&st)||!S_ISREG(st.st_mode)||
     (unsigned long long)st.st_size!=m->size||st.st_mtim.tv_sec!=m->mtime_sec||st.st_mtim.tv_nsec!=m->mtime_nsec)return 0;
 }
 return 1;
}

static inline int mp_rom_cache_remove_dir(const char *root,const char *dir)
{
 char path[PATH_MAX];if(mp_rom_cache_path(path,sizeof path,root,dir,NULL))return -1;
 DIR *d=opendir(path);if(!d)return errno==ENOENT?0:-1;
 struct dirent *ent;char file[PATH_MAX+300];
 while((ent=readdir(d))){if(ent->d_name[0]=='.'&&(!ent->d_name[1]||(ent->d_name[1]=='.'&&!ent->d_name[2])))continue;
  snprintf(file,sizeof file,"%s/%s",path,ent->d_name);(void)unlink(file);}
 closedir(d);return rmdir(path);
}

static inline void mp_rom_cache_drop(const char *root,struct mp_rom_cache *c,unsigned i)
{
 (void)mp_rom_cache_remove_dir(root,c->entries[i].dir);
 memmove(&c->entries[i],&c->entries[i+1],(c->count-i-1)*sizeof c->entries[0]);c->count--;
}

/* Drop every entry that no longer validates and every directory the index does not name. */
static inline int mp_rom_cache_prune(const char *root,struct mp_rom_cache *c,int card_present)
{
 int changed=0;
 for(unsigned i=0;i<c->count;)if(!mp_rom_cache_valid(root,&c->entries[i],card_present)){mp_rom_cache_drop(root,c,i);changed=1;}else i++;
 char path[PATH_MAX];if(mp_rom_cache_path(path,sizeof path,root,NULL,NULL))return changed;
 DIR *d=opendir(path);if(!d)return changed;
 struct dirent *ent;char stale[64][24];unsigned n=0;
 while((ent=readdir(d))&&n<64){
  if(strncmp(ent->d_name,"g-",2)||strlen(ent->d_name)>=24)continue;
  int known=0;for(unsigned i=0;i<c->count;i++)if(!strcmp(c->entries[i].dir,ent->d_name))known=1;
  if(!known&&!mp_rom_cache_text(stale[n],sizeof stale[n],ent->d_name))n++;
 }
 closedir(d);for(unsigned i=0;i<n;i++)(void)mp_rom_cache_remove_dir(root,stale[i]);
 return changed;
}

/* Chained standard CRC-32 (same value as mp_crc32_ieee over the whole file). */
static inline uint32_t mp_rom_cache_crc(uint32_t crc,const unsigned char *p,size_t n)
{
 static uint32_t table[256];
 if(!table[1])for(unsigned i=0;i<256;i++){uint32_t c=i;for(unsigned j=0;j<8;j++)c=(c>>1)^(0xedb88320u&-(c&1u));table[i]=c;}
 uint32_t c=~crc;while(n--)c=table[(c^*p++)&255]^(c>>8);return ~c;
}

/* ---- copy one member: temp -> fsync -> compare -> timestamps -> rename ---- */
static inline int mp_rom_cache_copy(const char *source,const char *destination,const char *temporary,struct mp_rom_cache_file *m)
{
 struct stat before,after;int in=open(source,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(in<0)return -1;
 if(fstat(in,&before)||!S_ISREG(before.st_mode)){close(in);return -1;}
 int out=open(temporary,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC|O_NOFOLLOW,0444);if(out<0){close(in);return -1;}
 static unsigned char a[1<<16],b[1<<16];uint32_t crc=0;int rc=0;unsigned long long total=0;
 for(;;){ssize_t n=read(in,a,sizeof a);if(n<0){rc=-1;break;}if(!n)break;
  if(write(out,a,(size_t)n)!=n){rc=-1;break;}total+=(unsigned long long)n;}
 if(!rc&&(fsync(out)||total!=(unsigned long long)before.st_size))rc=-1;
 if(close(out))rc=-1;
 /* Byte compare: re-read both files from the start. */
 int check=rc?-1:open(temporary,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
 if(check<0)rc=-1;
 if(!rc&&lseek(in,0,SEEK_SET))rc=-1;
 while(!rc){ssize_t x=read(in,a,sizeof a),y=read(check,b,sizeof b);if(x<0||y<0||x!=y||memcmp(a,b,(size_t)x)){rc=-1;break;}if(!x)break;
  crc=mp_rom_cache_crc(crc,a,(size_t)x);}   /* standard CRC-32 of the verified bytes */
 if(check>=0)close(check);
 if(!rc&&(fstat(in,&after)||after.st_size!=before.st_size||after.st_mtim.tv_sec!=before.st_mtim.tv_sec||after.st_mtim.tv_nsec!=before.st_mtim.tv_nsec))rc=-1;
 close(in);
 struct timespec times[2]={before.st_atim,before.st_mtim};
 if(!rc&&(utimensat(AT_FDCWD,temporary,times,AT_SYMLINK_NOFOLLOW)||rename(temporary,destination)))rc=-1;
 if(rc){(void)unlink(temporary);return -1;}
 m->size=(unsigned long long)before.st_size;m->mtime_sec=before.st_mtim.tv_sec;m->mtime_nsec=before.st_mtim.tv_nsec;m->crc=crc;
 return 0;
}

/* `last_played` orders the games for eviction (least recently played first out). It is the wall time, but never
 * below the newest stamp already in the cache: entries stamped while the clock ran ahead (the MP1 RTC was 11 days
 * ahead before it was corrected) would otherwise count as the most recent and never leave. */
static inline long long mp_rom_cache_stamp(const struct mp_rom_cache *c,long long now)
{long long stamp=now;for(unsigned i=0;i<c->count;i++)if(c->entries[i].last_played>=stamp)stamp=c->entries[i].last_played+1;return stamp;}

/* Cache `rom` (catalog path, primary card only). Returns 1 cached now, 0 already cached and valid, -1 failure
 * (too big, unreadable, changed during the copy, or out of space). `now` = wall time for last played. */
static inline int mp_rom_cache_add(const char *root,const char *rom,long long now,uint32_t serial)
{
 if(!mp_rom_cache_safe(rom)||strncmp(rom,"Roms/",5))return -1;
 char base[PATH_MAX];if(mp_rom_cache_path(base,sizeof base,root,NULL,NULL))return -1;
 char system[PATH_MAX];snprintf(system,sizeof system,"%s/System",root);(void)mkdir(system,0700);
 if(mkdir(base,0711)&&errno!=EEXIST)return -1;
 struct mp_rom_cache c;(void)mp_rom_cache_load(root,&c);
 (void)mp_rom_cache_prune(root,&c,1);
 int found=mp_rom_cache_find(&c,rom);
 now=mp_rom_cache_stamp(&c,now);
 if(found>=0){c.entries[found].last_played=now;return mp_rom_cache_save(root,&c)?-1:0;}
 static char members[MP_ROM_CACHE_MAX_FILES][MP_ROM_CACHE_PATH];
 int n=mp_rom_cache_members(root,rom,members,MP_ROM_CACHE_MAX_FILES);if(n<=0)return -1;
 unsigned long long need=0;
 for(int i=0;i<n;i++){char full[PATH_MAX];struct stat st;
  if(snprintf(full,sizeof full,"%s/%s",root,members[i])>=(int)sizeof full||stat(full,&st)||!S_ISREG(st.st_mode))return -1;
  need+=(unsigned long long)st.st_size;}
 if(need>MP_ROM_CACHE_MAX_BYTES)return -1;
 /* Least recently played first out, until one more game and its bytes fit. */
 for(;;){unsigned long long used=0;for(unsigned i=0;i<c.count;i++)used+=mp_rom_cache_bytes(&c.entries[i]);
  if(c.count<MP_ROM_CACHE_MAX_GAMES&&used+need<=MP_ROM_CACHE_MAX_BYTES)break;
  unsigned oldest=0;for(unsigned i=1;i<c.count;i++)if(c.entries[i].last_played<c.entries[oldest].last_played)oldest=i;
  mp_rom_cache_drop(root,&c,oldest);}
 if(mp_rom_cache_save(root,&c))return -1;
 struct mp_rom_cache_entry e={0};snprintf(e.rom,sizeof e.rom,"%s",rom);mp_rom_cache_dirname(rom,e.dir);
 e.last_played=now;e.serial=serial;
 (void)mp_rom_cache_remove_dir(root,e.dir);
 char dir[PATH_MAX];if(mp_rom_cache_path(dir,sizeof dir,root,e.dir,NULL)||mkdir(dir,0711))return -1;
 for(int i=0;i<n;i++){
  char source[PATH_MAX],destination[PATH_MAX],temporary[PATH_MAX],name[16];
  snprintf(name,sizeof name,"%d",i);
  if(snprintf(source,sizeof source,"%s/%s",root,members[i])>=(int)sizeof source||mp_rom_cache_path(destination,sizeof destination,root,e.dir,name))goto fail;
  snprintf(name,sizeof name,".tmp-%d",i);if(mp_rom_cache_path(temporary,sizeof temporary,root,e.dir,name))goto fail;
  if(mp_rom_cache_text(e.files[i].path,sizeof e.files[i].path,members[i]))goto fail;
  if(mp_rom_cache_copy(source,destination,temporary,&e.files[i]))goto fail;
  e.count++;
 }
 {int d=open(dir,O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(d>=0){(void)fsync(d);close(d);}}
 c.entries[c.count++]=e;
 if(mp_rom_cache_save(root,&c))goto fail;
 return 1;
 fail:(void)mp_rom_cache_remove_dir(root,e.dir);return -1;
}

/* Valid entry for `rom`, or NULL. Drops a stale entry (card file changed) from the index. */
static inline int mp_rom_cache_lookup(const char *root,const char *rom,int card_present,struct mp_rom_cache_entry *out)
{
 struct mp_rom_cache c;if(mp_rom_cache_load(root,&c))return 0;
 int i=mp_rom_cache_find(&c,rom);if(i<0)return 0;
 if(!mp_rom_cache_valid(root,&c.entries[i],card_present)){mp_rom_cache_drop(root,&c,(unsigned)i);(void)mp_rom_cache_save(root,&c);return 0;}
 *out=c.entries[i];return 1;
}

/* ---- copy requests: the game launcher records them, the launcher's idle job (storage-maintenance.h) runs
 * `minpocket-library idle-jobs`, which copies them while Home is idle. One ROM path per line. ---- */
#define MP_ROM_CACHE_PENDING_MAX 16384
static inline int mp_rom_cache_request(const char *root,const char *rom)
{
 char path[PATH_MAX],line[MP_ROM_CACHE_PATH+2];
 if(!mp_rom_cache_safe(rom)||strncmp(rom,"Roms/",5)||mp_rom_cache_path(path,sizeof path,root,"pending",NULL))return -1;
 int length=snprintf(line,sizeof line,"%s\n",rom);if(length<0||(size_t)length>=sizeof line)return -1;
 char base[PATH_MAX],system[PATH_MAX];if(mp_rom_cache_path(base,sizeof base,root,NULL,NULL)||snprintf(system,sizeof system,"%s/System",root)>=(int)sizeof system)return -1;
 (void)mkdir(system,0700);if(mkdir(base,0711)&&errno!=EEXIST)return -1;
 int fd=open(path,O_RDWR|O_CREAT|O_APPEND|O_CLOEXEC|O_NOFOLLOW,0600);if(fd<0)return -1;
 struct stat st;char text[MP_ROM_CACHE_PENDING_MAX+1];int rc=-1;
 if(!fstat(fd,&st)&&st.st_size<=MP_ROM_CACHE_PENDING_MAX-length){
  ssize_t n=pread(fd,text,(size_t)st.st_size,0);text[n>0?n:0]=0;
  int known=0;for(char *p=text;!known&&p&&*p;p=strchr(p,'\n'),p=p?p+1:NULL)known=!strncmp(p,line,(size_t)length);
  rc=known||write(fd,line,(size_t)length)==length?0:-1;
 }
 close(fd);return rc;
}

/* First requested ROM into `rom`; 0 when there is none. */
static inline int mp_rom_cache_pending_next(const char *root,char rom[MP_ROM_CACHE_PATH])
{
 char path[PATH_MAX];if(mp_rom_cache_path(path,sizeof path,root,"pending",NULL))return 0;
 FILE *f=fopen(path,"re");if(!f)return 0;
 char line[MP_ROM_CACHE_PATH+2];int found=0;
 while(!found&&fgets(line,sizeof line,f)){line[strcspn(line,"\n")]=0;if(mp_rom_cache_safe(line)&&!mp_rom_cache_text(rom,MP_ROM_CACHE_PATH,line))found=1;}
 fclose(f);return found;
}

/* Remove `rom` (and unreadable lines) from the requests; the file goes when it is empty. */
static inline int mp_rom_cache_pending_done(const char *root,const char *rom)
{
 char path[PATH_MAX],temporary[PATH_MAX];
 if(mp_rom_cache_path(path,sizeof path,root,"pending",NULL)||mp_rom_cache_path(temporary,sizeof temporary,root,"pending.tmp",NULL))return -1;
 FILE *in=fopen(path,"re");if(!in)return errno==ENOENT?0:-1;
 FILE *out=fopen(temporary,"we");if(!out){fclose(in);return -1;}
 char line[MP_ROM_CACHE_PATH+2];int kept=0,ok=1;
 while(fgets(line,sizeof line,in)){line[strcspn(line,"\n")]=0;
  if(mp_rom_cache_safe(line)&&strcmp(line,rom)){ok&=fprintf(out,"%s\n",line)>0;kept++;}}
 fclose(in);if(fclose(out))ok=0;
 if(!ok){(void)unlink(temporary);return -1;}
 if(!kept){(void)unlink(temporary);return unlink(path)&&errno!=ENOENT?-1:0;}
 return rename(temporary,path)?-1:0;
}

#if defined(__linux__)
/* Serve the cached files at their original paths. The caller must already be in its own mount namespace
 * (unshare(CLONE_NEWNS) + MS_SLAVE), so nothing changes outside the game. Without the card, Roms/ and Bios/ on the
 * data partition are covered by a small tmpfs that holds empty mount points for the members. Read-only binds. */
static inline int mp_rom_cache_bind(const char *root,const struct mp_rom_cache_entry *e,int card_present)
{
 if(!card_present){
  const char *tops[]={"Roms","Bios"};
  for(unsigned t=0;t<2;t++){char top[PATH_MAX];snprintf(top,sizeof top,"%s/%s",root,tops[t]);
   if(mount("minpocket-rom-cache",top,"tmpfs",MS_NOSUID|MS_NODEV|MS_NOEXEC,"mode=0755,size=64k"))return -1;}
 }
 for(unsigned i=0;i<e->count;i++){
  char cached[PATH_MAX],target[PATH_MAX],name[16];snprintf(name,sizeof name,"%u",i);
  if(mp_rom_cache_path(cached,sizeof cached,root,e->dir,name)||snprintf(target,sizeof target,"%s/%s",root,e->files[i].path)>=(int)sizeof target)return -1;
  if(!card_present){
   for(char *p=target+strlen(root)+1;(p=strchr(p,'/'));p++){*p=0;if(mkdir(target,0755)&&errno!=EEXIST){*p='/';return -1;}*p='/';}
   int fd=open(target,O_WRONLY|O_CREAT|O_CLOEXEC|O_NOFOLLOW,0444);if(fd<0)return -1;close(fd);
  }
  if(mount(cached,target,NULL,MS_BIND,NULL)||mount(NULL,target,NULL,MS_REMOUNT|MS_BIND|MS_RDONLY|MS_NOSUID|MS_NODEV|MS_NOEXEC,NULL))return -1;
 }
 return 0;
}
#endif
#endif
