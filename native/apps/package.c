/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "../app-policy.h"
#include "package.h"
#include "../library-paths.h"
#include "../home-cache-format.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>
static int token(const char *s){if(!*s)return 0;for(;*s;s++)if(!isalnum((unsigned char)*s)&&*s!='-'&&*s!='_'&&*s!='.')return 0;return 1;}
int mp_package_relative(const char *s)
{if(!s||!*s||*s=='/'||strlen(s)>127)return 0;const char *p=s;for(;;){const char *end=strchr(p,'/');size_t n=end?(size_t)(end-p):strlen(p);if(!n||(n==1&&p[0]=='.')||(n==2&&!memcmp(p,"..",2)))return 0;for(size_t i=0;i<n;i++)if(!isalnum((unsigned char)p[i])&&!strchr("-_.",p[i]))return 0;if(!end)return 1;p=end+1;}}
static int open_relative(const char *directory,const char *path)
{
 if(!mp_package_relative(path))return -1;
 int fd=open(directory,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return -1;
 char copy[128];strcpy(copy,path);char *save,*part=strtok_r(copy,"/",&save);
 while(part){char *next=strtok_r(NULL,"/",&save);int child=openat(fd,part,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|(next?O_DIRECTORY:O_NONBLOCK));close(fd);if(child<0)return -1;fd=child;part=next;}return fd;
}
static int number(const char *s,unsigned *n,unsigned max){char *end;errno=0;unsigned long x=strtoul(s,&end,10);if(!*s||*end||errno||x>max)return -1;*n=(unsigned)x;return 0;}
int mp_package_manifest(const char *path,struct mp_package *p)
{
 int fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);struct stat st;if(fd<0)return -1;if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<1||st.st_size>4096){close(fd);return -1;}
 char body[4097];ssize_t n=read(fd,body,(size_t)st.st_size);close(fd);if(n!=st.st_size||memchr(body,0,(size_t)n))return -1;body[n]=0;memset(p,0,sizeof *p);p->daily=1440;p->color=0x414868;unsigned seen=0;char *save;
 for(char *line=strtok_r(body,"\n",&save);line;line=strtok_r(NULL,"\n",&save)){
  size_t len=strlen(line);if(len&&line[len-1]=='\r')line[--len]=0;if(!*line||*line=='#')continue;char *v=strchr(line,'=');if(!v)return -1;*v++=0;
  const char *keys[]={"id","name","version","format","architecture","entry","icon","color","kind","background","restart","permissions","interval_seconds","daily","on_event","background_audio","service_display","banner","direct_av","resident"};unsigned k=0;while(k<20&&strcmp(line,keys[k]))k++;if(k==20||(seen&(1u<<k)))return -1;seen|=1u<<k;
  if(k==0){if(strlen(v)>40||!token(v)||!strcmp(v,".")||!strcmp(v,".."))return -1;strcpy(p->id,v);}
  else if(k==1){if(!*v||strlen(v)>=sizeof p->name)return -1;for(const char *s=v;*s;s++)if((unsigned char)*s<32)return -1;strcpy(p->name,v);}
  else if(k==2){if(!*v||strlen(v)>=sizeof p->version)return -1;strcpy(p->version,v);}
  else if(k==3){if(strcmp(v,"1"))return -1;}
  else if(k==4){if(strcmp(v,"aarch64"))return -1;}
  else if(k==5){if(strcmp(v,"managed:app"))return -1;strcpy(p->entry,v);}
  else if(k==6){if(!mp_package_relative(v))return -1;strcpy(p->icon,v);}
  else if(k==7){if(strlen(v)!=7||*v!='#')return -1;char *end;unsigned long c=strtoul(v+1,&end,16);if(*end||c>0xffffff)return -1;p->color=(unsigned)c;}
  else if(k==8){if(strcmp(v,"ui")&&strcmp(v,"service")&&strcmp(v,"emulator")&&strcmp(v,"cli"))return -1;p->service=!strcmp(v,"service")||!strcmp(v,"cli");p->emulator=!strcmp(v,"emulator");p->command=!strcmp(v,"cli");}
  else if(k==9){if(strcmp(v,"yes")&&strcmp(v,"no"))return -1;p->background=!strcmp(v,"yes");}
  else if(k==10){if(strcmp(v,"never")&&strcmp(v,"on-failure"))return -1;p->restart=!strcmp(v,"on-failure");}
  else if(k==11){char *part;for(char *item=strtok_r(v,",",&part);item;item=strtok_r(NULL,",",&part)){if(!strcmp(item,"events"))p->permissions|=MP_PERMISSION_EVENTS;else if(!strcmp(item,"watch"))p->permissions|=MP_PERMISSION_WATCH;else if(!strcmp(item,"schedule"))p->permissions|=MP_PERMISSION_SCHEDULE;else if(!strcmp(item,"library-read"))p->permissions|=MP_PERMISSION_LIBRARY;else if(!strcmp(item,"tray"))p->permissions|=MP_PERMISSION_TRAY;else if(!strcmp(item,"audio"))p->permissions|=MP_PERMISSION_AUDIO;else return -1;}}
  else if(k==12){if(number(v,&p->interval,86400)||p->interval<60)return -1;}
  else if(k==13){unsigned h,m;char tail;if(sscanf(v,"%u:%u%c",&h,&m,&tail)!=2||h>23||m>59)return -1;p->daily=h*60+m;}
  else if(k==15){if(strcmp(v,"yes")&&strcmp(v,"no"))return -1;p->background_audio=!strcmp(v,"yes");}
  else if(k==17){if(!mp_package_relative(v))return -1;strcpy(p->banner,v);}
  else if(k==16){if(strcmp(v,"yes"))return -1;p->service_display=1;}
  else if(k==18){if(strcmp(v,"yes"))return -1;p->direct_av=1;}
  else if(k==19){if(strcmp(v,"yes"))return -1;p->resident=1;}
  else {if(strlen(v)>=sizeof p->on_event||!token(v))return -1;strcpy(p->on_event,v);}
 }
 if((seen&63)!=63||!strcmp(p->id,"home")||!strcmp(p->id,"system")||!strncmp(p->id,"system.",7))return -1;
 if(p->direct_av&&(!p->emulator||!mp_app_policy_allows("direct-av",p->id)))return -1;
 if(p->resident&&(!p->emulator||!p->background||!p->direct_av))return -1;
 if(p->service_display&&(!p->service||!(p->permissions&MP_PERMISSION_TRAY)))return -1;
 if(p->on_event[0]&&!(p->permissions&MP_PERMISSION_EVENTS))return -1;
 if((p->interval||p->daily<1440)&&!(p->permissions&MP_PERMISSION_SCHEDULE))return -1;
 if((p->interval||p->daily<1440||p->on_event[0]||p->restart||p->background_audio)&&!p->background)return -1;
 if(p->background_audio&&!(p->permissions&MP_PERMISSION_AUDIO))return -1;
 p->active=1;return 0;
}
void mp_packages_init(struct mp_packages *p){memset(p,0,sizeof *p);p->notify=inotify_init1(IN_NONBLOCK|IN_CLOEXEC);}
int mp_packages_scan(struct mp_packages *p,const char *root)
{
 DIR *dir=opendir(root);if(!dir)return -1;closedir(dir);struct mp_packages *next=calloc(1,sizeof *next);if(!next)return -1;next->notify=inotify_init1(IN_NONBLOCK|IN_CLOEXEC);
 dir=opendir(root);if(!dir){if(next->notify>=0)close(next->notify);free(next);return -1;}
 if(next->notify>=0)inotify_add_watch(next->notify,root,IN_CREATE|IN_DELETE|IN_MOVED_FROM|IN_MOVED_TO|IN_CLOSE_WRITE|IN_DELETE_SELF);
 struct dirent *e;while((e=readdir(dir))&&next->count<MP_PACKAGE_MAX){
  size_t n=strlen(e->d_name);if(n<7||strcmp(e->d_name+n-6,".entry")||e->d_name[0]=='.')continue;
  char directory[512],file[640];if(snprintf(directory,sizeof directory,"%s/%s",root,e->d_name)>=(int)sizeof directory)continue;struct stat st;if(lstat(directory,&st)||!S_ISDIR(st.st_mode))continue;
  if(next->notify>=0)inotify_add_watch(next->notify,directory,IN_CLOSE_WRITE|IN_MOVED_FROM|IN_MOVED_TO|IN_DELETE|IN_DELETE_SELF);
  snprintf(file,sizeof file,"%s/record",directory);struct mp_package item;if(mp_package_manifest(file,&item))continue;
  if(mp_packages_find(next,item.id))continue;
  strcpy(item.directory,directory);next->items[next->count++]=item;

 }
 closedir(dir);
 /* Keep all externally exposed pointers stable until the next scan. Running
  * sessions copy their descriptor metadata before this catalog is replaced. */
 for(unsigned i=0;i<p->count;i++)mp_package_clear_art(&p->items[i]);
 if(p->notify>=0)close(p->notify);
 unsigned generation=p->generation+1;*p=*next;p->generation=generation;free(next);return 0;
}
int mp_packages_changed(struct mp_packages *p){char buffer[4096];int changed=0;for(unsigned i=0;i<4&&p->notify>=0&&read(p->notify,buffer,sizeof buffer)>0;i++)changed=1;return changed;}
const struct mp_package *mp_packages_find(const struct mp_packages *p,const char *id){for(unsigned i=0;i<p->count;i++)if(!strcmp(p->items[i].id,id))return &p->items[i];return NULL;}
static uint32_t crc(const void *data,size_t n){uint32_t v=~0u;const unsigned char *s=data;while(n--){v^=*s++;for(unsigned b=0;b<8;b++)v=(v>>1)^((0u-(v&1))&0xedb88320u);}return ~v;}
const struct mp_app_art *mp_package_art(struct mp_package *p,int banner)
{
 struct mp_app_art *art=banner?&p->banner_art:&p->icon_art;
 const char *name=banner?p->banner:p->icon;
 if(art->attempted||!*name)return art->pixels?art:NULL;
 art->attempted=1;
 int fd=open_relative(p->directory,name);
 if(fd<0)return NULL;
 struct mp_art_header h;
 const size_t compact=offsetof(struct mp_art_header,identity);
 struct stat st;
 if(fstat(fd,&st)||!S_ISREG(st.st_mode)||read(fd,&h,compact)!=(ssize_t)compact||
    !h.width||!h.height||h.width>320||h.height>200){
  close(fd);return NULL;
 }
 int indexed=!memcmp(h.magic,"MPART1\0",8),rgb=!memcmp(h.magic,"MPART2\0",8),argb=!memcmp(h.magic,"MPART3\0",8);
 size_t n=(size_t)h.width*h.height,bytes=indexed?1024+n:4*n;
 if((!rgb&&!indexed&&!argb)||h.bytes!=bytes||
    (st.st_size!=(off_t)(compact+bytes)&&
     (st.st_size!=(off_t)(sizeof h+bytes)||lseek(fd,(off_t)sizeof h,SEEK_SET)<0))){
  close(fd);return NULL;
 }
 unsigned char *data=malloc(bytes);
 uint32_t *pixels=malloc(4*n);
 if(!data||!pixels||read(fd,data,bytes)!=(ssize_t)bytes||crc(data,bytes)!=h.crc){
  free(data);free(pixels);close(fd);return NULL;
 }
 close(fd);
 for(size_t i=0;i<n;i++)pixels[i]=(indexed?((uint32_t *)data)[data[1024+i]]:((uint32_t *)data)[i])&0xffffffu;
 if(argb){art->argb=(uint32_t *)data;data=NULL;}
 free(data);
 art->pixels=pixels;art->width=h.width;art->height=h.height;
 return art;
}
void mp_package_clear_art(struct mp_package *p)
{
 free(p->icon_art.pixels);free(p->icon_art.argb);
 free(p->banner_art.pixels);free(p->banner_art.argb);
 p->icon_art=(struct mp_app_art){0};
 p->banner_art=(struct mp_app_art){0};
}
