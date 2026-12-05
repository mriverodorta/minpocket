/* SPDX-License-Identifier: GPL-2.0-only */
/* Synthetic worker lifecycle test. Run in an isolated Linux test container. */
#include "../runtime-home.c"
#include <assert.h>
#include <poll.h>
static void fixture(void){
 unsigned char bytes[sizeof(struct mp_art_header)+1024+16]={0};struct mp_art_header *h=(void*)bytes;memcpy(h->magic,"MPART1\0",8);h->width=h->height=4;h->bytes=1040;memset(h->identity,'a',64);h->crc=mp_crc32(bytes+sizeof *h,1040);
 assert(!mkdir("/media",0700)||errno==EEXIST);assert(!mkdir("/media/Data",0700)||errno==EEXIST);assert(!mkdir("/media/Data/System",0700)||errno==EEXIST);assert(!mkdir("/media/Data/System/Library",0700)||errno==EEXIST);assert(!mkdir("/media/Data/System/Library/Assets",0700)||errno==EEXIST);
 const char *roles[]={"card","background"};for(unsigned i=0;i<2;i++){char path[256];snprintf(path,sizeof path,"/media/Data/System/Library/Assets/synthetic.%s.mps",roles[i]);FILE *f=fopen(path,"wb");assert(f);assert(fwrite(bytes,1,sizeof bytes,f)==sizeof bytes);assert(!fclose(f));}
}
int main(void){
 fixture();for(unsigned repeat=0;repeat<20;repeat++){
  struct mp_runtime r={.count=3,.initialized=1};r.games=calloc(3,sizeof *r.games);assert(r.games);snprintf(r.games[0].disk.asset,sizeof r.games[0].disk.asset,"synthetic");snprintf(r.games[1].disk.asset,sizeof r.games[1].disk.asset,"missing");assert(!setup(&r));source_request(&r,0);
  for(unsigned wait=0;wait<100&&(!r.games[0].image.art.width||!r.games[0].background.art.width);wait++){struct pollfd p={mp_runtime_source_fd(&r),POLLIN,0};(void)poll(&p,1,20);char b[32];while(read(p.fd,b,sizeof b)>0){}source_drain(&r);}
  assert(r.games[0].image.art.width==4&&r.games[0].background.art.width==4);int fd;uint64_t offset;assert(library_image_source(&r,&r.games[0].image.art,&fd,&offset));assert(offset==sizeof(struct mp_art_header)+1024);assert(fcntl(fd,F_GETFD)&FD_CLOEXEC);
  source_request(&r,2);source_stop(&r);assert(mp_runtime_source_fd(&r)==-1);for(unsigned i=0;i<3;i++){struct mapped_art *parts[]={&r.games[i].image,&r.games[i].background};for(unsigned k=0;k<2;k++)if(parts[k]->map){munmap(parts[k]->map,parts[k]->bytes);close(parts[k]->fd);}}free(r.games);free(r.cards);free(r.assets);
 }
 puts("Artwork worker: synthetic indexed descriptors, missing files, repeated start/stop, queued ownership and CLOEXEC passed");return 0;
}
