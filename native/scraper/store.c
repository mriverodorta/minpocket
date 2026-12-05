/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "scraper.h"
#include "../library-paths.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
uint32_t ss_crc32(const void *data,size_t size){const unsigned char *p=data;uint32_t c=~0u;while(size--){c^=*p++;for(unsigned i=0;i<8;i++)c=(c>>1)^((0u-(c&1))&0xedb88320u);}return ~c;}
int ss_token(const char *s){if(!s||!*s||strlen(s)>79)return 0;for(;*s;s++)if(!((*s>='a'&&*s<='z')||(*s>='A'&&*s<='Z')||(*s>='0'&&*s<='9')||*s=='-'||*s=='_'))return 0;return 1;}
int ss_mkdir(const char *path){struct stat st;if(mkdir(path,0700)&&errno!=EEXIST)return -1;return lstat(path,&st)||!S_ISDIR(st.st_mode)?-1:0;}
/* T112: the data is written to an unnamed file in the target directory (O_TMPFILE), which the kernel discards if
 * the worker is stopped or killed while writing, so nothing is left behind. Only the finished file gets a name: a
 * link under a temporary name, then rename over the target (atomic). /tmp cannot hold it: it is another mount, and
 * rename does not cross mounts. Without O_TMPFILE support, the named .part file is written and removed on failure. */
