// SPDX-License-Identifier: GPL-2.0-only
#define _GNU_SOURCE
#include "runtime-home.h"
#ifdef MP_LIBRARY_TOOL
#include "session/checkpoint-store.h"
#endif
#include "asset-platform.h"
#include "system-image.h"
#include "library-paths.h"
#include "library-systems.h"
#include "home-cache-policy.h"
#ifdef MP_HOME_THEME_CACHE
#include "sdk/include/minpocket-appearance.h"
#include "sdk/include/minpocket-scene.h"
#endif
#include "vendor/lz4/lz4.h"
#ifdef MP_LIBRARY_TOOL
#include "vendor/lz4/lz4hc.h"
#endif
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/file.h>
#include <unistd.h>
#include <time.h>
#include <pthread.h>
#ifdef MP_LIBRARY_TOOL
#include "asset-codec.h"
void mp_library_mount_sd2(void);
int mp_library_storage(const char *operation,const char *name);
#include <sys/resource.h>
#endif
_Static_assert(sizeof(struct mp_home_disk_header)==512,"Home header must fit one sector");
_Static_assert(sizeof(struct mp_disk_game)==2628,"Catalog record ABI");
struct mapped_art {void *map;size_t bytes;int fd;struct mp_game_art art;char identity[65];};
struct runtime_game {struct mp_disk_game disk;struct mp_home_card card;struct mapped_art image,background;};
struct source_loader;
struct mp_runtime {
 struct source_loader *source;
 struct runtime_game *games;struct mp_home_card *cards;struct mp_game_assets *assets;unsigned count;
 unsigned *system_map;unsigned system_counts[MP_LIBRARY_SYSTEM_COUNT];
 char boot_system[32],selected_system[32];uint64_t policy_fingerprint;
 struct mp_home_row rows[2];void *boot_raw;struct mp_home_card console;
 unsigned long long decode_us[4];
 unsigned startup_images,startup_bytes,startup_raw_bytes;int resume_hint;
 dev_t data_device;
 unsigned boot_first;struct stat catalog_stat;unsigned long long next_poll,next_job,seen_generation;pid_t child;char selected[80],boot_selected[80];int scroll;unsigned initialized;
};
static struct mp_runtime *active;
#include "crc32.h"
unsigned mp_crc32(const void *data,size_t size){return mp_crc32_ieee(data,size);}
#include "navigation-default.h"
unsigned long long mp_home_abi(void)
{const unsigned char *p=(const void *)&mp_home_layout_default;unsigned long long h=14695981039346656037ull;for(size_t i=0;i<sizeof mp_home_layout_default;i++)h=(h^p[i])*1099511628211ull;return h^mp_theme_default.status.box.background^MP_HOME_ABI^MP_ASSET_PREPROCESS_ABI^MP_NAVIGATION_ABI;}
static int home_blocks(const struct mp_home_disk_header *h,struct mp_home_blocks *blocks)
{
 memcpy(blocks,h->reserved,sizeof *blocks);
 if(!memcmp(blocks->magic,"\0\0\0\0\0\0\0",8))return 0;
 if(memcmp(blocks->magic,"MPLZ4B1",8)||blocks->count<2||blocks->count>MP_HOME_BLOCKS)return -1;
 size_t compressed=0,raw=0;
 for(unsigned i=0;i<blocks->count;i++){
  unsigned c=blocks->block[i].compressed_bytes,n=blocks->block[i].raw_bytes;
  if(!c||!n||c>h->compressed_bytes-compressed||n>h->raw_bytes-raw)return -1;
  compressed+=c;raw+=n;
 }
 return compressed==h->compressed_bytes&&raw==h->raw_bytes?(int)blocks->count:-1;
}
int mp_home_header_valid(const struct mp_home_disk_header *h)
{
 if(memcmp(h->magic,"MPHOME1",8)||h->version!=1||h->header_bytes!=512||!h->compressed_bytes||h->compressed_bytes>MP_HOME_SLOT_BYTES-512||!h->raw_bytes||h->raw_bytes>MP_HOME_RAW_MAX||h->abi!=MP_HOME_ABI)return 0;
 struct mp_home_cache_theme theme;memcpy(&theme,h->reserved+sizeof(struct mp_home_blocks),sizeof theme);
 if(theme.magic[0]&&(memcmp(theme.magic,"MPTVIEW1",8)||theme.theme>=MP_THEME_MAX||theme.font>=MP_STYLE_FONT_MAX||theme.icons>=MP_STYLE_ICON_MAX||theme.hints>1||!memchr(theme.system,0,sizeof theme.system)))return 0;
 struct mp_home_disk_header c=*h;c.header_crc=0;struct mp_home_blocks blocks;
 return mp_crc32(&c,sizeof c)==h->header_crc&&home_blocks(h,&blocks)>=0;
}
struct decode_job {const char *source;char *destination;unsigned compressed_bytes,raw_bytes;int result;};
static void *decode_block(void *context)
{
 struct decode_job *job=context;
 job->result=LZ4_decompress_safe(job->source,job->destination,(int)job->compressed_bytes,(int)job->raw_bytes);
 return NULL;
}
static int decode_home(const struct mp_home_disk_header *h,const char *source,char *destination)
{
 struct mp_home_blocks blocks;int count=home_blocks(h,&blocks);
 if(count<0)return -1;
 if(!count)return LZ4_decompress_safe(source,destination,(int)h->compressed_bytes,(int)h->raw_bytes);
 struct decode_job jobs[MP_HOME_BLOCKS];pthread_t threads[MP_HOME_BLOCKS];unsigned started[MP_HOME_BLOCKS]={0};
 for(int i=0;i<count;i++){
  jobs[i]=(struct decode_job){source,destination,blocks.block[i].compressed_bytes,blocks.block[i].raw_bytes,-1};
  source+=jobs[i].compressed_bytes;destination+=jobs[i].raw_bytes;
 }
 /* Each block has an independent LZ4 dictionary and disjoint output. Failure
  * to create a worker falls back to the same bounded decoder on this thread. */
 for(int i=1;i<count;i++)started[i]=!pthread_create(&threads[i],NULL,decode_block,&jobs[i]);
 decode_block(&jobs[0]);
 for(int i=1;i<count;i++){if(started[i])pthread_join(threads[i],NULL);else decode_block(&jobs[i]);}
 for(int i=0;i<count;i++)if(jobs[i].result!=(int)jobs[i].raw_bytes)return -1;
 return (int)h->raw_bytes;
}
static int token(const char *s,size_t n)
{if(!memchr(s,0,n)||!s[0])return 0;for(;*s;s++)if(!isalnum((unsigned char)*s)&&*s!='-'&&*s!='_')return 0;return 1;}
static int valid_game(const struct mp_disk_game *g)
{return token(g->id,sizeof g->id)&&memchr(g->title,0,sizeof g->title)&&memchr(g->metadata,0,sizeof g->metadata)&&memchr(g->description,0,sizeof g->description)&&memchr(g->rom,0,sizeof g->rom)&&(!g->asset[0]||token(g->asset,sizeof g->asset));}
static void *read_file(const char *path,size_t max,size_t *size)
{int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);struct stat st;if(fd<0)return NULL;if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<0||(size_t)st.st_size>max){close(fd);return NULL;}void *data=malloc((size_t)st.st_size+1);size_t off=0;if(!data){close(fd);return NULL;}while(off<(size_t)st.st_size){ssize_t n=read(fd,(char *)data+off,(size_t)st.st_size-off);if(n<0&&errno==EINTR)continue;if(n<=0){free(data);close(fd);return NULL;}off+=(size_t)n;}close(fd);*size=off;return data;}
#ifdef MP_LIBRARY_TOOL
/* The library catalog and its lock are shared with the app account (uid/gid 2000): the Scraper worker runs as
 * that user and updates game entries under the same lock (owner decision 2026-12-01). */
