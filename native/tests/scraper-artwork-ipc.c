/* SPDX-License-Identifier: GPL-2.0-only */
/* Target-only isolated fixture. Never run against a personal /media/Data. */
#define _GNU_SOURCE
#include "../scraper/protocol.h"
#include "../home-cache-format.h"
#include <assert.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <png.h>
#include <jpeglib.h>
static pid_t child;
static uint32_t crc32(const void *data,size_t bytes){const unsigned char *p=data;uint32_t crc=~0u;while(bytes--){crc^=*p++;for(unsigned i=0;i<8;i++)crc=(crc>>1)^((0u-(crc&1))&0xedb88320u);}return ~crc;}
static void write_file(const char *path,const void *data,size_t bytes){FILE *f=fopen(path,"wb");assert(f&&fwrite(data,bytes,1,f)==1&&!fclose(f));}
static void image(const char *path,unsigned w,unsigned h,int jpeg){
 unsigned char *pixels=malloc((size_t)w*h*3);assert(pixels);
 for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){size_t n=((size_t)y*w+x)*3;pixels[n]=(unsigned char)(x*255/w);pixels[n+1]=(unsigned char)(y*255/h);pixels[n+2]=(unsigned char)((x*13+y*7)&255);}
 if(jpeg){FILE *f=fopen(path,"wb");assert(f);struct jpeg_compress_struct c;struct jpeg_error_mgr error;c.err=jpeg_std_error(&error);jpeg_create_compress(&c);jpeg_stdio_dest(&c,f);c.image_width=w;c.image_height=h;c.input_components=3;c.in_color_space=JCS_RGB;jpeg_set_defaults(&c);jpeg_set_quality(&c,90,TRUE);jpeg_start_compress(&c,TRUE);while(c.next_scanline<h){JSAMPROW row=pixels+(size_t)c.next_scanline*w*3;assert(jpeg_write_scanlines(&c,&row,1)==1);}jpeg_finish_compress(&c);jpeg_destroy_compress(&c);assert(!fclose(f));}
 else{png_image p={.version=PNG_IMAGE_VERSION,.width=w,.height=h,.format=PNG_FORMAT_RGB};assert(png_image_write_to_file(&p,path,0,pixels,0,NULL));}
 free(pixels);
}
static struct mp_scrape_status receive(int fd){
 struct pollfd p={fd,POLLIN,0};assert(poll(&p,1,30000)>0);struct mp_scrape_status s;ssize_t n=recv(fd,&s,sizeof s,MSG_TRUNC);
 if(n<=0){int status;assert(waitpid(child,&status,0)==child);fprintf(stderr,"Artwork worker exited: code=%d signal=%d\n",WIFEXITED(status)?WEXITSTATUS(status):-1,WIFSIGNALED(status)?WTERMSIG(status):0);assert(0);}
 assert(n==sizeof s&&s.magic==MP_SCRAPER_MAGIC&&s.version==MP_SCRAPER_VERSION);return s;
}
static void command(int fd,unsigned command){struct mp_scrape_request r={.magic=MP_SCRAPER_MAGIC,.version=MP_SCRAPER_VERSION,.command=command};assert(send(fd,&r,sizeof r,MSG_NOSIGNAL)==sizeof r);}
int main(int argc,char **argv){
 setbuf(stdout,NULL);assert(argc==4);assert(!mkdir("/media/Data",0700));const char *dirs[]={"/media/Data/System","/media/Data/System/Library","/media/Data/System/Library/Metadata","/media/Data/System/Library/Media","/media/Data/System/Library/Media/artwork-fixture","/media/Data/Roms","/media/Data/Roms/gba"};for(unsigned i=0;i<sizeof dirs/sizeof *dirs;i++)assert(!mkdir(dirs[i],0700));
 write_file("/media/Data/Roms/gba/fixture.gba","fixture",7);
 image("/media/Data/System/Library/Media/artwork-fixture/ss-us.png",256,224,0);image("/media/Data/System/Library/Media/artwork-fixture/fanart-us.jpg",1024,768,1);
 struct stat st;assert(!stat("/media/Data/Roms/gba/fixture.gba",&st));char metadata[2048];int bytes=snprintf(metadata,sizeof metadata,"{\"complete\":0,\"gameid\":7,\"systemid\":12,\"fingerprint\":\"%llu:%lld:%ld\",\"jeu\":{\"id\":7,\"systeme\":{\"id\":12},\"medias\":[{\"type\":\"ss\",\"region\":\"us\",\"format\":\"png\"},{\"type\":\"fanart\",\"region\":\"us\",\"format\":\"jpg\"}],\"noms\":[{\"region\":\"us\",\"text\":\"Fixture game\"}],\"synopsis\":[{\"langue\":\"en\",\"text\":\"Synthetic artwork fixture.\"}]}}",(unsigned long long)st.st_size,(long long)st.st_mtim.tv_sec,st.st_mtim.tv_nsec);assert(bytes>0&&(size_t)bytes<sizeof metadata);write_file("/media/Data/System/Library/Metadata/artwork-fixture.json",metadata,(size_t)bytes);
 struct mp_disk_game game={.id="artwork-fixture",.title="Fixture game",.metadata="GBA",.rom="Roms/gba/fixture.gba",.flags=1};struct mp_catalog_header header={.magic="MPLIB1",.version=1,.count=1,.bytes=sizeof game,.crc=crc32(&game,sizeof game)};unsigned char catalog[sizeof header+sizeof game];memcpy(catalog,&header,sizeof header);memcpy(catalog+sizeof header,&game,sizeof game);write_file("/media/Data/System/Library/catalog.mpl",catalog,sizeof catalog);
 int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));child=fork();assert(child>=0);
 if(!child){int fd=fcntl(pair[1],F_DUPFD,10);assert(fd>=0);close(pair[0]);close(pair[1]);assert(dup2(fd,3)==3);close(fd);execl(argv[1],argv[1],"--library-path",argv[2],argv[3],(char *)NULL);_exit(127);}
 close(pair[1]);struct mp_scrape_status s=receive(pair[0]);assert(s.library_available&&s.matching==1);
 for(unsigned run=0;run<2;run++){command(pair[0],MP_SCRAPE_START);do{s=receive(pair[0]);}while(s.state==MP_SCRAPE_RUNNING);assert(s.state==MP_SCRAPE_FINISHED&&s.done==1&&s.failed==0&&s.total==1&&s.percent==100);if(run)assert(s.cached==1);puts(run?"Repeated artwork job used the completed cache.":"Full PNG/JPEG artwork job completed on the real worker thread.");}
 command(pair[0],MP_SCRAPE_QUIT);close(pair[0]);int status;assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&!WEXITSTATUS(status));
 FILE *f=fopen("/media/Data/System/Diagnostics/screenscraper.log","rb");assert(f);char log[16384];size_t n=fread(log,1,sizeof log-1,f);log[n]=0;fclose(f);const char *stack=strstr(log,"job-thread stack_bytes=");assert(stack&&strtoul(stack+strlen("job-thread stack_bytes="),NULL,10)>=1048576&&strstr(log,"worker-stop clean")&&!strstr(log,"worker-fatal"));
 puts("Target artwork IPC: full pipeline, cached restart, explicit worker stack and persistent diagnostics passed without network requests.");return 0;
}
