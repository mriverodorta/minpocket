/* SPDX-License-Identifier: GPL-2.0-only */
/* Included by the shared font renderer. Call with style_lock held. */
#include "sdk/theme-file.h"
#ifndef MP_STYLE_THEME_ROOT
#define MP_STYLE_THEME_ROOT "/media/Data/System/Themes"
#endif
#ifndef MP_STYLE_SYSTEM_THEME_ROOT
#define MP_STYLE_SYSTEM_THEME_ROOT "/usr/share/minpocket-themes"
#endif
struct style_resource { char name[64]; unsigned bytes,crc; int installed; };
static struct style_resource resource_fonts[32],resource_icons[32];
static uint64_t resource_next;
static uint32_t resource_crc(const unsigned char *p,size_t n){
 uint32_t c=~0u;while(n--){c^=*p++;for(unsigned i=0;i<8;i++)c=(c>>1)^((0u-(c&1))&0xedb88320u);}return ~c;
}
static int resource_open(unsigned theme,const char *leaf,int system){
 const char *root=system?MP_STYLE_SYSTEM_THEME_ROOT:MP_STYLE_THEME_ROOT;
 int parent=open(root,O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(parent<0)return -1;
 char number[16];snprintf(number,sizeof number,"%u",theme);
 int dir=openat(parent,number,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);close(parent);if(dir<0)return -1;
 parent=openat(dir,"resources",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);close(dir);if(parent<0)return -1;
 int fd=openat(parent,leaf,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);close(parent);return fd;
}
static int resource_catalog(unsigned theme,int system){
 unsigned char data[24+4*80];int fd=resource_open(theme,"catalog.mpr",system);if(fd<0)return 0;
 struct stat st;ssize_t n=-1;if(!fstat(fd,&st)&&mp_theme_file_safe(fd,&st)&&st.st_size>=24&&st.st_size<=(off_t)sizeof data)n=read(fd,data,sizeof data);close(fd);
 if(n<24||memcmp(data,"MPRSRC1\0",8)||le32(data+8)!=theme)return 0;
 unsigned count=le32(data+12);if(count>4||le32(data+16)!=count*80||n!=24+(ssize_t)count*80||resource_crc(data+24,count*80)!=le32(data+20))return 0;
 unsigned seen=0;
 for(unsigned i=0;i<count;i++){
  const unsigned char *p=data+24+i*80;unsigned kind=le32(p),slot=le32(p+4),bytes=le32(p+8);
  if(kind<1||kind>2||slot>=2||bytes<16||bytes>4*1024*1024||!p[16]||!memchr(p+16,0,64))return 0;
  unsigned bit=1u<<((kind-1)*2+slot);if(seen&bit)return 0;seen|=bit;
  for(unsigned j=16;j<80&&p[j];j++)if(p[j]<32||p[j]>126)return 0;
 }
 for(unsigned i=0;i<count;i++){
  const unsigned char *p=data+24+i*80;unsigned index=theme*2+le32(p+4);
  struct style_resource *r=(le32(p)==1?resource_fonts:resource_icons)+index;
  memcpy(r->name,p+16,64);r->bytes=le32(p+8);r->crc=le32(p+12);r->installed=system?2:1;
 }
 return 1;
}
static void resource_scan(void){
 uint64_t now=style_now();if(now<resource_next)return;resource_next=now+2000;
 for(unsigned i=0;i<32;i++){resource_fonts[i].installed=0;resource_icons[i].installed=0;}
 for(unsigned theme=1;theme<16;theme++)if(!resource_catalog(theme,0))resource_catalog(theme,1);
}
static unsigned char *resource_map(unsigned id,int icons,size_t *length){
 unsigned base=icons?MP_STYLE_ICON_COUNT:MP_STYLE_FONT_COUNT;
 unsigned index=id-base;resource_scan();struct style_resource *r=(icons?resource_icons:resource_fonts)+index;
 if(!r->installed){errno=ENOENT;return NULL;}
 char file[24];snprintf(file,sizeof file,icons?"icons-%u.mpi":"font-%u.ttf",index%2);
 int fd=resource_open(index/2,file,r->installed==2);if(fd<0)return NULL;
 struct stat st;void *data=MAP_FAILED;
 if(!fstat(fd,&st)&&mp_theme_file_safe(fd,&st)&&st.st_size==(off_t)r->bytes)data=mmap(NULL,r->bytes,PROT_READ,MAP_PRIVATE,fd,0);
 close(fd);if(data==MAP_FAILED)return NULL;
 if(resource_crc(data,r->bytes)!=r->crc){munmap(data,r->bytes);errno=EINVAL;return NULL;}
 *length=r->bytes;return data;
}
static unsigned resource_count(int icons){
 unsigned count=icons?MP_STYLE_ICON_COUNT:MP_STYLE_FONT_COUNT;resource_scan();
 struct style_resource *r=icons?resource_icons:resource_fonts;for(unsigned i=0;i<32;i++)count+=r[i].installed!=0;return count;
}
static unsigned resource_at(int icons,unsigned index){
 unsigned base=icons?MP_STYLE_ICON_COUNT:MP_STYLE_FONT_COUNT;if(index<base)return index;
 resource_scan();index-=base;struct style_resource *r=icons?resource_icons:resource_fonts;
 for(unsigned i=0;i<32;i++)if(r[i].installed){if(!index)return base+i;index--;}
 return UINT32_MAX;
}
MP_RENDER_API unsigned mp_style_font_count(void){pthread_mutex_lock(&style_lock);unsigned n=resource_count(0);pthread_mutex_unlock(&style_lock);return n;}
MP_RENDER_API unsigned mp_style_icon_count(void){pthread_mutex_lock(&style_lock);unsigned n=resource_count(1);pthread_mutex_unlock(&style_lock);return n;}
MP_RENDER_API unsigned mp_style_font_at(unsigned i){pthread_mutex_lock(&style_lock);unsigned n=resource_at(0,i);pthread_mutex_unlock(&style_lock);return n;}
MP_RENDER_API unsigned mp_style_icon_at(unsigned i){pthread_mutex_lock(&style_lock);unsigned n=resource_at(1,i);pthread_mutex_unlock(&style_lock);return n;}