static void share_with_apps(int fd){if(fchown(fd,2000,2000)||fchmod(fd,0660))perror("MinPocket: share library file");}
static int atomic_file(const char *path,const void *data,size_t size)
{char tmp[1024];if(snprintf(tmp,sizeof tmp,"%s.%ld.tmp",path,(long)getpid())>=(int)sizeof tmp)return -1;int fd=open(tmp,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);if(fd<0)return -1;size_t off=0;int rc=0;while(off<size){ssize_t n=write(fd,(const char *)data+off,size-off);if(n<0&&errno==EINTR)continue;if(n<=0){rc=-1;break;}off+=(size_t)n;}if(fsync(fd))rc=-1;if(close(fd))rc=-1;if(!rc)rc=rename(tmp,path);if(rc)unlink(tmp);else {char directory[1024];snprintf(directory,sizeof directory,"%s",path);char *slash=strrchr(directory,'/');if(slash){*slash=0;int parent=open(directory,O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(parent>=0){if(fsync(parent))rc=-1;close(parent);}}}return rc;}
#endif
static int art_memory(struct mapped_art *m,void *data,size_t bytes)
{
 if(bytes<sizeof(struct mp_art_header))return -1;
 struct mp_art_header h;memcpy(&h,data,sizeof h);
 int rgb=!memcmp(h.magic,"MPART2\0",8),indexed=!memcmp(h.magic,"MPART1\0",8);
 if((!rgb&&!indexed)||!h.width||!h.height||h.width>1600||h.height>1200)return -1;
 size_t expected=rgb?(size_t)h.width*h.height*4:1024+(size_t)h.width*h.height;
 if(h.bytes!=expected||bytes!=sizeof h+expected||mp_crc32((char *)data+sizeof h,h.bytes)!=h.crc)return -1;
 for(unsigned i=0;i<64;i++)if(!isxdigit((unsigned char)h.identity[i]))return -1;
 memcpy(m->identity,h.identity,64);m->identity[64]=0;
 m->art=(struct mp_game_art){h.width,h.height,(unsigned char *)data+sizeof h+(rgb?0:1024),rgb?NULL:(uint32_t *)((char *)data+sizeof h)};
 return 0;
}
static const char *library_source(const char *root)
{
    char system[1024];
    int bytes=snprintf(system,sizeof system,"%s" MP_DATA_LIBRARY,root);
    struct stat st;
    if(bytes>0 && bytes<(int)sizeof system && !stat(system,&st) && S_ISDIR(st.st_mode))
        return MP_DATA_LIBRARY;
    return "/Library";
}
static int art_load(struct mapped_art *m,const char *root,const char *asset,const char *role)
{if(m->art.width||!asset[0])return 0;char path[1024];if(snprintf(path,sizeof path,"%s%s/Assets/%s.%s.mps",root,library_source(root),asset,role)>=(int)sizeof path)return -1;int fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);struct stat st;if(fd<0)return -1;if(fstat(fd,&st)||st.st_size<0||st.st_size>8*1024*1024){close(fd);return -1;}void *map=mmap(NULL,(size_t)st.st_size,PROT_READ,MAP_PRIVATE,fd,0);if(map==MAP_FAILED){close(fd);return -1;}if(art_memory(m,map,(size_t)st.st_size)){munmap(map,(size_t)st.st_size);close(fd);return -1;}m->fd=fd;m->map=map;m->bytes=(size_t)st.st_size;return 0;}
static void update_assets(struct mp_runtime *r);
#include "runtime-home-source.inc"
static void make_card(struct runtime_game *g)
{
 /* A title equal to the ROM file name without its extension was not scraped (scan_games). */
 const char *name=strrchr(g->disk.rom,'/');name=name?name+1:g->disk.rom;const char *dot=strrchr(name,'.');
 size_t stem=dot&&dot!=name?(size_t)(dot-name):strlen(name);
 int from_file=(g->disk.flags&1)&&name[0]&&strlen(g->disk.title)==stem&&!strncmp(g->disk.title,name,stem);
 g->card=(struct mp_home_card){g->disk.id,g->disk.title,g->disk.metadata,g->disk.description,g->image.art.width?&g->image.art:NULL,(g->disk.flags&2)?MP_HOME_OPEN_LIBRARY:MP_HOME_OPEN_GAME,from_file};}
static int setup(struct mp_runtime *r)
{r->cards=calloc(r->count?r->count:1,sizeof *r->cards);r->assets=calloc(r->count?r->count:1,sizeof *r->assets);if(!r->cards||!r->assets)return -1;for(unsigned i=0;i<r->count;i++){make_card(&r->games[i]);r->cards[i]=r->games[i].card;}r->console=(struct mp_home_card){"gba","Game Boy Advance","Nintendo / Handheld","",NULL,MP_HOME_OPEN_LIBRARY,0};r->rows[0]=(struct mp_home_row){"games","Games",r->cards,r->count};r->rows[1]=(struct mp_home_row){"consoles",MP_HOME_SECONDARY_TITLE,&r->console,1};return 0;}
static int library_image_source(void *context,const struct mp_game_art *art,int *fd,uint64_t *offset){
 struct mp_runtime *r=context;if(!r||!art)return 0;
 for(unsigned i=0;i<r->count;i++){struct mapped_art *parts[]={&r->games[i].image,&r->games[i].background};for(unsigned k=0;k<2;k++)if(&parts[k]->art==art&&parts[k]->map){*fd=parts[k]->fd;*offset=sizeof(struct mp_art_header)+(art->palette?1024u:0u);return 1;}}
 return 0;
}
const struct mp_game_assets *mp_runtime_assets(size_t *count){*count=active?active->count:0;return active?active->assets:NULL;}
const char *mp_runtime_rom(const char *id)
{
 if(!active||!id)return NULL;
 for(unsigned i=0;i<active->count;i++){
  const struct mp_disk_game *game=&active->games[i].disk;
  if(!strcmp(game->id,id))return (game->flags&1)&&game->rom[0]?game->rom:NULL;
 }
 return NULL;
}
static void update_assets(struct mp_runtime *r)
{for(unsigned i=0;i<r->count;i++){struct runtime_game *g=&r->games[i];r->cards[i].art=g->image.art.width?&g->image.art:NULL;r->assets[i]=(struct mp_game_assets){g->disk.id,r->cards[i].art,g->background.art.width?&g->background.art:NULL,g->image.identity,g->background.identity};}}
static int visible_sources(struct mp_runtime *r,const char *root,unsigned selected)
{int changed=0;unsigned first=selected>4?selected-4:0,last=selected+5;if(last>r->count)last=r->count;for(unsigned i=first;i<last;i++){unsigned before=r->games[i].image.art.width;(void)art_load(&r->games[i].image,root,r->games[i].disk.asset,"card");changed|=before!=r->games[i].image.art.width;}for(unsigned i=selected?selected-1:0;i<r->count&&i<=selected+1;i++){unsigned before=r->games[i].background.art.width;(void)art_load(&r->games[i].background,root,r->games[i].disk.asset,"background");changed|=before!=r->games[i].background.art.width;}update_assets(r);return changed;}
static int load_catalog(struct mp_runtime *r,const char *root)
{char path[1024];snprintf(path,sizeof path,"%s%s/catalog.mpl",root,library_source(root));size_t size;void *data=read_file(path,16*1024*1024,&size);if(!data||size<sizeof(struct mp_catalog_header)){free(data);return -1;}struct mp_catalog_header h;memcpy(&h,data,sizeof h);if(memcmp(h.magic,"MPLIB1\0",8)||h.version!=1||h.count>MP_LIBRARY_MAX||h.bytes!=h.count*sizeof(struct mp_disk_game)||size!=sizeof h+h.bytes||mp_crc32((char *)data+sizeof h,h.bytes)!=h.crc){free(data);return -1;}r->games=calloc(h.count?h.count:1,sizeof *r->games);if(!r->games){free(data);return -1;}r->count=h.count;for(unsigned i=0;i<h.count;i++){memcpy(&r->games[i].disk,(char *)data+sizeof h+i*sizeof(struct mp_disk_game),sizeof(struct mp_disk_game));if(!valid_game(&r->games[i].disk)){free(data);return -1;}}free(data);if(setup(r))return -1;(void)stat(path,&r->catalog_stat);return 0;}