static int ss_write_all(int fd,const void *data,size_t size){size_t done=0;while(done<size){ssize_t n=write(fd,(const char *)data+done,size-done);if(n<0&&errno==EINTR)continue;if(n<=0)return -1;done+=(size_t)n;}return 0;}
static int ss_sync_parent(const char *path){char parent[1200];snprintf(parent,sizeof parent,"%s",path);char *slash=strrchr(parent,'/');if(!slash)return 0;*slash=0;int dir=open(*parent?parent:"/",O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(dir<0)return -1;int rc=fsync(dir)&&errno!=EINVAL?-1:0;close(dir);return rc;}
int ss_atomic(const char *path,const void *data,size_t size)
{
 char temp[1200],parent[1200];
 if(snprintf(temp,sizeof temp,"%s.part-%ld",path,(long)getpid())>=(int)sizeof temp)return -1;
 snprintf(parent,sizeof parent,"%s",path);char *slash=strrchr(parent,'/');
 if(slash){*slash=0;if(!*parent)strcpy(parent,"/");}else strcpy(parent,".");
 int fd=open(parent,O_TMPFILE|O_WRONLY|O_CLOEXEC,0600);
 if(fd>=0){
  int rc=ss_write_all(fd,data,size)||fsync(fd)?-1:0;
  if(!rc){char self[64];snprintf(self,sizeof self,"/proc/self/fd/%d",fd);(void)unlink(temp);
   if(linkat(AT_FDCWD,self,AT_FDCWD,temp,AT_SYMLINK_FOLLOW))rc=-1;
   else if(rename(temp,path)){rc=-1;unlink(temp);}}
  if(close(fd))rc=-1;
  if(!rc)return ss_sync_parent(path);
  /* Linking failed (e.g. no /proc): write it once more under the named path below. */
 }
 fd=open(temp,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);if(fd<0)return -1;
 int rc=ss_write_all(fd,data,size)||fsync(fd)?-1:0;if(close(fd))rc=-1;
 if(!rc&&rename(temp,path))rc=-1;
 if(rc){unlink(temp);return -1;}
 return ss_sync_parent(path);
}
int ss_safe_rom(const char *relative)
{
 return mp_library_open_rom(SS_ROOT, MP_SD2_ROOT, relative);
}
json_object *ss_field(json_object *o,const char *key){json_object *v=NULL;if(o)json_object_object_get_ex(o,key,&v);return v;}
const char *ss_string(json_object *o,const char *key){json_object *v=ss_field(o,key);return v&&json_object_get_type(v)==json_type_string?json_object_get_string(v):"";}
unsigned long ss_number(json_object *o,const char *key){json_object *v=ss_field(o,key);if(!v)return 0;const char *s=json_object_get_string(v);char *end;unsigned long n=strtoul(s,&end,10);return *s&&!(*end)?n:0;}
json_object *ss_json_file(const char *path,size_t limit){int fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return NULL;struct stat st;if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<=0||(unsigned long long)st.st_size>limit){close(fd);return NULL;}char *p=calloc(1,(size_t)st.st_size+1);if(!p){close(fd);return NULL;}size_t n=0;while(n<(size_t)st.st_size){ssize_t rc=read(fd,p+n,(size_t)st.st_size-n);if(rc<0&&errno==EINTR)continue;if(rc<=0)break;n+=(size_t)rc;}close(fd);json_object *o=NULL;if(n==(size_t)st.st_size){struct json_tokener *tok=json_tokener_new_ex(32);if(tok){o=json_tokener_parse_ex(tok,p,(int)n);if(json_tokener_get_error(tok)!=json_tokener_success){if(o)json_object_put(o);o=NULL;}json_tokener_free(tok);}}free(p);return o;}
int ss_catalog(struct mp_disk_game **games,unsigned *count){
 *games=NULL;*count=0;int fd=open(SS_ROOT MP_DATA_LIBRARY "/catalog.mpl",O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return -1;
 struct mp_catalog_header h;struct stat st;int rc=fstat(fd,&st)||read(fd,&h,sizeof h)!=(ssize_t)sizeof h||memcmp(h.magic,"MPLIB1\0",8)||h.version!=1||h.count>MP_LIBRARY_MAX||h.bytes!=h.count*sizeof(struct mp_disk_game)||st.st_size!=(off_t)(sizeof h+h.bytes);
 if(rc){close(fd);return -1;}struct mp_disk_game *g=calloc(h.count?h.count:1,sizeof *g);if(!g){close(fd);return -1;}
 size_t n=0;while(n<h.bytes){ssize_t got=read(fd,(char *)g+n,h.bytes-n);if(got<0&&errno==EINTR)continue;if(got<=0)break;n+=(size_t)got;}close(fd);
 if(n!=h.bytes||ss_crc32(g,n)!=h.crc){free(g);return -1;}
 for(unsigned i=0;i<h.count;i++)if(!memchr(g[i].id,0,sizeof g[i].id)||!ss_token(g[i].id)||!memchr(g[i].title,0,sizeof g[i].title)||!memchr(g[i].rom,0,sizeof g[i].rom)||!memchr(g[i].metadata,0,sizeof g[i].metadata)||!memchr(g[i].description,0,sizeof g[i].description)||!memchr(g[i].asset,0,sizeof g[i].asset)||(g[i].asset[0]&&!ss_token(g[i].asset))||(g[i].flags&~3u)){free(g);return -1;}
 *games=g;*count=h.count;return 0;
}
int ss_update_game(const struct mp_disk_game *game){
 int lock=open(SS_ROOT MP_DATA_LIBRARY "/.index.lock",O_CREAT|O_RDWR|O_CLOEXEC|O_NOFOLLOW,0600);if(lock<0)return -1;
 if(flock(lock,LOCK_EX)){close(lock);return -1;}struct mp_disk_game *games=NULL;unsigned count=0;int rc=ss_catalog(&games,&count);
 if(!rc){unsigned i;for(i=0;i<count;i++)if(!strcmp(games[i].id,game->id)){games[i]=*game;break;}if(i==count)rc=-1;
  if(!rc){size_t bytes=count*sizeof *games;struct mp_catalog_header h={.magic="MPLIB1",.version=1,.count=count,.bytes=(unsigned)bytes,.crc=ss_crc32(games,bytes),.generation=(unsigned long long)time(NULL)};void *data=malloc(sizeof h+bytes);if(!data)rc=-1;else{memcpy(data,&h,sizeof h);memcpy((char *)data+sizeof h,games,bytes);rc=ss_atomic(SS_ROOT MP_DATA_LIBRARY "/catalog.mpl",data,sizeof h+bytes);free(data);}}}
 free(games);flock(lock,LOCK_UN);close(lock);return rc;
}
/* T122: artwork is content-addressed (ss3-<card id><background id>), so a rescrape that changes a picture publishes
 * new files and the catalog moves to them. At the end of a job remove every scraper-owned asset (ss3-*.card.mps,
 * ss3-*.background.mps) that no catalog record references. Imported assets (other names) are never touched. The
 * index lock keeps the catalog stable; Home keeps any mapping of a removed file until it reloads. Returns the count. */
int ss_sweep_assets(void){
 int lock=open(SS_ROOT MP_DATA_LIBRARY "/.index.lock",O_CREAT|O_RDWR|O_CLOEXEC|O_NOFOLLOW,0600);if(lock<0)return -1;
 if(flock(lock,LOCK_EX)){close(lock);return -1;}
 struct mp_disk_game *games=NULL;unsigned count=0;int removed=-1;
 DIR *d=NULL;
 if(!ss_catalog(&games,&count)&&(d=opendir(SS_ROOT MP_DATA_LIBRARY "/Assets"))){
  removed=0;struct dirent *e;
  while((e=readdir(d))){
   const char *name=e->d_name;size_t n=strlen(name),stem;
   if(strncmp(name,"ss3-",4))continue;
   if(n>9&&!strcmp(name+n-9,".card.mps"))stem=n-9;
   else if(n>15&&!strcmp(name+n-15,".background.mps"))stem=n-15;
   else continue;
   int used=0;for(unsigned i=0;i<count&&!used;i++)used=strlen(games[i].asset)==stem&&!strncmp(games[i].asset,name,stem);
   if(!used&&!unlinkat(dirfd(d),name,0))++removed;
  }
  closedir(d);
  if(removed)(void)ss_sync_parent(SS_ROOT MP_DATA_LIBRARY "/Assets/x");
 }
 free(games);flock(lock,LOCK_UN);close(lock);return removed;
}
