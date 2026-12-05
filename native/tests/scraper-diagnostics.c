/* SPDX-License-Identifier: GPL-2.0-only */
/* Isolated target fixture: refuses an existing /media/Data. */
#define _GNU_SOURCE
#include "../scraper/protocol.h"
#include <assert.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
static void receive(int fd){struct pollfd p={fd,POLLIN,0};assert(poll(&p,1,5000)>0);struct mp_scrape_status s;assert(recv(fd,&s,sizeof s,MSG_TRUNC)==sizeof s&&s.magic==MP_SCRAPER_MAGIC&&s.version==MP_SCRAPER_VERSION);}
int main(int argc,char **argv){
 assert(argc==4&&!mkdir("/media/Data",0700));int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));pid_t child=fork();assert(child>=0);
 if(!child){int fd=fcntl(pair[1],F_DUPFD,10);assert(fd>=0);close(pair[0]);close(pair[1]);assert(dup2(fd,3)==3);close(fd);execl(argv[1],argv[1],"--library-path",argv[2],argv[3],(char *)NULL);_exit(127);}
 close(pair[1]);receive(pair[0]);struct mp_scrape_request r={.magic=MP_SCRAPER_MAGIC,.version=MP_SCRAPER_VERSION,.command=MP_SCRAPE_TEST_ACCOUNT};
 snprintf(r.user,sizeof r.user,"PrivateFixtureUser");memset(r.password,'x',sizeof r.password);memcpy(r.password,"PrivateFixturePassword",22);assert(send(pair[0],&r,sizeof r,MSG_NOSIGNAL)==sizeof r);
 memset(&r,0,sizeof r);r.magic=MP_SCRAPER_MAGIC;r.version=MP_SCRAPER_VERSION;r.command=MP_SCRAPE_STATUS;assert(send(pair[0],&r,sizeof r,MSG_NOSIGNAL)==sizeof r);receive(pair[0]);
 assert(!kill(child,SIGSEGV));int status;assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==128+SIGSEGV);close(pair[0]);
 FILE *f=fopen("/media/Data/System/Diagnostics/screenscraper.log","rb");assert(f);char log[16384];size_t n=fread(log,1,sizeof log-1,f);log[n]=0;fclose(f);
 assert(strstr(log,"worker-start")&&strstr(log,"worker-fatal signal=0xb")&&!strstr(log,"PrivateFixtureUser")&&!strstr(log,"PrivateFixturePassword"));
 puts("Target diagnostics: fatal signal persisted and request credentials excluded without network requests.");return 0;
}