static void clear_catalog(struct mp_runtime *r)
{
 source_stop(r);
 for(unsigned i=0;i<r->count;i++){
  if(r->games[i].image.map){munmap(r->games[i].image.map,r->games[i].image.bytes);close(r->games[i].image.fd);}
  if(r->games[i].background.map){munmap(r->games[i].background.map,r->games[i].background.bytes);close(r->games[i].background.fd);}
 }
 free(r->games);free(r->cards);free(r->assets);free(r->system_map);r->system_map=NULL;memset(r->system_counts,0,sizeof r->system_counts);
 r->games=NULL;r->cards=NULL;r->assets=NULL;r->count=0;
}
static unsigned long long decode_clock(void)
{struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (unsigned long long)t.tv_sec*1000000+(unsigned long long)t.tv_nsec/1000;}
static int boot_decode(struct mp_runtime *r,struct mp_home_state *home)
{
 unsigned long long stamp=decode_clock();
 int fd=open("/minpocket-startup",O_RDONLY|O_CLOEXEC|O_NOFOLLOW);struct stat st;
 if(fd<0)return -1;
 if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<512||st.st_size>MP_HOME_SLOT_BYTES){close(fd);return -1;}
 size_t size=(size_t)st.st_size;
 unsigned char *file=mmap(NULL,size,PROT_READ,MAP_PRIVATE,fd,0);close(fd);
 if(file==MAP_FAILED)return -1;
 r->decode_us[0]=decode_clock()-stamp;stamp=decode_clock();
 struct mp_home_disk_header h;memcpy(&h,file,512);
 if(!mp_home_header_valid(&h)||size!=512+h.compressed_bytes||mp_crc32(file+512,h.compressed_bytes)!=h.crc){munmap(file,size);return -1;}
 r->decode_us[1]=decode_clock()-stamp;stamp=decode_clock();
 void *raw_data=calloc(1,h.raw_bytes);
 int decoded=raw_data?decode_home(&h,(char *)file+512,raw_data):-1;
 munmap(file,size);if(decoded!=(int)h.raw_bytes){free(raw_data);return -1;}
 r->decode_us[2]=decode_clock()-stamp;stamp=decode_clock();
 r->boot_raw=raw_data;struct mp_home_raw_header raw;
 if(h.raw_bytes<sizeof raw)return -1;
 memcpy(&raw,raw_data,sizeof raw);
 int native_frame=!memcmp(raw.magic,"MPVIEW4",8);
 int composite=native_frame||!memcmp(raw.magic,"MPVIEW3",8);int visible=composite||!memcmp(raw.magic,"MPVIEW2",8);
 if((!visible&&memcmp(raw.magic,"MPVIEW1",8))||raw.abi!=mp_home_abi()||!raw.count||raw.count>MP_HOME_VISIBLE_MAX||raw.selected>=raw.count||raw.reserved||raw.background_bytes!=960*720*4||raw.scroll<(visible?-2000000:0)||raw.scroll>2000000||raw.first>MP_LIBRARY_MAX-raw.count)return -1;
 size_t off=sizeof raw;struct mp_home_startup_geometry geometry={0};
 if(visible){
  if(h.raw_bytes-off<sizeof geometry)return -1;
  memcpy(&geometry,(char *)raw_data+off,sizeof geometry);off+=sizeof geometry;
  if(geometry.row_heading>geometry.row_height||geometry.row_height>8192)return -1;
 }
 r->count=raw.count;r->games=calloc(r->count,sizeof *r->games);
 if(!r->games){r->count=0;return -1;}
 for(unsigned i=0;i<r->count;i++){
  if(off+sizeof(struct mp_disk_game)+4>h.raw_bytes)return -1;
  memcpy(&r->games[i].disk,(char *)raw_data+off,sizeof(struct mp_disk_game));off+=sizeof(struct mp_disk_game);
  unsigned bytes;memcpy(&bytes,(char *)raw_data+off,4);off+=4;
  if(!valid_game(&r->games[i].disk)||bytes>h.raw_bytes-off)return -1;
  if(bytes&&art_memory(&r->games[i].image,(char *)raw_data+off,bytes))return -1;
  r->startup_images+=bytes!=0;
  off+=(bytes+3)&~3u;if(off>h.raw_bytes)return -1;
 }
 if(raw.background_bytes!=h.raw_bytes-off||setup(r))return -1;
 update_assets(r);mp_home_view_set_rows(home,r->rows,2);home->index[0]=home->previous[0]=raw.selected;home->captions[0].index=raw.selected;
 home->horizontal_px[0]=raw.scroll;home->horizontal[0]=(struct mp_ui_motion){.from=raw.scroll,.target=raw.scroll,.easing=MP_EASE_OUT_CUBIC};
 if(composite)home->startup_frame=(uint32_t *)((char *)raw_data+off);else home->startup_background=(uint32_t *)((char *)raw_data+off);
 home->startup_native=(unsigned)native_frame;
 struct mp_home_cache_resume resume;memcpy(&resume,h.reserved+sizeof(struct mp_home_blocks)+sizeof(struct mp_home_cache_theme),sizeof resume);r->resume_hint=!memcmp(resume.magic,"MPRSUM1",8);
 struct mp_home_cache_theme theme;memcpy(&theme,h.reserved+sizeof(struct mp_home_blocks),sizeof theme);
 if(composite&&!memcmp(theme.magic,"MPTVIEW1",8)){
  home->startup_hold=1;home->startup_theme=theme.theme;home->startup_font=theme.font;home->startup_icons=theme.icons;
  snprintf(r->boot_system,sizeof r->boot_system,"%s",theme.system);
 }
 home->startup_geometry=(unsigned)visible;home->startup_heading=geometry.row_heading;home->startup_row_height=geometry.row_height;
 r->startup_bytes=512+h.compressed_bytes;r->startup_raw_bytes=h.raw_bytes;
 r->decode_us[3]=decode_clock()-stamp;
 snprintf(home->startup_id,sizeof home->startup_id,"%s",r->games[raw.selected].disk.id);
 snprintf(r->boot_selected,sizeof r->boot_selected,"%s",r->games[raw.selected].disk.id);r->seen_generation=h.generation;r->boot_first=raw.first;return 0;
}
/* No grouping work or allocation occurs before the full catalog is ready. */
static int system_catalog(struct mp_runtime *r) {
 if(!r||!r->initialized)return 0;
 if(r->system_map)return 1;
 r->system_map=calloc(r->count?r->count:1,sizeof *r->system_map);
 if(!r->system_map)return 0;
 for(unsigned i=0;i<r->count;i++){
  struct mp_disk_game *g=&r->games[i].disk;
  r->system_map[i]=MP_LIBRARY_SYSTEM_COUNT;
  if((g->flags&1)&&g->rom[0]&&!(g->flags&2)){
   unsigned system=mp_library_system_for_path(g->rom);
   r->system_map[i]=system;++r->system_counts[system];
  }
 }
 return 1;
}
static unsigned system_identity(struct mp_runtime *r,unsigned index){
 for(unsigned i=0;i<MP_LIBRARY_SYSTEM_COUNT;i++)if(r->system_counts[i]){
  if(!index--)return i;
 }
 return MP_LIBRARY_SYSTEM_COUNT;
}
static unsigned library_system_count(void *context){
 struct mp_runtime *r=context;unsigned count=0;if(!system_catalog(r))return 0;
 for(unsigned i=0;i<MP_LIBRARY_SYSTEM_COUNT;i++)count+=r->system_counts[i]!=0;
 return count;
}
static int library_system(void *context,unsigned index,struct mp_home_system *out){
 struct mp_runtime *r=context;if(!system_catalog(r))return 0;
 unsigned id=system_identity(r,index);if(id>=MP_LIBRARY_SYSTEM_COUNT)return 0;
 *out=(struct mp_home_system){mp_library_systems[id].key,mp_library_systems[id].title,r->system_counts[id]};return 1;
}
static unsigned library_game_index(void *context,unsigned system,unsigned game){
 struct mp_runtime *r=context;if(!system_catalog(r))return ~0u;
 unsigned id=system_identity(r,system);if(id>=MP_LIBRARY_SYSTEM_COUNT)return ~0u;
 for(unsigned i=0;i<r->count;i++)if(r->system_map[i]==id&&!game--)return i;
 return ~0u;
}
struct mp_runtime *mp_runtime_boot(struct mp_home_state *home)
{
 struct mp_runtime *r=calloc(1,sizeof *r);if(!r)return NULL;
 if(boot_decode(r,home)){clear_catalog(r);free(r->boot_raw);r->boot_raw=NULL;r->startup_images=0;}
 home->library=(struct mp_home_library){r,library_system_count,library_system,library_game_index,library_image_source};
 active=r;unlink("/minpocket-startup");return r;
}
void mp_runtime_report(const struct mp_runtime *r)
{
 FILE *f=fopen("/run/minpocket-home.json","w");if(!f)return;
 fprintf(f,"{\"startup_loaded\":%s,\"startup_records\":%u,\"startup_generation\":%llu,\"startup_selected_id\":\"%s\",\"theme_abi\":%llu,\"startup_images\":%u,\"startup_bytes\":%u,\"startup_raw_bytes\":%u}\n",r&&r->boot_raw?"true":"false",r?r->count:0,r?r->seen_generation:0,r?r->boot_selected:"",mp_home_abi(),r?r->startup_images:0,r?r->startup_bytes:0,r?r->startup_raw_bytes:0);
 fclose(f);
 f=fopen("/run/minpocket-home-decode","w");if(f){
  fprintf(f,"map_us=%llu crc_us=%llu lz4_us=%llu parse_us=%llu\n",r?r->decode_us[0]:0,r?r->decode_us[1]:0,r?r->decode_us[2]:0,r?r->decode_us[3]:0);fclose(f);
 }
}
static void drop_maps(struct mp_runtime *r,unsigned selected)
{
 for(unsigned i=0;i<r->count;i++)if(i+16<selected||i>selected+16){
  struct mapped_art *a=&r->games[i].image,*b=&r->games[i].background;
  if(a->map)madvise(a->map,a->bytes,MADV_DONTNEED);
  if(b->map)madvise(b->map,b->bytes,MADV_DONTNEED);
 }
}
int mp_runtime_poll(struct mp_runtime *r,struct mp_home_state *home,unsigned long long now)
{
 if(!r)return 0;
 int changed=source_drain(r);source_request(r,home->index[0]);if(now<r->next_poll)return changed;
 if(r->initialized&&mp_home_view_wait(home,now)!=UINT_MAX){r->next_poll=now+100;return changed;}
 r->next_poll=now+500;
 if(r->child){int status;pid_t done=waitpid(r->child,&status,WNOHANG);if(done==r->child||(done<0&&errno==ECHILD))r->child=0;}
 struct stat data;
 if (!r->data_device || stat("/media/Data", &data) || data.st_dev != r->data_device) {
  r->data_device = 0;
  if (!mp_asset_data_ready(NULL) || stat("/media/Data", &data)) {
   if (home->startup_geometry) r->next_poll = now + 16;
   return 0;
  }
  r->data_device = data.st_dev;
 }
 char selected[80];snprintf(selected,sizeof selected,"%s",home->rows[0].cards[home->index[0]].id);
 int scroll=home->horizontal_px[0]+(int)r->boot_first*(int)(mp_home_layout_default.card_width+mp_home_layout_default.card_gap);struct stat st;
 if(!stat(MP_DATA_ROOT MP_DATA_LIBRARY "/catalog.mpl",&st)&&(!r->initialized||st.st_mtim.tv_sec!=r->catalog_stat.st_mtim.tv_sec||st.st_mtim.tv_nsec!=r->catalog_stat.st_mtim.tv_nsec||st.st_size!=r->catalog_stat.st_size||st.st_ino!=r->catalog_stat.st_ino)){
  struct mp_runtime next={0};
  if(!load_catalog(&next,"/media/Data")&&next.count){
   unsigned saved_row=home->row,saved_vertical=(unsigned)home->vertical_px;
   unsigned previous = home->index[0] + r->boot_first;
   unsigned selection=0;
   int selection_found = 0;
   for(unsigned i=0;i<next.count;i++)if(!strcmp(selected,next.games[i].disk.id)){
    selection=i;selection_found=1;break;
   }
   int stride = (int)(mp_home_layout_default.card_width + mp_home_layout_default.card_gap);
   scroll = selection_found ? scroll + ((int)selection - (int)previous) * stride : 0;
   if (scroll < 0) scroll = 0;
   (void)visible_sources(&next,"/media/Data",selection);
   mp_home_view_dispose(home);
   clear_catalog(r);r->games=next.games;r->cards=next.cards;r->assets=next.assets;r->count=next.count;
   r->console=next.console;r->rows[0]=next.rows[0];r->rows[1]=next.rows[1];r->rows[1].cards=&r->console;
   r->catalog_stat=next.catalog_stat;r->initialized=1;r->boot_first=0;active=r;
   mp_home_view_set_rows(home,r->rows,2);home->index[0]=home->previous[0]=selection;home->captions[0].index=selection;
   home->catalog_ready=1;
   if(r->boot_system[0]){unsigned systems=library_system_count(r);for(unsigned i=0;i<systems;i++){struct mp_home_system system;if(library_system(r,i,&system)&&!strcmp(system.key,r->boot_system)){home->library_system=i;break;}}r->boot_system[0]=0;}
   if(saved_row<home->count){home->row=saved_row;home->vertical_px=(int)saved_vertical;home->vertical=(struct mp_ui_motion){.from=(int)saved_vertical,.target=(int)saved_vertical,.easing=MP_EASE_OUT_CUBIC};for(unsigned row=0;row<home->count;row++){int focus=row==saved_row?1000:0;home->focus_px[row]=focus;home->focus[row]=(struct mp_ui_motion){.from=focus,.target=focus,.easing=MP_EASE_OUT_CUBIC};}}
   home->horizontal_px[0]=scroll;home->horizontal[0]=(struct mp_ui_motion){.from=scroll,.target=scroll,.easing=MP_EASE_OUT_CUBIC};
   mp_home_assets_start(home,MP_DATA_ROOT MP_DATA_CACHE "/Assets/v1",mp_asset_data_ready,NULL);changed=1;
  }else clear_catalog(&next);
 }
 if(r->count){unsigned selection=home->index[0];if(selection>=r->count)selection=0;if(!r->source)changed|=visible_sources(r,"/media/Data",selection);drop_maps(r,selection);}
 const char *id=home->rows[0].cards[home->index[0]].id;
 struct mp_home_system system={0};if(r->initialized)(void)library_system(r,home->library_system,&system);
 const char *key=system.key?system.key:"";
 struct mp_home_cache_policy policy=mp_home_cache_settings(MP_DATA_ROOT);
 if(policy.fingerprint!=r->policy_fingerprint){r->policy_fingerprint=policy.fingerprint;r->next_job=now;}
 if(strcmp(r->selected,id)||r->scroll!=home->horizontal_px[0]||strcmp(r->selected_system,key)){snprintf(r->selected,sizeof r->selected,"%s",id);snprintf(r->selected_system,sizeof r->selected_system,"%s",key);r->scroll=home->horizontal_px[0];r->next_job=now+1500;}
 if(!r->child&&now>=r->next_job){
  r->next_job=now+10000;char value[32];snprintf(value,sizeof value,"%d",r->scroll);pid_t pid=fork();
  if(!pid){execl(MP_SYSTEM_LIBRARY_TOOL,"minpocket-library","refresh","/media/Data",r->selected,value,r->selected_system,(char *)NULL);_exit(127);}
  if(pid>0)r->child=pid;
 }
 return changed;
}
int mp_runtime_boot_resume_hint(const struct mp_runtime *r){return r&&r->resume_hint;}
int mp_runtime_prepare_boot_cache(struct mp_runtime *r,struct mp_home_state *home,unsigned timeout_ms)
{
 if(!r||!r->initialized||!home||!timeout_ms)return -1;
 unsigned long long deadline=decode_clock()+(unsigned long long)timeout_ms*1000;
 /* Normal shutdown can wait for an appearance commit. Critical battery
  * shutdown never calls this function and retains its existing deadline. */
 if(r->child){
  while(waitpid(r->child,NULL,WNOHANG)==0){if(decode_clock()>=deadline)return -1;usleep(10000);}
  r->child=0;
 }
 struct mp_home_system system={0};(void)library_system(r,home->library_system,&system);
 char scroll[32];snprintf(scroll,sizeof scroll,"%d",home->horizontal_px[0]);
 pid_t child=fork();if(!child){execl(MP_SYSTEM_LIBRARY_TOOL,"minpocket-library","refresh",MP_DATA_ROOT,home->rows[0].cards[home->index[0]].id,scroll,system.key?system.key:"",(char *)NULL);_exit(127);}
 if(child<0)return -1;
 int status;for(;;){pid_t done=waitpid(child,&status,WNOHANG);if(done==child)return WIFEXITED(status)&&WEXITSTATUS(status)==0?0:-1;if(done<0&&errno!=EINTR)return -1;if(decode_clock()>=deadline){r->child=child;return -1;}usleep(10000);}
}

