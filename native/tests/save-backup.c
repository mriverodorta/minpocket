// SPDX-License-Identifier: GPL-2.0-only
/* Host test for native/save-backup.h (eMMC todo 8.4). Linux only.
 *   cc -O2 -Wall -Wextra -Werror -Inative native/tests/save-backup.c -o /tmp/save-backup && /tmp/save-backup */
#define _GNU_SOURCE
#include "save-backup.h"
#include <assert.h>

static char root[64],data[96],backups[128];

static void put(const char *rel,const char *text)
{
 char path[PATH_MAX];snprintf(path,sizeof path,"%s/%s",data,rel);
 assert(!mp_save_backup_mkdirs(path,strlen(data)+1));
 FILE *f=fopen(path,"w");assert(f);fputs(text,f);assert(!fclose(f));
}

static unsigned complete(char names[][32])
{
 struct dirent **list=NULL;int count=scandir(backups,&list,NULL,alphasort);unsigned n=0;
 for(int i=0;i<count;i++){if(mp_save_backup_name(list[i]->d_name)){if(names)snprintf(names[n],32,"%s",list[i]->d_name);n++;}
  else assert(list[i]->d_name[0]=='.'&&strncmp(list[i]->d_name,".partial-",9));free(list[i]);}
 free(list);return n;
}

static int same(const char *a,const char *b)
{
 char x[256],y[256];FILE *f=fopen(a,"r"),*g=fopen(b,"r");if(!f||!g)return 0;
 size_t n=fread(x,1,sizeof x,f),m=fread(y,1,sizeof y,g);fclose(f);fclose(g);return n==m&&!memcmp(x,y,n);
}

int main(void)
{
 snprintf(root,sizeof root,"%s","/tmp/mp-save-backup-XXXXXX");assert(mkdtemp(root));
 snprintf(data,sizeof data,"%s/Data",root);snprintf(backups,sizeof backups,"%s/Games/" MP_SAVE_BACKUP_DIR,root);
 assert(!mkdir(data,0755));

 /* names */
 assert(mp_save_backup_name("2026-12-02_183000")&&!mp_save_backup_name("2026-12-02")&&!mp_save_backup_name(".partial-2026-12-02_183000"));

 /* scan: empty, then changes in content time or name change the signature */
 struct mp_save_backup_scan a,b;assert(!mp_save_backup_scan(data,&a)&&a.files==0&&a.bytes==0);
 put("Saves/gba/Game.srm","save-1");put("States/gba/Game.state1","state-1");put("Saves/psx/Disc.mcd","card");
 assert(!mp_save_backup_scan(data,&a)&&a.files==3&&a.bytes==6+7+4);
 assert(!mp_save_backup_scan(data,&b)&&b.signature==a.signature);
 char path[PATH_MAX];snprintf(path,sizeof path,"%s/Saves/gba/Game.srm",data);
 struct timespec t[2]={{1700000000,0},{1700000000,5}};assert(!utimensat(AT_FDCWD,path,t,0));
 assert(!mp_save_backup_scan(data,&b)&&b.signature!=a.signature);

 /* state file and the due rule */
 assert(mp_save_backup_due(data,1000));
 put("System/.keep","");
 struct mp_save_backup_state st={.attempt=1000,.success=1000,.signature=0xdeadbeef,.result=MP_SAVE_BACKUP_OK},r;
 assert(!mp_save_backup_state_write(data,&st)&&!mp_save_backup_state_read(data,&r));
 assert(r.attempt==1000&&r.success==1000&&r.signature==0xdeadbeef&&r.result==MP_SAVE_BACKUP_OK);
 assert(!mp_save_backup_due(data,1000+MP_SAVE_BACKUP_INTERVAL_S-1)&&mp_save_backup_due(data,1000+MP_SAVE_BACKUP_INTERVAL_S));
 st.result=MP_SAVE_BACKUP_FAILED;assert(!mp_save_backup_state_write(data,&st));
 assert(!mp_save_backup_due(data,1000+MP_SAVE_BACKUP_RETRY_S-1)&&mp_save_backup_due(data,1000+MP_SAVE_BACKUP_RETRY_S));
 st.attempt=200000;assert(!mp_save_backup_state_write(data,&st)&&mp_save_backup_due(data,200000-86401));   /* clock moved back */

 /* one backup: complete copy with original times, no partial folder left */
 unsigned skipped=0;assert(!mp_save_backup_scan(data,&a));
 assert(mp_save_backup_run(data,backups,1764700000,&a,NULL,&skipped)==MP_SAVE_BACKUP_OK&&!skipped);
 char names[16][32];assert(complete(names)==1&&!strcmp(names[0],"2025-12-02_182640"));
 char copy[PATH_MAX];snprintf(copy,sizeof copy,"%s/%s/Saves/gba/Game.srm",backups,names[0]);
 struct stat x,y;assert(same(path,copy)&&!stat(path,&x)&&!stat(copy,&y)&&x.st_mtim.tv_sec==y.st_mtim.tv_sec&&x.st_mtim.tv_nsec==y.st_mtim.tv_nsec);
 snprintf(copy,sizeof copy,"%s/%s/States/gba/Game.state1",backups,names[0]);assert(!access(copy,F_OK));
 /* the same second twice is refused, nothing overwritten */
 assert(mp_save_backup_run(data,backups,1764700000,&a,NULL,&skipped)==MP_SAVE_BACKUP_FAILED&&complete(NULL)==1);

 /* rotation: keep the newest five */
 for(int i=1;i<=6;i++)assert(mp_save_backup_run(data,backups,1764700000+i*86400,&a,NULL,&skipped)==MP_SAVE_BACKUP_OK);
 assert(complete(names)==MP_SAVE_BACKUP_KEEP&&!strcmp(names[0],"2025-12-04_182640")&&!strcmp(names[4],"2025-12-08_182640"));

 /* stopped job: no complete backup appears, the partial folder is removed */
 volatile sig_atomic_t stop=1;
 assert(mp_save_backup_run(data,backups,1764700000+9*86400,&a,&stop,&skipped)==MP_SAVE_BACKUP_FAILED&&complete(NULL)==MP_SAVE_BACKUP_KEEP);
 /* a leftover partial folder (pulled card) goes on the next run */
 char partial[PATH_MAX];snprintf(partial,sizeof partial,"%s/.partial-2025-12-20_000000/Saves",backups);
 assert(!mp_save_backup_mkdirs(partial,strlen(backups)+1)&&!mkdir(partial,0755));
 assert(mp_save_backup_run(data,backups,1764700000+10*86400,&a,NULL,&skipped)==MP_SAVE_BACKUP_OK&&complete(NULL)==MP_SAVE_BACKUP_KEEP);

 /* no space: refused before any write */
 struct mp_save_backup_scan huge=a;huge.bytes=1ull<<62;
 assert(mp_save_backup_run(data,backups,1764700000+11*86400,&huge,NULL,&skipped)==MP_SAVE_BACKUP_FAILED&&errno==ENOSPC);

 char command[256];snprintf(command,sizeof command,"rm -rf '%s'",root);assert(!system(command));
 puts("save-backup: scan, state, due rule, copy, rotation, stop, partial cleanup and space check passed");
 return 0;
}
