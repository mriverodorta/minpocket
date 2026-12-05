/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
static const char fixture[]="/tmp/minpocket-shutdown-storage-state",trace[]="/tmp/minpocket-shutdown-storage-trace";
static int state(void){FILE *f=fopen(fixture,"r");assert(f);int c=fgetc(f);fclose(f);return c;}
static void value(int c){FILE *f=fopen(fixture,"w");assert(f&&fputc(c,f)!=EOF&&!fclose(f));}
static int fake_statfs(const char *path,struct statfs *s){assert(!strcmp(path,"/var/lib/minpocket/applications"));memset(s,0,sizeof *s);s->f_type=0xef53;return 0;}
static int fake_statvfs(const char *path,struct statvfs *s){assert(!strcmp(path,"/var/lib/minpocket/applications"));memset(s,0,sizeof *s);if(state()=='R')s->f_flag=ST_RDONLY;return 0;}
static int fake_mount(const char *source,const char *path,const char *type,unsigned long flags,const void *options)
{
 assert(!source&&!type&&!strcmp(path,"/var/lib/minpocket/applications")&&!strcmp(options,"errors=remount-ro"));
 assert((flags&(MS_REMOUNT|MS_NOSUID|MS_NODEV|MS_NOATIME))==(MS_REMOUNT|MS_NOSUID|MS_NODEV|MS_NOATIME));
 if((flags&MS_RDONLY)&&state()=='B'){errno=EBUSY;return -1;}
 if((flags&MS_RDONLY)&&state()=='D')usleep(700000);
 int c=flags&MS_RDONLY?'R':'W';value(c);FILE *log=fopen(trace,"a");assert(log&&fputc(c,log)!=EOF&&!fclose(log));return 0;
}
#define statfs(...) fake_statfs(__VA_ARGS__)
#define statvfs(...) fake_statvfs(__VA_ARGS__)
#define mount(...) fake_mount(__VA_ARGS__)
#include "../shutdown-storage.c"
#undef statfs
#undef statvfs
#undef mount
static uint64_t now(void){struct timespec t;assert(!clock_gettime(CLOCK_BOOTTIME,&t));return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;}
static void clear_trace(void){FILE *f=fopen(trace,"w");assert(f&&!fclose(f));}
static void expected(const char *text){char b[16]={0};FILE *f=fopen(trace,"r");assert(f);assert(fread(b,1,sizeof b-1,f)==strlen(text));fclose(f);assert(!strcmp(b,text));}
static void run_case(int initial,const char *log)
{
 value(initial);clear_trace();struct mp_shutdown_storage s={.fd=-1};uint64_t begin=now();
 while(!mp_shutdown_storage_ready(&s,now(),0)){assert(now()<begin+1000);usleep(10000);}
 assert(now()<begin+650);mp_shutdown_storage_restore(&s);int status;assert(waitpid(-1,&status,0)>0&&WIFEXITED(status)&&!WEXITSTATUS(status));expected(log);
}
int main(int argc,char **argv)
{
 if(argc==2&&!strcmp(argv[1],"--shutdown-storage-worker"))return mp_shutdown_storage_worker();
 assert(argc==1);value('W');clear_trace();struct mp_shutdown_storage emergency={.fd=-1};
 assert(mp_shutdown_storage_ready(&emergency,now(),1)&&!emergency.started);expected("");
 if(geteuid()){unlink(fixture);unlink(trace);puts("Emergency bypass passed; storage worker checks require root.");return 0;}
 run_case('W',"RW");assert(state()=='W');
 run_case('B',"");assert(state()=='B');
 run_case('R',"");assert(state()=='R');
 run_case('D',"RW");assert(state()=='W');
 unlink(fixture);unlink(trace);
 puts("Normal RO/RW restoration, busy storage, preexisting read-only protection, bounded timeout/late completion and emergency bypass passed.");return 0;
}