#ifdef MP_LIBRARY_TOOL
#include "library-source.h"
#include "rom-cache.h"
#include "save-backup.h"
#include <sys/syscall.h>
#include <sys/statvfs.h>
static void idle_priority(void)
{ (void)setpriority(PRIO_PROCESS,0,19);(void)syscall(SYS_ioprio_set,1,0,3<<13); }

static uint32_t games_serial(void)
{ char device[256];return mp_library_games_device(MP_GAMES_ROOT,device,sizeof device)?0:mp_library_volume_serial(device); }

/* 1 copied, 0 already cached (last played updated), -1 not cacheable or card missing. */
static int rom_cache_add(const char *rom)
{
 if(!mp_library_games_present(MP_GAMES_ROOT))return -1;
 return mp_rom_cache_add(MP_DATA_ROOT,rom,(long long)time(NULL),games_serial());
}

/* Copy every requested game. Done or not cacheable (too big, gone, unsafe): the request goes.
 * A card pulled mid-copy keeps the requests for the next idle period. */
static void rom_cache_pending(void)
{
 char rom[MP_ROM_CACHE_PATH];int added=0;
 while(mp_library_games_present(MP_GAMES_ROOT)&&mp_rom_cache_pending_next(MP_DATA_ROOT,rom)){
  if(rom_cache_add(rom)>0)added=1;
  if(!mp_library_games_present(MP_GAMES_ROOT)||mp_rom_cache_pending_done(MP_DATA_ROOT,rom))break;
 }
 if(added)(void)mp_runtime_index(MP_DATA_ROOT);   /* refresh the "on device" flags */
}

static volatile sig_atomic_t backup_stop;
static void backup_signal(int signal){(void)signal;backup_stop=1;}

/* eMMC todo 8.4. Due (daily, hourly after a failure) and changed: copy Saves/States to the games card inside a
 * short write window. Skipped while another write window is open (the card is not read-only). */
