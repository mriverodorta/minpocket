/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "apps/package.h"
#include "apps/services.h"
#include "home-cache-format.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>
struct test_host {struct mp_packet packets[128];int fds[128];unsigned count,launches,permissions[MP_SESSION_MAX],module_calls,module_request;int module_cancel,module_error;};
static const char *owner(void *unused,unsigned slot){(void)unused;return slot==1?"test.app":slot==2?"other.app":NULL;}
static unsigned permissions(void *context,unsigned slot){return ((struct test_host *)context)->permissions[slot];}
static int send_packet(void *context,unsigned slot,struct mp_packet *p,int fd){(void)slot;struct test_host *h=context;assert(h->count<128);h->packets[h->count]=*p;h->fds[h->count]=fd<0?-1:dup(fd);h->count++;return 0;}
static int launch(void *context,const char *id){struct test_host *h=context;assert(!strcmp(id,"test.app"));h->launches++;return 1;}
static int module_request(void *context,unsigned slot,uint32_t request,const char *key,int cancel){struct test_host *h=context;assert(slot==1&&!strcmp(key,cancel?"cancel":"menu-xmb"));h->module_calls++;h->module_request=request;h->module_cancel=cancel;return h->module_error;}
static void clear(struct test_host *h){for(unsigned i=0;i<h->count;i++)if(h->fds[i]>=0)close(h->fds[i]);h->count=0;}
static void write_file(const char *path,const char *body){FILE *f=fopen(path,"w");assert(f&&fwrite(body,1,strlen(body),f)==strlen(body));assert(!fclose(f));}
static void check_compact_art(const char *directory,struct mp_package *p)
{
 char file[1200];snprintf(file,sizeof file,"%s/banner.mps",directory);
 const struct mp_art_header header={.magic="MPART2",.width=1,.height=1,.bytes=4,.crc=0x94b4b2fd};
 const size_t header_size=offsetof(struct mp_art_header,identity);
 const uint32_t pixel=0x123456;
 FILE *art=fopen(file,"wb");assert(art);
 assert(fwrite(&header,header_size,1,art)==1&&fwrite(&pixel,sizeof pixel,1,art)==1&&!fclose(art));
 const struct mp_app_art *loaded=mp_package_art(p,1);
 assert(loaded&&loaded->width==1&&loaded->height==1&&loaded->pixels[0]==pixel);
 assert(!p->icon_art.attempted);
 assert(!loaded->argb);
 mp_package_clear_art(p);
 /* MPART3: alpha in the high byte; pixels stay XRGB for surfaces without alpha. */
 const uint32_t alpha_pixel=0x80123456u;
 const struct mp_art_header alpha_header={.magic="MPART3",.width=1,.height=1,.bytes=4,
  .crc=(uint32_t)0};
 struct mp_art_header h=alpha_header;
 {uint32_t v=~0u;const unsigned char *b=(const unsigned char *)&alpha_pixel;for(int i=0;i<4;i++){v^=b[i];for(int k=0;k<8;k++)v=(v>>1)^((0u-(v&1))&0xedb88320u);}h.crc=~v;}
 art=fopen(file,"wb");assert(art);
 assert(fwrite(&h,header_size,1,art)==1&&fwrite(&alpha_pixel,sizeof alpha_pixel,1,art)==1&&!fclose(art));
 loaded=mp_package_art(p,1);
 assert(loaded&&loaded->pixels[0]==0x123456&&loaded->argb&&loaded->argb[0]==alpha_pixel);
 mp_package_clear_art(p);
 assert(!unlink(file));
}
int main(void)
{
 struct mp_cron c;assert(!mp_cron_parse("*/15 8-18/2 * 1,6 1-5",&c));struct tm t={.tm_min=30,.tm_hour=10,.tm_mday=12,.tm_mon=0,.tm_wday=1};assert(mp_cron_matches(&c,&t));t.tm_min=31;assert(!mp_cron_matches(&c,&t));assert(mp_cron_parse("60 * * * *",&c));assert(mp_cron_parse("*/0 * * * *",&c));assert(mp_cron_parse("* * * *",&c));assert(mp_cron_parse("* * * * * extra",&c));assert(mp_cron_parse("* * 0 * *",&c));assert(!mp_cron_parse("0 10 12 * 5",&c));t.tm_min=0;assert(mp_cron_matches(&c,&t));t.tm_mday=13;assert(!mp_cron_matches(&c,&t));t.tm_wday=5;assert(mp_cron_matches(&c,&t));
 assert(mp_package_relative("bin/app"));assert(!mp_package_relative("../app"));assert(!mp_package_relative("assets/../secret"));assert(!mp_package_relative("/bin/app"));assert(!mp_package_relative("a//b"));
 char root[]="/tmp/minpocket-app-platform-XXXXXX";assert(mkdtemp(root));char path[2048],apps[1024],pak[512],manifest[1200];snprintf(apps,sizeof apps,"%s/Apps",root);assert(!mkdir(apps,0700));snprintf(pak,sizeof pak,"%s/Apps/Example.entry",root);assert(!mkdir(pak,0700));snprintf(manifest,sizeof manifest,"%s/record",pak);
 const char *valid="id=test.app\nname=Example\nversion=1.0\nformat=1\narchitecture=aarch64\nentry=managed:app\nkind=ui\nbackground=yes\npermissions=tray,events,watch,schedule\nbanner=banner.mps\n";write_file(manifest,valid);struct mp_package package;assert(!mp_package_manifest(manifest,&package)&&!strcmp(package.id,"test.app"));
 write_file(manifest,"id=org.minpocket.retroarch\nname=Resident\nversion=1.0\nformat=1\narchitecture=aarch64\nentry=managed:app\nkind=emulator\nbackground=yes\ndirect_av=yes\nresident=yes\n");assert(!mp_package_manifest(manifest,&package)&&package.resident);
 write_file(manifest,"id=test.app\nname=Resident\nversion=1.0\nformat=1\narchitecture=aarch64\nentry=managed:app\nkind=ui\nbackground=yes\nresident=yes\n");assert(mp_package_manifest(manifest,&package));write_file(manifest,valid);assert(!mp_package_manifest(manifest,&package));
 snprintf(package.directory,sizeof package.directory,"%s",pak);check_compact_art(pak,&package);
 write_file(manifest,"id=bad\nname=Bad\nversion=1\nformat=1\narchitecture=aarch64\nentry=../escape\n");assert(mp_package_manifest(manifest,&package));write_file(manifest,"id=bad\nid=twice\n");assert(mp_package_manifest(manifest,&package));write_file(manifest,valid);
 struct mp_packages catalog;mp_packages_init(&catalog);assert(!mp_packages_scan(&catalog,apps)&&catalog.count==1);assert(mp_packages_find(&catalog,"test.app"));
 /* Installation catalogs accept only the managed executable route. */
 write_file(manifest,"id=test.app\nname=Bad entry\nversion=1.0\nformat=1\narchitecture=aarch64\nentry=/bin/sh\n");assert(mp_package_manifest(manifest,&package));write_file(manifest,valid);
 assert(mp_packages_changed(&catalog));close(catalog.notify);for(unsigned i=0;i<catalog.count;i++)mp_package_clear_art(&catalog.items[i]);
 snprintf(path,sizeof path,"%s/System",root);assert(!mkdir(path,0700));
 snprintf(path,sizeof path,"%s/System/Library",root);assert(!mkdir(path,0700));struct test_host *h=calloc(1,sizeof *h);assert(h);h->permissions[1]=h->permissions[2]=31;struct mp_service_host host={h,owner,permissions,send_packet,launch,NULL,NULL};struct mp_services *s=mp_services_open(host,root);assert(s&&mp_services_fd(s)>=0);mp_services_load(s);
 struct mp_packet p={.type=MP_APP_SUBSCRIBE};strcpy(p.text,"test.app.*");assert(mp_services_packet(s,2,&p,sizeof p));clear(h);p=(struct mp_packet){.type=MP_APP_PUBLISH,.a=7};strcpy(p.text,"test.app.ready");assert(mp_services_packet(s,1,&p,sizeof p));assert(h->count==2&&h->packets[0].type==MP_APP_EVENT&&h->packets[0].a==7);clear(h);strcpy(p.text,"system.app.focus");assert(mp_services_packet(s,1,&p,sizeof p));assert(h->count==1&&h->packets[0].c<0);clear(h);
 p=(struct mp_packet){.type=MP_APP_FILE_OPEN,.a=19,.b=MP_FILE_OWN,.c=MP_FILE_WRITE};strcpy(p.text,"settings/state");assert(mp_services_packet(s,1,&p,sizeof p));assert(h->count==1&&h->packets[0].type==MP_APP_FILE_RESULT&&h->fds[0]>=0);assert(write(h->fds[0],"saved",5)==5);clear(h);p.c=MP_FILE_READ;assert(mp_services_packet(s,1,&p,sizeof p));char saved[8]={0};assert(h->fds[0]>=0&&read(h->fds[0],saved,5)==5&&!strcmp(saved,"saved"));clear(h);
 strcpy(p.text,"../escape");assert(mp_services_packet(s,1,&p,sizeof p));assert(h->fds[0]<0&&h->packets[0].b);clear(h);snprintf(path,sizeof path,"%s/System/AppData/test.app/link",root);assert(!symlink("/etc/passwd",path));strcpy(p.text,"link");assert(mp_services_packet(s,1,&p,sizeof p));assert(h->fds[0]<0);clear(h);
 p=(struct mp_packet){.type=MP_APP_WATCH,.a=3,.b=MP_FILE_OWN};strcpy(p.text,".");assert(mp_services_packet(s,1,&p,sizeof p)&&h->packets[0].c==0);clear(h);snprintf(path,sizeof path,"%s/System/AppData/test.app/changed",root);write_file(path,"update");mp_services_tick(s,1000,0);int changed=0;for(unsigned i=0;i<h->count;i++)if(h->packets[i].type==MP_APP_EVENT&&!strcmp(h->packets[i].text,"changed"))changed=1;assert(changed);clear(h);
 h->permissions[2]=0;p=(struct mp_packet){.type=MP_APP_WATCH,.a=4,.b=MP_FILE_LIBRARY};strcpy(p.text,".");assert(mp_services_packet(s,2,&p,sizeof p)&&h->packets[0].c<0);clear(h);
 p=(struct mp_packet){.type=MP_APP_INTERVAL,.a=2,.b=60};assert(mp_services_packet(s,1,&p,sizeof p)&&h->packets[0].c==0);clear(h);mp_services_tick(s,2000,0);assert(!h->launches);mp_services_tick(s,62000,0);assert(h->launches==1&&h->packets[0].type==MP_APP_TIMER&&h->packets[0].a==2);clear(h);mp_services_tick(s,500000,0);assert(h->launches==2);clear(h);
 mp_services_detach(s,1);mp_services_close(s);s=mp_services_open(host,root);mp_services_load(s);mp_services_tick(s,1000,0);mp_services_tick(s,61000,0);assert(h->launches==3);clear(h);
 p=(struct mp_packet){.type=MP_APP_FILE_OPEN,.a=19,.b=MP_FILE_MODULE,.c=MP_FILE_READ};strcpy(p.text,"menu-xmb");assert(mp_services_packet(s,1,&p,sizeof p));assert(h->count==1&&h->packets[0].type==MP_APP_FILE_RESULT&&h->packets[0].b==ENOTSUP&&h->fds[0]<0);clear(h);mp_services_close(s);
 host.module=module_request;s=mp_services_open(host,root);assert(s);h->permissions[1]=0;
 assert(mp_services_packet(s,1,&p,sizeof p)&&h->module_calls==1&&h->module_request==19&&!h->module_cancel&&!h->count);
 strcpy(p.text,"cancel");p.c=MP_FILE_CANCEL;assert(mp_services_packet(s,1,&p,sizeof p)&&h->module_calls==2&&h->module_cancel&&!h->count);
 strcpy(p.text,"../module");p.c=MP_FILE_READ;assert(mp_services_packet(s,1,&p,sizeof p)&&h->module_calls==2&&h->count==1&&h->packets[0].b==EINVAL);clear(h);
 strcpy(p.text,"menu-xmb");p.c=MP_FILE_WRITE;assert(mp_services_packet(s,1,&p,sizeof p)&&h->module_calls==2&&h->packets[0].b==EINVAL);clear(h);
 p.c=MP_FILE_READ;p.a=0;assert(mp_services_packet(s,1,&p,sizeof p)&&h->module_calls==2&&h->packets[0].b==EINVAL);clear(h);
 p.a=19;h->module_error=EBUSY;assert(mp_services_packet(s,1,&p,sizeof p)&&h->module_calls==3&&h->packets[0].b==EBUSY);clear(h);mp_services_close(s);free(h);
 puts("App platform: installed catalog, managed entries, scoped symlink denial, scoped file descriptors, event permissions, file watches, cron rules, persistent intervals and missed-run coalescing passed.");
}
