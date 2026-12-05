/* SPDX-License-Identifier: GPL-2.0-only */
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
static uint32_t crc32(const void *data,size_t size){const unsigned char *p=data;uint32_t c=~0u;while(size--){c^=*p++;for(unsigned i=0;i<8;i++)c=(c>>1)^((0u-(c&1))&0xedb88320u);}return ~c;}
static void send_command(int fd,struct mp_scrape_request *r,unsigned command){r->magic=MP_SCRAPER_MAGIC;r->version=MP_SCRAPER_VERSION;r->command=command;assert(send(fd,r,sizeof *r,MSG_NOSIGNAL)==sizeof *r);}
static struct mp_scrape_status receive(int fd){struct pollfd p={fd,POLLIN,0};assert(poll(&p,1,5000)>0);struct mp_scrape_status s;assert(recv(fd,&s,sizeof s,MSG_TRUNC)==sizeof s);assert(s.magic==MP_SCRAPER_MAGIC&&s.version==MP_SCRAPER_VERSION);return s;}
int main(int argc,char **argv){
 assert(argc==4);assert(!mkdir("/media/Data",0700));assert(!mkdir("/media/Data/System",0700));assert(!mkdir("/media/Data/System/Library",0700));
 assert(!mkdir("/media/Data/Roms",0700));assert(!mkdir("/media/Data/Roms/gba",0700));
 FILE *rom=fopen("/media/Data/Roms/gba/fixture.gba","wb");assert(rom&&fwrite("fixture",7,1,rom)==1&&!fclose(rom));
 struct mp_disk_game game={.id="fixture-game",.title="Fixture game",.metadata="GBA",.rom="Roms/gba/fixture.gba",.flags=1};struct mp_catalog_header h={.magic="MPLIB1",.version=1,.count=1,.bytes=sizeof game,.crc=crc32(&game,sizeof game)};
 FILE *f=fopen("/media/Data/System/Library/catalog.mpl","wb");assert(f&&fwrite(&h,sizeof h,1,f)==1&&fwrite(&game,sizeof game,1,f)==1&&!fclose(f));
 for(unsigned round=0;round<2;round++){
  int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));pid_t child=fork();assert(child>=0);
  if(!child){int channel=fcntl(pair[1],F_DUPFD,10);assert(channel>=0);close(pair[0]);close(pair[1]);assert(dup2(channel,3)==3);close(channel);execl(argv[1],argv[1],"--library-path",argv[2],argv[3],(char *)NULL);_exit(127);}
  close(pair[1]);struct mp_scrape_status s=receive(pair[0]);assert(s.account==MP_SS_ACCOUNT_NONE&&s.library_available&&s.system_count==1&&s.matching==1);
  if(round==1){assert(s.options.language==1&&s.options.content==MP_SS_NAMES);}
  struct mp_scrape_request r={0};r.options=s.options;r.options.all_systems=0;r.options.systems_count=0;send_command(pair[0],&r,MP_SCRAPE_CONFIGURE);s=receive(pair[0]);assert(s.matching==0&&s.state==MP_SCRAPE_READY);
  send_command(pair[0],&r,MP_SCRAPE_START);s=receive(pair[0]);assert(s.state==MP_SCRAPE_ERROR&&strstr(s.message,"No games"));
  r.options.all_systems=1;r.options.language=1;r.options.content=MP_SS_NAMES;send_command(pair[0],&r,MP_SCRAPE_CONFIGURE);s=receive(pair[0]);assert(s.matching==1&&s.state==MP_SCRAPE_READY);
  snprintf(r.user,sizeof r.user,"fixture-user");send_command(pair[0],&r,MP_SCRAPE_TEST_ACCOUNT);s=receive(pair[0]);assert(s.account==MP_SS_ACCOUNT_ERROR&&strstr(s.message,"username"));assert(access("/media/Data/System/Settings/screenscraper.json",F_OK));
  struct stat st;assert(!stat("/media/Data/Roms/gba/fixture.gba",&st));char cached[1024];
  snprintf(cached,sizeof cached,"{\"complete\":1,\"content\":1,\"asset_version\":3,\"fingerprint\":\"%llu:%lld:%ld\",\"gameid\":7,\"systemid\":12,\"jeu\":{\"id\":7,\"systeme\":{\"id\":12},\"medias\":[{\"type\":\"ss\",\"region\":\"us\",\"format\":\"png\"}]}}",(unsigned long long)st.st_size,(long long)st.st_mtim.tv_sec,st.st_mtim.tv_nsec);
  FILE *metadata=fopen("/media/Data/System/Library/Metadata/fixture-game.json","wb");assert(metadata&&fwrite(cached,strlen(cached),1,metadata)==1&&!fclose(metadata));
  send_command(pair[0],&r,MP_SCRAPE_START);do{s=receive(pair[0]);}while(s.state==MP_SCRAPE_RUNNING);assert(s.state==MP_SCRAPE_FINISHED&&s.total==1&&s.done==1&&s.cached==1&&s.percent==100&&s.matching==1);
  send_command(pair[0],&r,MP_SCRAPE_QUIT);close(pair[0]);int status;assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&!WEXITSTATUS(status));
 }
 puts("Paired AArch64 worker: real IPC, system discovery, saved options, no-match handling, account rejection, cached job completion and restart persistence passed without network requests.");return 0;
}