static int save_backup(int force)
{
 long long now=(long long)time(NULL);
 if(!force&&!mp_save_backup_due(MP_DATA_ROOT,now))return MP_SAVE_BACKUP_UNCHANGED;
 struct mp_save_backup_state st;(void)mp_save_backup_state_read(MP_DATA_ROOT,&st);
 struct mp_save_backup_scan scan;int result=MP_SAVE_BACKUP_FAILED;
 struct statvfs fs;char device[256];
 /* Legacy layouts keep saves and games on the same card: nothing to back up to. */
 if(access(MP_LIBRARY_V3_MARKER,F_OK))result=MP_SAVE_BACKUP_UNCHANGED;
 else if(mp_save_backup_scan(MP_DATA_ROOT,&scan)){}
 else if(!scan.files||(st.success&&scan.signature==st.signature))result=MP_SAVE_BACKUP_UNCHANGED;
 /* No card, or a File Manager write window is open: try again later. */
 else if(mp_library_games_device(MP_GAMES_ROOT,device,sizeof device)||statvfs(MP_GAMES_ROOT,&fs)||!(fs.f_flag&ST_RDONLY)){}
 else{
  struct sigaction action={.sa_handler=backup_signal},previous;sigemptyset(&action.sa_mask);
  (void)sigaction(SIGTERM,&action,&previous);
  if(!backup_stop&&!mp_library_storage("games-writable","")){
   unsigned skipped=0;
   result=mp_save_backup_run(MP_DATA_ROOT,MP_GAMES_ROOT "/" MP_SAVE_BACKUP_DIR,(time_t)now,&scan,&backup_stop,&skipped);
   int games=open(MP_GAMES_ROOT,O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(games>=0){if(syncfs(games))result=MP_SAVE_BACKUP_FAILED;close(games);}
   if(mp_library_storage("games-readonly",""))result=MP_SAVE_BACKUP_FAILED;
   if(skipped)fprintf(stderr,"MinPocket: save backup skipped %u files the card cannot name\n",skipped);
  }
  (void)sigaction(SIGTERM,&previous,NULL);
 }
 st.attempt=now;st.result=result;
 if(result==MP_SAVE_BACKUP_OK){st.success=now;st.signature=scan.signature;}
 (void)mp_save_backup_state_write(MP_DATA_ROOT,&st);
 return result;
}

static int ensure_library(const char *root)
{
 int fd=open(root,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
 if(fd<0)return -1;
 int result=mp_library_prepare_user_directories(fd);
 close(fd);
 if(result)return -1;
 char path[1024];
 snprintf(path,sizeof path,"%s" MP_DATA_SYSTEM,root);
 if(mkdir(path,0700)&&errno!=EEXIST)return -1;
 snprintf(path,sizeof path,"%s" MP_DATA_LIBRARY,root);
 return mkdir(path,0700)&&errno!=EEXIST?-1:0;
}
static int write_catalog(struct mp_runtime *r,const char *root,unsigned long long generation)
{
 size_t bytes=r->count*sizeof(struct mp_disk_game),size=sizeof(struct mp_catalog_header)+bytes;
 unsigned char *data=calloc(1,size);if(!data)return -1;
 for(unsigned i=0;i<r->count;i++)memcpy(data+sizeof(struct mp_catalog_header)+i*sizeof(struct mp_disk_game),&r->games[i].disk,sizeof(struct mp_disk_game));
 struct mp_catalog_header h={.magic="MPLIB1",.version=1,.count=r->count,.bytes=(unsigned)bytes,.generation=generation};
 h.crc=mp_crc32(data+sizeof h,bytes);memcpy(data,&h,sizeof h);
 char path[1024];snprintf(path,sizeof path,"%s" MP_DATA_LIBRARY "/catalog.mpl",root);
 int rc=atomic_file(path,data,size);free(data);
 if(!rc){int fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd>=0){share_with_apps(fd);close(fd);}}
 return rc;
}
static int import_catalog(const char *root,const char *source)
{
 struct mp_runtime r={0};if(load_catalog(&r,source)){clear_catalog(&r);return -1;}
 char path[1024];snprintf(path,sizeof path,"%s" MP_DATA_LIBRARY "/Assets",root);
 if(mkdir(path,0700)&&errno!=EEXIST){clear_catalog(&r);return -1;}
 int rc=-1;
 for(unsigned i=0;i<r.count;i++){
  struct runtime_game *g=&r.games[i];if(!g->disk.asset[0])continue;
  const char *roles[]={"card","background"};struct mapped_art *art[]={&g->image,&g->background};
  for(unsigned role=0;role<2;role++){
   if(art_load(art[role],source,g->disk.asset,roles[role]))goto done;
   if(snprintf(path,sizeof path,"%s" MP_DATA_LIBRARY "/Assets/%s.%s.mps",root,g->disk.asset,roles[role])>=(int)sizeof path||atomic_file(path,art[role]->map,art[role]->bytes))goto done;
  }
 }
 rc=write_catalog(&r,root,(unsigned long long)time(NULL));
 done:clear_catalog(&r);return rc;
}
static const char *console_for(const char *name)
{
 const char *dot=strrchr(name,'.');if(!dot)return NULL;
 if(!strcasecmp(dot,".zip"))return "Archive";
 if(!strcasecmp(dot,".gba"))return "GBA";
 if(!strcasecmp(dot,".sfc")||!strcasecmp(dot,".smc"))return "SNES";
 if(!strcasecmp(dot,".gb"))return "GB";
 if(!strcasecmp(dot,".gbc"))return "GBC";
 if(!strcasecmp(dot,".nes"))return "NES";
 if(!strcasecmp(dot,".md")||!strcasecmp(dot,".gen"))return "MD";
 if(!strcasecmp(dot,".chd")||!strcasecmp(dot,".cue")||!strcasecmp(dot,".iso")||!strcasecmp(dot,".pbp")||!strcasecmp(dot,".m3u"))return "Disc";
 return NULL;
}
/* Match known system folders before using a file extension as a hint.
 * ZIP and disc image extensions can belong to several systems. */
static const char *folder_console(const char *folder)
{
 static const struct { const char *alias, *system; } aliases[] = {
  {"gba","GBA"}, {"gameboyadvance","GBA"}, {"nintendogameboyadvance","GBA"},
  {"gb","GB"}, {"gameboy","GB"}, {"nintendogameboy","GB"},
  {"gbc","GBC"}, {"gameboycolor","GBC"}, {"nintendogameboycolor","GBC"},
  {"sfc","SNES"}, {"snes","SNES"}, {"supernintendo","SNES"}, {"superfamicom","SNES"},
  {"nes","NES"}, {"fc","NES"}, {"famicom","NES"},
  {"md","MD"}, {"gen","MD"}, {"genesis","MD"}, {"megadrive","MD"},
  {"ps","PS1"}, {"ps1","PS1"}, {"psx","PS1"}, {"playstation","PS1"}, {"sonyplaystation","PS1"},
  {"ps2","PS2"}, {"playstation2","PS2"}, {"sonyplaystation2","PS2"},
  {"psp","PSP"}, {"sonypsp","PSP"}, {"nds","NDS"}, {"nintendods","NDS"},
  {"n64","N64"}, {"nintendo64","N64"}, {"dc","Dreamcast"}, {"dreamcast","Dreamcast"},
  {"segadreamcast","Dreamcast"}, {"arcade","Arcade"}, {"fbneo","Arcade"}, {"mame","Arcade"},
 };
 char name[256];
 const char *tag = strrchr(folder, '(');
 size_t len = strlen(folder);
 if (tag && len && folder[len - 1] == ')') {
  size_t tag_length = (size_t)(folder + len - tag - 2);
  for (size_t i = 0; i < sizeof aliases / sizeof aliases[0]; ++i)
   if (tag_length == strlen(aliases[i].alias) && !strncasecmp(tag + 1, aliases[i].alias, tag_length))
    return aliases[i].system;
  len = (size_t)(tag - folder);
 }
 size_t n = 0;
 for (size_t i = 0; i < len && n < sizeof name - 1; ++i) {
  unsigned char c = (unsigned char)folder[i];
  if (isalnum(c)) name[n++] = (char)tolower(c);
 }
 name[n] = 0;
 for (size_t i = 0; i < sizeof aliases / sizeof aliases[0]; ++i)
  if (!strcmp(name, aliases[i].alias)) return aliases[i].system;
 return NULL;
}

static int scan_games(struct mp_runtime *r, const char *root, const char *relative,
                      const char *prefix, const char *system, unsigned depth)
{
 if(depth>4)return 0;
 char path[1024];if(snprintf(path,sizeof path,"%s/%s",root,relative)>=(int)sizeof path)return -1;
 struct dirent **list=NULL;int count=scandir(path,&list,NULL,alphasort);if(count<0)return errno==ENOENT?0:-1;
 int changed=0;
 for(int i=0;i<count;i++){
  const char *name=list[i]->d_name;
  char rel[512],full[1024];struct stat st;
  if(name[0]=='.'||snprintf(rel,sizeof rel,"%s/%s",relative,name)>=(int)sizeof rel||snprintf(full,sizeof full,"%s/%s",root,rel)>=(int)sizeof full||lstat(full,&st))goto next;
  if(S_ISDIR(st.st_mode)){
   int rc=scan_games(r,root,rel,prefix,depth==0?folder_console(name):system,depth+1);
   if(rc<0){changed=-1;goto finish;}changed|=rc;goto next;
  }
  if(!S_ISREG(st.st_mode))goto next;
  const char *console=console_for(name);if(!console)goto next;
  if(!strcmp(console,"Archive")||!strcmp(console,"Disc")) console=system?system:console;
  char catalog_path[sizeof r->games[0].disk.rom];
  if(snprintf(catalog_path,sizeof catalog_path,"%s%s",prefix,rel)>=(int)sizeof catalog_path)goto next;
  for(unsigned j=0;j<r->count;j++)if(!strcmp(r->games[j].disk.rom,catalog_path))goto next;
  if(r->count>=MP_LIBRARY_MAX)goto next;
  struct runtime_game *games=realloc(r->games,(r->count+1)*sizeof *games);if(!games){changed=-1;goto finish;}r->games=games;
  struct mp_disk_game *g=&r->games[r->count++].disk;memset(&r->games[r->count-1],0,sizeof *games);
  unsigned long long id=14695981039346656037ull;for(const unsigned char *p=(const unsigned char *)catalog_path;*p;p++)id=(id^*p)*1099511628211ull;
  snprintf(g->id,sizeof g->id,"rom-%016llx",id);snprintf(g->rom,sizeof g->rom,"%s",catalog_path);g->flags=1;
  snprintf(g->title,sizeof g->title,"%.*s",(int)sizeof g->title-1,name);char *dot=strrchr(g->title,'.');if(dot)*dot=0;
  snprintf(g->metadata,sizeof g->metadata,"%s",console);changed=1;
 next:;
 }
 finish:for(int i=0;i<count;i++)free(list[i]);free(list);return changed;
}

static int scan_library_roots(struct mp_runtime *r, const char *root, const char *prefix)
{
 struct dirent **entries = NULL;
 int count = scandir(root, &entries, NULL, alphasort);
 if (count < 0) return errno == ENOENT ? 0 : -1;

 int changed = 0;
 for (int i = 0; i < count; ++i) {
  const char *name = entries[i]->d_name;
  char path[1024];
  struct stat st;
  if (changed >= 0 && mp_library_rom_directory(name, strlen(name)) &&
      snprintf(path, sizeof path, "%s/%s", root, name) < (int)sizeof path &&
      !lstat(path, &st) && S_ISDIR(st.st_mode)) {
   int result = scan_games(r, root, name, prefix, NULL, 0);
   changed = result < 0 ? -1 : changed | result;
  }
  free(entries[i]);
 }
 free(entries);
 return changed;
}

static int scan_secondary(struct mp_runtime *r, const char *root)
{
 struct dirent **entries = NULL;
 int count = scandir(root, &entries, NULL, alphasort);
 if (count < 0) return errno == ENOENT ? 0 : -1;

 int changed = 0;
 for (int i = 0; i < count; ++i) {
  const char *volume = entries[i]->d_name;
  char path[1024], prefix[80];
  struct stat st;
  if (changed >= 0 && mp_library_sd2_volume(volume) &&
      snprintf(path, sizeof path, "%s/%s", root, volume) < (int)sizeof path &&
      !lstat(path, &st) && S_ISDIR(st.st_mode)) {
   snprintf(prefix, sizeof prefix, MP_SD2_ROM_PREFIX "%.*s/", 63, volume);
   int result = scan_library_roots(r, path, prefix);
   /* A card can disappear in the middle of the scan. Retry on the next pass. */
   changed = result < 0 ? -1 : changed | result;
  }
  free(entries[i]);
 }
 free(entries);
 return changed;
}

/* eMMC todo 7.1/7.3: per-game "on device" (valid cached copy) and "card missing" flags, and the empty-library
 * text. Returns 1 when anything changed. */
static int library_flags(struct mp_runtime *r,const char *root,int present)
{
 struct mp_rom_cache cache;if(mp_rom_cache_load(root,&cache))cache.count=0;
 int changed=0;
 for(unsigned i=0;i<r->count;i++){
  struct mp_disk_game *g=&r->games[i].disk;
  if(g->flags&2){
   const char *text=present?"Add games to the Roms folder on your SD card.":"Insert the games card to see your games.";
   if(strcmp(g->description,text)){snprintf(g->description,sizeof g->description,"%s",text);changed=1;}
   continue;
  }
  if(!(g->flags&1))continue;
  int k=mp_library_is_sd2(g->rom)?-1:mp_rom_cache_find(&cache,g->rom);
  int cached=k>=0&&mp_rom_cache_valid(root,&cache.entries[k],present);
  unsigned flags=(g->flags&~(MP_LIBRARY_FLAG_CACHED|MP_LIBRARY_FLAG_MISSING))|
                 (cached?MP_LIBRARY_FLAG_CACHED:0)|(!present&&!cached?MP_LIBRARY_FLAG_MISSING:0);
  if(flags!=g->flags){g->flags=flags;changed=1;}
 }
 return changed;
}
static int index_library(const char *root, const char *secondary)
{
 if(ensure_library(root))return -1;
 struct mp_runtime r={0};int existed=!load_catalog(&r,root),changed=!existed;
 int was_empty=existed&&r.count==1&&(r.games[0].disk.flags&2)&&
               (strstr(r.games[0].disk.description,"Roms folder")||strstr(r.games[0].disk.description,"games card"));
 if(!existed)clear_catalog(&r);
 /* eMMC todo 7.2/7.3: the catalog on `data` is the persistent index. Without the games card it is kept as is (no
  * prune, no scan); with an unchanged card signature (serial, write generation, ROM folder times) no rescan. */
 struct mp_library_source source;mp_library_source_read(root,MP_GAMES_ROOT,secondary,&source);
 if(existed&&(!source.present||mp_library_source_unchanged(root,&source))){
  int rc=library_flags(&r,root,source.present)?write_catalog(&r,root,(unsigned long long)time(NULL)):0;
  clear_catalog(&r);return rc;
 }
 for(unsigned i=0;i<r.count;){
  struct mp_disk_game *g=&r.games[i].disk;
  int fd=(g->flags&1)?mp_library_open_rom(root,secondary,g->rom):-1;
  if(fd>=0)close(fd);
  if((g->flags&2)||((g->flags&1)&&fd<0)){memmove(&r.games[i],&r.games[i+1],(--r.count-i)*sizeof *r.games);changed=1;}else i++;
 }
 int scan=scan_library_roots(&r,root,"");if(scan<0){clear_catalog(&r);return -1;}changed|=scan;
 if(secondary){
  scan=scan_secondary(&r,secondary);
  if(scan<0){clear_catalog(&r);return -1;}
  changed|=scan;
 }
 if(!r.count){
  struct runtime_game *games=realloc(r.games,sizeof *games);if(!games){clear_catalog(&r);return -1;}r.games=games;r.count=1;memset(games,0,sizeof *games);
  snprintf(games[0].disk.id,sizeof games[0].disk.id,"library-empty");snprintf(games[0].disk.title,sizeof games[0].disk.title,"No games yet");
  snprintf(games[0].disk.description,sizeof games[0].disk.description,"Add games to the Roms folder on your SD card.");games[0].disk.flags=2;
  changed=!was_empty;
 }
 changed|=library_flags(&r,root,source.present);
 int rc=changed?write_catalog(&r,root,(unsigned long long)time(NULL)):0;clear_catalog(&r);
 if(!rc)(void)mp_library_source_record(root,&source);
 return rc;
}
int mp_runtime_index(const char *root)
{
 const char *secondary = NULL;
 if (!strcmp(root, MP_DATA_ROOT)) {
  mp_library_mount_sd2();
  secondary = MP_SD2_ROOT;
 }
 return index_library(root, secondary);
}
static int publish_system(const char *root,const char *selected,int scroll,const char *output,const char *system_key)
{
 struct mp_runtime r={0};if(load_catalog(&r,root)||!r.count){clear_catalog(&r);return -1;}
 struct mp_home_cache_policy policy=mp_home_cache_policy(root);
#ifndef MP_HOME_THEME_CACHE
 (void)system_key;
#endif
 unsigned index=0;for(unsigned i=0;i<r.count;i++)if(!strcmp(selected,r.games[i].disk.id))index=i;
 unsigned first=index>3?index-3:0,last=first+MP_HOME_VISIBLE_MAX;if(last>r.count)last=r.count;
 unsigned original_first=first,original_count=last-first;
 for(unsigned i=first;i<last;i++)(void)art_load(&r.games[i].image,root,r.games[i].disk.asset,"card");
 update_assets(&r);
 struct mp_home_state *prepared=calloc(1,sizeof *prepared);if(!prepared){clear_catalog(&r);return -1;}
 mp_home_view_init(prepared);
 struct mp_home_row rows[]={{"games","Games",r.cards+first,original_count},{"consoles",MP_HOME_SECONDARY_TITLE,&r.console,1}};
 if(mp_home_view_set_rows(prepared,rows,2)){free(prepared);clear_catalog(&r);return -1;}
 int stride=(int)mp_home_layout_default.card_width+(int)mp_home_layout_default.card_gap;
 prepared->index[0]=prepared->previous[0]=index-first;prepared->captions[0].index=index-first;
 prepared->horizontal_px[0]=scroll-(int)first*stride;
 if(prepared->horizontal_px[0]<0)prepared->horizontal_px[0]=0;
 struct mp_home_startup_plan plan;
 if(mp_home_view_startup_plan(prepared,&mp_home_layout_default,960,720,&plan)){free(prepared);clear_catalog(&r);return -1;}
 int adjusted_scroll=prepared->horizontal_px[0]-(int)plan.first*stride;
 /* A negative local scroll is legal in MPVIEW2; its absolute catalog scroll
  * remains nonnegative. This preserves the exact sub-card viewport position. */
 first=original_first+plan.first;last=original_first+plan.last;unsigned count=last-first;
#ifdef MP_HOME_THEME_CACHE
 /* The full SDK-rendered image contains all visible content. One semantic
  * record is sufficient for boot selection and the later catalog handoff. */
 first=index;last=index+1;count=1;adjusted_scroll=0;plan.visible_mask=0;
#endif
 unsigned char *raw=calloc(1,MP_HOME_RAW_MAX);if(!raw){free(prepared);clear_catalog(&r);return -1;}
 struct mp_home_raw_header view={.magic="MPVIEW3",.count=count,.selected=index-first,.scroll=adjusted_scroll,.first=first,.background_bytes=960*720*4,.abi=mp_home_abi()};
#ifdef MP_HOME_THEME_CACHE
 memcpy(view.magic,"MPVIEW4",8);
#endif
 struct mp_home_startup_geometry geometry={plan.row_heading,plan.row_height};
 memcpy(raw,&view,sizeof view);memcpy(raw+sizeof view,&geometry,sizeof geometry);size_t off=sizeof view+sizeof geometry;int rc=-1;
 for(unsigned i=first;i<last;i++){
  struct runtime_game *g=&r.games[i];
  unsigned bytes=plan.visible_mask&(1u<<(i-original_first))?(unsigned)g->image.bytes:0;
  if(off+sizeof g->disk+4+((bytes+3)&~3u)+view.background_bytes>MP_HOME_RAW_MAX)goto done;
  struct mp_disk_game record={0};
  memcpy(record.id,g->disk.id,sizeof record.id);memcpy(record.title,g->disk.title,sizeof record.title);record.flags=g->disk.flags;
  if(i==index){memcpy(record.metadata,g->disk.metadata,sizeof record.metadata);memcpy(record.description,g->disk.description,sizeof record.description);}
  memcpy(raw+off,&record,sizeof record);off+=sizeof record;memcpy(raw+off,&bytes,4);off+=4;
  if(bytes)memcpy(raw+off,g->image.map,bytes);
  off+=(bytes+3)&~3u;
 }
 if(off+view.background_bytes>MP_HOME_RAW_MAX)goto done;
 struct mapped_art *bg=&r.games[index].background;(void)art_load(bg,root,r.games[index].disk.asset,"background");
 /* The asset table was built before the background was mapped. Rebuild it so the snapshot's
  * selected-game background binding (mp_game_background) sees the fanart, as the live Home does.
  * The refresh state format number was bumped (7: fanart; 8: reserved description lines; 9: file-name titles, games row height) so stale snapshots rebuild once. */
 update_assets(&r);
 uint32_t *pixels=(uint32_t *)(raw+off);const struct mp_home_layout *l=&mp_home_layout_default;
 unsigned long long bg_start=decode_clock(),bg_us=0,compress_start=0,compress_us=0;
 if(bg->art.width){
  struct mp_asset_spec spec={&bg->art,bg->identity,MP_ASSET_CURVED_BACKGROUND,960,720,mp_theme_default.status.box.background,l->mask_clear_left_percent,l->mask_vertical_inset_percent,l->mask_text_shade_percent};char cache[1024];
  if(snprintf(cache,sizeof cache,"%s" MP_DATA_CACHE "/Assets/v1",root)>=(int)sizeof cache)goto done;
  if(mp_asset_read_prepared(cache,&spec,pixels)&&mp_asset_prepare_pixels(&spec,pixels))goto done;
 }
 else for(unsigned i=0;i<960*720;i++)pixels[i]=mp_theme_default.status.box.background;
 /* Store the complete default pixel scene. No extra raw/boot bytes are needed.
  * The renderer retains MPVIEW1/2 compatibility and invalidates this frame on
  * input, style changes or library replacement after the refresh boundary. */
 uint32_t *frame=malloc(view.background_bytes);if(!frame)goto done;
 prepared->startup_background=pixels;prepared->startup_geometry=1;prepared->startup_heading=plan.row_heading;prepared->startup_row_height=plan.row_height;
 snprintf(prepared->startup_id,sizeof prepared->startup_id,"%s",r.games[index].disk.id);
 struct mp_font_surface frame_surface={frame,960,720,720,1};
#ifdef MP_HOME_THEME_CACHE
 /* Store native scanout order. Boot can copy one contiguous image instead of
  * reversing 960 columns in separate framebuffer writes. No pixels change. */
 frame_surface.pixels=frame+959*720;frame_surface.x_stride=-720;
 if(mp_theme_configure(policy.theme)||mp_style_configure(policy.font,policy.icons)){free(frame);goto done;}
 mp_ui_appearance_configure((mp_ui_appearance_policy){0,1,(int)policy.hints});
 r.initialized=1;active=&r;
 if(mp_home_view_set_rows(prepared,r.rows,2)){free(frame);goto done;}
 prepared->index[0]=prepared->previous[0]=index;
 prepared->horizontal_px[0]=scroll;prepared->theme_now=1000;
 prepared->library=(struct mp_home_library){&r,library_system_count,library_system,library_game_index,library_image_source};
 unsigned systems=library_system_count(&r);
 for(unsigned i=0;i<systems;i++){struct mp_home_system system;if(library_system(&r,i,&system)&&!strcmp(system.key,system_key)){prepared->library_system=i;break;}}
 if(mp_home_view_snapshot(prepared,&frame_surface)){free(frame);goto done;}
 mp_ui_scene_destroy(prepared->theme_scene);prepared->theme_scene=NULL;
#else
 mp_home_view_draw(prepared,&mp_theme_default,l,&frame_surface,NULL,NULL);
#endif
 memcpy(pixels,frame,view.background_bytes);free(frame);
 bg_us=decode_clock()-bg_start;
 off+=view.background_bytes;
 unsigned char *file=calloc(1,MP_HOME_SLOT_BYTES);if(!file)goto done;
 struct mp_asset_blocks encoded={0};compress_start=decode_clock();
 int compressed=mp_asset_compress(raw,off,file+512,MP_HOME_SLOT_BYTES-512,&encoded);
 /* Capacity/allocation failures can still use the existing one-block format.
  * Worker creation failures already preserve the same four blocks sequentially. */
 if(compressed<0){memset(&encoded,0,sizeof encoded);compressed=LZ4_compress_HC((char *)raw,(char *)file+512,(int)off,MP_HOME_SLOT_BYTES-512,12);}
 compress_us=decode_clock()-compress_start;
 if(compressed>0){
  struct mp_home_disk_header h={.magic="MPHOME1",.version=1,.header_bytes=512,.compressed_bytes=(unsigned)compressed,.raw_bytes=(unsigned)off,.abi=MP_HOME_ABI};
  if(encoded.count==MP_HOME_BLOCKS){
   struct mp_home_blocks blocks={.magic="MPLZ4B1",.count=MP_HOME_BLOCKS};
   for(unsigned i=0;i<MP_HOME_BLOCKS;i++){blocks.block[i].compressed_bytes=encoded.block[i].compressed_bytes;blocks.block[i].raw_bytes=encoded.block[i].raw_bytes;}
   memcpy(h.reserved,&blocks,sizeof blocks);
  }
#ifdef MP_HOME_THEME_CACHE
  struct mp_home_system system={0};(void)library_system(&r,prepared->library_system,&system);
  struct mp_home_cache_theme theme={.magic="MPTVIEW1",.theme=policy.theme,.font=policy.font,.icons=policy.icons,.hints=policy.hints,.fingerprint=policy.fingerprint};
  snprintf(theme.system,sizeof theme.system,"%s",system.key?system.key:"");
  memcpy(h.reserved+sizeof(struct mp_home_blocks),&theme,sizeof theme);
#endif
  char checkpoint_directory[1024];struct mp_boot_checkpoint checkpoint;
  int length=snprintf(checkpoint_directory,sizeof checkpoint_directory,"%s","/var/lib/minpocket/applications/resume");
  if(length>0&&(size_t)length<sizeof checkpoint_directory&&!mp_checkpoint_peek(checkpoint_directory,&checkpoint)){
   struct mp_home_cache_resume resume={.magic="MPRSUM1"};memcpy(h.reserved+sizeof(struct mp_home_blocks)+sizeof(struct mp_home_cache_theme),&resume,sizeof resume);
  }
  if(mp_home_cache_policy(root).fingerprint!=policy.fingerprint){free(file);goto done;}
  h.crc=mp_crc32(file+512,(size_t)compressed);h.header_crc=mp_crc32(&h,sizeof h);memcpy(file,&h,sizeof h);
  rc=atomic_file(output,file,512+(size_t)compressed);
  if(!rc){struct rusage usage;memset(&usage,0,sizeof usage);(void)getrusage(RUSAGE_SELF,&usage);FILE *profile=fopen("/run/minpocket-cache-publish.json","w");if(profile){fprintf(profile,"{\"background_us\":%llu,\"compression_us\":%llu,\"raw_bytes\":%zu,\"compressed_bytes\":%u,\"blocks\":%u,\"background_quality\":60,\"peak_rss_kib\":%ld}\n",bg_us,compress_us,off,(unsigned)compressed,encoded.count?encoded.count:1,(long)usage.ru_maxrss);fclose(profile);}}
 }
 free(file);
 done:free(prepared);free(raw);clear_catalog(&r);active=NULL;return rc;
}
int mp_runtime_publish(const char *root,const char *selected,int scroll,const char *output){return publish_system(root,selected,scroll,output,"");}
static int exact_io(int fd,void *data,size_t bytes,off_t offset,int writing)
{
 size_t off=0;while(off<bytes){ssize_t n=writing?pwrite(fd,(char *)data+off,bytes-off,offset+(off_t)off):pread(fd,(char *)data+off,bytes-off,offset+(off_t)off);if(n<0&&errno==EINTR)continue;if(n<=0)return -1;off+=(size_t)n;}return 0;
}
static int startup_partition_open(int seed,unsigned long long *length)
{
 /* Only the last 8 MiB of the MP1 SD `misc` partition (layout v3 p2) are writable. Never search generic mmcblk devices. */
 if(!seed){char cmd[8192];FILE *stream=fopen("/proc/cmdline","r");if(!stream)return -1;int enabled=fgets(cmd,sizeof cmd,stream)&&strstr(cmd," minpocket.startup_handoff=1");fclose(stream);if(!enabled)return -1;}
 glob_t paths={0};const char *pattern="/sys/bus/platform/devices/fe2b0000.mmc/mmc_host/mmc*/mmc*:*/block/mmcblk*/mmcblk*p2";
 if(glob(pattern,0,NULL,&paths)||paths.gl_pathc!=1){globfree(&paths);return -1;}
 char base[512];snprintf(base,sizeof base,"%s",paths.gl_pathv[0]);globfree(&paths);
 char attr[640],device[80],name[80];unsigned long long start=0,sectors=0;FILE *f;
 snprintf(attr,sizeof attr,"%s/start",base);f=fopen(attr,"r");if(f){if(fscanf(f,"%llu",&start)!=1)start=0;fclose(f);}
 snprintf(attr,sizeof attr,"%s/size",base);f=fopen(attr,"r");if(f){if(fscanf(f,"%llu",&sectors)!=1)sectors=0;fclose(f);}
 snprintf(attr,sizeof attr,"%s/uevent",base);f=fopen(attr,"r");int named=0;if(f){while(fgets(name,sizeof name,f))if(!strcmp(name,"PARTNAME=misc\n"))named=1;fclose(f);}
 if(start!=24576||sectors!=32768||!named)return -1;
 snprintf(device,sizeof device,"/dev/%s",strrchr(base,'/')+1);
 int fd=open(device,O_RDWR|O_CLOEXEC|O_NOFOLLOW);struct stat st;
 if(fd<0)return -1;
 if(fstat(fd,&st)||!S_ISBLK(st.st_mode)){close(fd);return -1;}
 *length=sectors;return fd;
}
static int clear_resume_header(struct mp_home_disk_header *h)
{
 if(!mp_home_header_valid(h))return 0;
 unsigned char *marker=h->reserved+sizeof(struct mp_home_blocks)+sizeof(struct mp_home_cache_theme);
 if(memcmp(marker,"MPRSUM1",8))return 0;
 memset(marker,0,sizeof(struct mp_home_cache_resume));h->header_crc=0;h->header_crc=mp_crc32(h,sizeof *h);return 1;
}
static int clear_resume_handoff(void)
{
 unsigned long long sectors;int fd=startup_partition_open(0,&sectors);if(fd<0)return -1;
 off_t base=(off_t)(sectors-MP_HOME_RESERVED_BLOCKS)*512;struct mp_home_disk_header headers[2],check;int valid[2],result=0;
 for(unsigned i=0;i<2;i++){if(exact_io(fd,&headers[i],512,base+(off_t)i*MP_HOME_SLOT_BYTES,0)){close(fd);return -1;}valid[i]=mp_home_header_valid(&headers[i]);}
 unsigned newest=valid[1]&&(!valid[0]||headers[1].generation>headers[0].generation)?1:0;
 /* Update the older copy first. A failed sector write always leaves the other copy untouched. */
 for(unsigned n=0;n<2;n++){unsigned i=n?newest:1-newest;if(!valid[i]||!clear_resume_header(&headers[i]))continue;off_t at=base+(off_t)i*MP_HOME_SLOT_BYTES;
  if(exact_io(fd,&headers[i],512,at,1)||fsync(fd)||exact_io(fd,&check,512,at,0)||memcmp(&check,&headers[i],512)){result=-1;break;}}
 close(fd);if(result)return result;
 fd=open(MP_DATA_ROOT MP_DATA_LIBRARY "/home.startup",O_RDWR|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return -1;
 struct stat st;if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<512)result=-1;
 else if(exact_io(fd,&check,512,0,0))result=-1;
 else if(clear_resume_header(&check)&&(exact_io(fd,&check,512,0,1)||fsync(fd)))result=-1;
 close(fd);return result;
}
int mp_runtime_write_slots(const char *path,int seed)
{
 unsigned long long sectors;int fd=startup_partition_open(seed,&sectors);if(fd<0)return -1;
 size_t size;unsigned char *file=read_file(path,MP_HOME_SLOT_BYTES,&size);if(!file){close(fd);return -1;}
 struct mp_home_disk_header h;if(size<512){close(fd);free(file);return -1;}memcpy(&h,file,512);
 if(!mp_home_header_valid(&h)||size!=512+h.compressed_bytes||mp_crc32(file+512,h.compressed_bytes)!=h.crc){close(fd);free(file);return -1;}
 int rc=-1;off_t offset=(off_t)(sectors-MP_HOME_RESERVED_BLOCKS)*512;
 struct mp_home_disk_header old[2];int valid[2]={0,0};
 for(unsigned i=0;i<2;i++){
  if(exact_io(fd,&old[i],512,offset+(off_t)i*MP_HOME_SLOT_BYTES,0))goto done;
  if(mp_home_header_valid(&old[i])){
   unsigned char *body=malloc(old[i].compressed_bytes);if(!body)goto done;
   valid[i]=!exact_io(fd,body,old[i].compressed_bytes,offset+(off_t)i*MP_HOME_SLOT_BYTES+512,0)&&mp_crc32(body,old[i].compressed_bytes)==old[i].crc;free(body);
  }else {unsigned char zero[512]={0};if(seed&&memcmp(&old[i],zero,512)&&memcmp(old[i].magic,"MPHOME1",8))goto done;}
 }
 unsigned newest=valid[1]&&(!valid[0]||old[1].generation>old[0].generation)?1:0;
 if(valid[newest]&&old[newest].crc==h.crc&&old[newest].compressed_bytes==h.compressed_bytes&&old[newest].raw_bytes==h.raw_bytes&&!memcmp(old[newest].reserved,h.reserved,sizeof h.reserved)){rc=0;goto done;}
 unsigned target=valid[newest]?1-newest:0;
 h.generation=valid[newest]?old[newest].generation+1:1;if(!h.generation)goto done;
 h.header_crc=0;h.header_crc=mp_crc32(&h,sizeof h);memcpy(file,&h,512);
 off_t slot=offset+(off_t)target*MP_HOME_SLOT_BYTES;unsigned char zero[512]={0};
 if(exact_io(fd,zero,512,slot,1)||fsync(fd)||exact_io(fd,file+512,size-512,slot+512,1)||fsync(fd)||exact_io(fd,file,512,slot,1)||fsync(fd))goto done;
 unsigned char *check=malloc(size);if(!check)goto done;rc=exact_io(fd,check,size,slot,0)||memcmp(check,file,size)?-1:0;free(check);
 done:close(fd);free(file);return rc;
}
int main(int argc,char **argv)
{
 /* Startup snapshots preserve the first-frame pixel renderer. */
 mp_style_configure(MP_STYLE_MONOGRAM,MP_STYLE_PIXELARTICONS);
 mp_theme_configure(0);
 if(argc==4&&!strcmp(argv[1],"storage"))return mp_library_storage(argv[2],argv[3]);
 if(argc==2&&!strcmp(argv[1],"resume-clear"))return clear_resume_handoff()?1:0;
 if(argc==2&&!strcmp(argv[1],"selftest")){if(mp_crc32("123456789",9)!=0xcbf43926)return 1;puts("IEEE CRC32 passed");return 0;}
 if(argc==3&&!strcmp(argv[1],"seed"))return mp_runtime_write_slots(argv[2],1)?1:0;
 if(argc==4&&!strcmp(argv[1],"import")&&!strcmp(argv[2],"/proc/1/root" MP_DATA_ROOT)){
  if(access(MP_DATA_LAYOUT_READY,F_OK))return 1;
  struct mp_runtime existing={0};
  int rc=load_catalog(&existing,argv[2]);
  unsigned count=existing.count;
  int placeholder=count==1&&!strcmp(existing.games[0].disk.id,"library-empty");
  clear_catalog(&existing);
  if(!rc&&count&&!placeholder)return 0;
 }

 int lock=-1;
 if(argc>=3){char path[1024];if(ensure_library(argv[2]))return 1;snprintf(path,sizeof path,"%s" MP_DATA_LIBRARY "/.index.lock",argv[2]);lock=open(path,O_CREAT|O_RDWR|O_CLOEXEC|O_NOFOLLOW,0660);if(lock<0||flock(lock,LOCK_EX|LOCK_NB))return 1;share_with_apps(lock);
  snprintf(path,sizeof path,"%s" MP_DATA_LIBRARY "/catalog.mpl",argv[2]);int catalog=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);struct stat owner;if(catalog>=0){if(!fstat(catalog,&owner)&&owner.st_uid!=2000)share_with_apps(catalog);close(catalog);}}
 errno=0;
 if(nice(19)==-1&&errno)perror("lower asset preparation priority");
 if(argc==4&&!strcmp(argv[1],"import"))return import_catalog(argv[2],argv[3])?1:0;
 if((argc==6||argc==7)&&!strcmp(argv[1],"publish"))return publish_system(argv[2],argv[3],atoi(argv[4]),argv[5],argc==7?argv[6]:"")?1:0;
 if(argc==3&&!strcmp(argv[1],"index"))return mp_runtime_index(argv[2])?1:0;
 /* eMMC todo 7.1/8.4: rom-cache add ROM | list ROOT | prune ROOT, idle-jobs, save-backup. They run at idle CPU and
  * I/O priority; the launcher starts `idle-jobs` only while Home is idle and stops it (SIGTERM) when a game starts. */
 if(argc==4&&!strcmp(argv[1],"rom-cache")&&!strcmp(argv[2],"add")){
  idle_priority();
  int rc=rom_cache_add(argv[3]);
  if(rc>0)(void)mp_runtime_index(MP_DATA_ROOT);
  return rc<0;
 }
 if(argc==2&&(!strcmp(argv[1],"idle-jobs")||!strcmp(argv[1],"save-backup"))){
  idle_priority();
  int idle=!strcmp(argv[1],"idle-jobs");
  if(idle)rom_cache_pending();
  return save_backup(!idle)==MP_SAVE_BACKUP_FAILED;
 }
 if(argc==4&&!strcmp(argv[1],"rom-cache")&&(!strcmp(argv[2],"list")||!strcmp(argv[2],"prune"))){
  struct mp_rom_cache cache;if(mp_rom_cache_load(argv[3],&cache))return 1;
  int present=mp_library_games_present(MP_GAMES_ROOT);
  if(!strcmp(argv[2],"prune"))return mp_rom_cache_prune(argv[3],&cache,present)&&mp_rom_cache_save(argv[3],&cache)?1:0;
  for(unsigned i=0;i<cache.count;i++){const struct mp_rom_cache_entry *e=&cache.entries[i];
   printf("%s\t%s\t%llu bytes\t%u files\tlast %lld\t%s\n",e->rom,e->dir,mp_rom_cache_bytes(e),e->count,e->last_played,
          mp_rom_cache_valid(argv[3],e,present)?"valid":"stale");}
  return 0;
 }
#ifdef MP_LIBRARY_TEST
 if(argc==4&&!strcmp(argv[1],"index"))return index_library(argv[2],argv[3])?1:0;
#endif
 if((argc==5||argc==6)&&!strcmp(argv[1],"refresh")){
  if(mp_runtime_index(argv[2]))return 1;
  if(ensure_library(argv[2]))return 1;
  char path[1024],state[512],old[512]={0};snprintf(path,sizeof path,"%s" MP_DATA_LIBRARY "/home.state",argv[2]);
  char catalog_path[1024];snprintf(catalog_path,sizeof catalog_path,"%s" MP_DATA_LIBRARY "/catalog.mpl",argv[2]);
  struct stat st;if(stat(catalog_path,&st))return 1;
  char system_key[32]={0},snapshot[1024];snprintf(snapshot,sizeof snapshot,"%s" MP_DATA_LIBRARY "/home.startup",argv[2]);
  if(argc==6)snprintf(system_key,sizeof system_key,"%s",argv[5]);
  else {struct mp_home_disk_header header;FILE *previous=fopen(snapshot,"rb");if(previous){if(fread(&header,1,sizeof header,previous)==sizeof header&&mp_home_header_valid(&header)){struct mp_home_cache_theme theme;memcpy(&theme,header.reserved+sizeof(struct mp_home_blocks),sizeof theme);if(!memcmp(theme.magic,"MPTVIEW1",8))snprintf(system_key,sizeof system_key,"%s",theme.system);}fclose(previous);}}
  struct mp_home_cache_policy policy=mp_home_cache_policy(argv[2]);
  snprintf(state,sizeof state,"%s %s %lld %ld %llu %llu %llu 9 %llu %s\n",argv[3],argv[4],(long long)st.st_mtim.tv_sec,st.st_mtim.tv_nsec,(unsigned long long)st.st_ino,(unsigned long long)st.st_size,mp_home_abi(),(unsigned long long)policy.fingerprint,system_key);
  FILE *f=fopen(path,"r");if(f){if(!fgets(old,sizeof old,f))old[0]=0;fclose(f);}if(!strcmp(old,state)){
   struct mp_boot_checkpoint checkpoint;int armed=!mp_checkpoint_peek("/var/lib/minpocket/applications/resume",&checkpoint);
   struct mp_home_disk_header header;int marked=-1;f=fopen(snapshot,"rb");if(f){if(fread(&header,1,sizeof header,f)==sizeof header&&mp_home_header_valid(&header)){struct mp_home_cache_resume resume;memcpy(&resume,header.reserved+sizeof(struct mp_home_blocks)+sizeof(struct mp_home_cache_theme),sizeof resume);marked=!memcmp(resume.magic,"MPRSUM1",8);}fclose(f);}if(marked==armed)return 0;
  }
  if(publish_system(argv[2],argv[3],atoi(argv[4]),snapshot,system_key)||mp_runtime_write_slots(snapshot,0))return 1;
  return atomic_file(path,state,strlen(state))?1:0;
 }
 fprintf(stderr,"Usage: minpocket-library index ROOT | publish ROOT ID SCROLL OUTPUT | seed FILE | refresh ROOT ID SCROLL\n");return 2;
}
#endif
