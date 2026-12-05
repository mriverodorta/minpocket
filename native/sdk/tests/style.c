/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "../include/minpocket.h"
#include "../include/minpocket-style.h"
#include "../../session/protocol.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
/* Run in an isolated root-owned test host, before the OS publishes its policy. */
static void policy(const char *text,unsigned mode)
{FILE *f=fopen(MP_STYLE_PATH ".test","w");assert(f);assert(fputs(text,f)>=0&&!fclose(f));assert(!chmod(MP_STYLE_PATH ".test",mode)&&!rename(MP_STYLE_PATH ".test",MP_STYLE_PATH));struct timespec t={0,270000000};assert(!nanosleep(&t,NULL));}
int main(void)
{
 assert(geteuid()==0&&access(MP_STYLE_PATH,F_OK));
 int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_NONBLOCK,0,pair));int channel=fcntl(pair[0],F_DUPFD_CLOEXEC,10),peer=fcntl(pair[1],F_DUPFD_CLOEXEC,10);assert(channel>=10&&peer>=10);close(pair[0]);close(pair[1]);assert(dup2(channel,3)==3);close(channel);
 int memory=memfd_create("style-session",0);assert(memory>=0&&!ftruncate(memory,sizeof(struct mp_app_surface)));if(memory!=4){assert(dup2(memory,4)==4);close(memory);}
 mp_client *client=mp_client_open(0);assert(client);mp_event e;assert(!mp_client_poll(client,&e,0));
 uint64_t gen=mp_style_get().generation;
 for(unsigned f=0;f<6;f++)for(unsigned i=0;i<5;i++){
  char value[32];snprintf(value,sizeof value,"1 %u %u\n",f,i);policy(value,0644);
  mp_style_selection s=mp_style_get();assert(s.font==f&&s.icons==i);
  if(f||i){assert(s.generation>gen);assert(mp_client_wait(client,-1,0)==1);assert(mp_client_poll(client,&e,0)==1&&e.type==MP_EVENT_STYLE&&e.a==(int)f&&e.b==(int)i);}else assert(s.generation==gen);
  assert(!mp_client_poll(client,&e,0));gen=s.generation;
 }
 const char *invalid[]={"1 6 0\n","1 0 5\n","2 0 0\n","1 0 0 extra\n","bad\n"};
 for(unsigned n=0;n<sizeof invalid/sizeof *invalid;n++){policy(invalid[n],0644);assert(mp_style_get().generation==gen&&!mp_client_poll(client,&e,0));}
 policy("1 0 0\n",0666);assert(mp_style_get().generation==gen&&!mp_client_poll(client,&e,0));
 assert(!unlink(MP_STYLE_PATH));assert(!symlink("/etc/passwd",MP_STYLE_PATH));struct timespec t={0,270000000};nanosleep(&t,NULL);assert(mp_style_get().generation==gen);assert(!unlink(MP_STYLE_PATH));
 assert(mp_style_get().font==5&&mp_style_get().icons==4);mp_client_close(client);close(peer);
 puts("Shared style policy: 30 combinations, automatic SDK events, independent values, unsafe/malformed/symlink rejection and last-valid fallback passed.");return 0;
}
