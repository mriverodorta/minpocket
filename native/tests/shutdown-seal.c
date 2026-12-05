/* SPDX-License-Identifier: GPL-2.0-only */
/* mp_shutdown_storage_seal/unseal: games then data become read-only before reboot/power-off. */
#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>

struct volume {const char *path;unsigned long type;int readonly,busy;};
static struct volume volumes[2];
static char calls[64];
static struct volume *find(const char *path)
{for(unsigned i=0;i<2;i++)if(!strcmp(volumes[i].path,path))return &volumes[i];return NULL;}
static int fake_statfs(const char *path,struct statfs *s)
{struct volume *v=find(path);if(!v){errno=ENOENT;return -1;}memset(s,0,sizeof *s);s->f_type=v->type;return 0;}
static int fake_statvfs(const char *path,struct statvfs *s)
{struct volume *v=find(path);if(!v){errno=ENOENT;return -1;}memset(s,0,sizeof *s);if(v->readonly)s->f_flag=ST_RDONLY;return 0;}
static int fake_mount(const char *source,const char *path,const char *type,unsigned long flags,const void *options)
{
 assert(!source&&!type&&(flags&MS_REMOUNT)&&(flags&(MS_NOSUID|MS_NODEV|MS_NOEXEC))==(MS_NOSUID|MS_NODEV|MS_NOEXEC));
 struct volume *v=find(path);assert(v);
 /* exFAT must restate its mount options or the kernel refuses the remount; ext4 passes none. */
 if(v->type==0x2011bab0UL)assert(options&&!strcmp(options,"uid=2000,gid=2000,umask=0007"));else assert(!options);
 if(flags&MS_RDONLY){if(v->busy){errno=EBUSY;return -1;}v->readonly=1;}else v->readonly=0;
 snprintf(calls+strlen(calls),sizeof calls-strlen(calls),"%c%c",path[7],flags&MS_RDONLY?'r':'w');
 return 0;
}
#define statfs(...) fake_statfs(__VA_ARGS__)
#define statvfs(...) fake_statvfs(__VA_ARGS__)
#define mount(...) fake_mount(__VA_ARGS__)
#include "../shutdown-storage.c"
#undef statfs
#undef statvfs
#undef mount

static void reset(unsigned long games,unsigned long data)
{
 volumes[0]=(struct volume){"/media/Games",games,0,0};
 volumes[1]=(struct volume){"/media/Data",data,0,0};
 calls[0]=0;
}

int main(void)
{
 /* v2: exFAT games then ext4 data sealed in that order; unseal restores in reverse. */
 reset(0x2011bab0UL,0xef53UL);
 unsigned sealed=mp_shutdown_storage_seal();
 assert(sealed==3&&volumes[0].readonly&&volumes[1].readonly&&!strcmp(calls,"GrDr"));
 mp_shutdown_storage_unseal(sealed);
 assert(!volumes[0].readonly&&!volumes[1].readonly&&!strcmp(calls,"GrDrDwGw"));

 /* v1: no games volume; exFAT Data busy (store image open) keeps sync-only behaviour. */
 reset(0,0x2011bab0UL);volumes[0].path="/media/None";volumes[1].busy=1;
 sealed=mp_shutdown_storage_seal();
 assert(sealed==0&&!volumes[1].readonly&&!calls[0]);
 mp_shutdown_storage_unseal(sealed);assert(!calls[0]);

 /* Already read-only or unknown filesystem types are left alone. */
 reset(0x2011bab0UL,0x9123683eUL);volumes[0].readonly=1;
 sealed=mp_shutdown_storage_seal();
 assert(sealed==0&&!calls[0]);

 /* Partial: games busy, data sealed; only data is restored. */
 reset(0x2011bab0UL,0xef53UL);volumes[0].busy=1;
 sealed=mp_shutdown_storage_seal();
 assert(sealed==2&&!volumes[0].readonly&&volumes[1].readonly&&!strcmp(calls,"Dr"));
 mp_shutdown_storage_unseal(sealed);assert(!strcmp(calls,"DrDw"));
 puts("Seal order games→data, reverse unseal, busy fallback, read-only/unknown skip and partial restore passed.");
 return 0;
}
