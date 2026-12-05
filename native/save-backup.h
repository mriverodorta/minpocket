/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SAVE_BACKUP_H
#define MP_SAVE_BACKUP_H
/* eMMC todo 8.4: rotating backup of saves and states to the games card.
 * Design: docs/superpowers/plans/2026-12-02-emmc-games-library-design.md (8.4).
 *
 * Saves and states live on the internal `data` partition (/media/Data/Saves, /media/Data/States). While Home is
 * idle, at most once a day and only when something changed, `minpocket-library idle-jobs` copies both folders to
 * <games card>/MinPocket/Backups/<YYYY-MM-DD_HHMMSS>/ and keeps the newest MP_SAVE_BACKUP_KEEP copies.
 * Each copy is built in a ".partial-" folder (every file: temp -> fsync -> byte compare -> original times ->
 * rename, see rom-cache.h) and renamed into place when complete, so a pulled card or a stopped job never leaves
 * a backup that looks complete. The card is mounted read-only; the caller opens and closes the write window.
 *
 * Header-only; every function takes explicit roots so host tests use temporary folders. */
#include "rom-cache.h"
#include <dirent.h>
#include <signal.h>
#include <sys/statvfs.h>

#define MP_SAVE_BACKUP_DIR "MinPocket/Backups"            /* on the games card */
#define MP_SAVE_BACKUP_STATE "/System/.minpocket-save-backup" /* under the data root */
#define MP_SAVE_BACKUP_KEEP 5u
#define MP_SAVE_BACKUP_INTERVAL_S (24*3600)
#define MP_SAVE_BACKUP_RETRY_S 3600                      /* after a failure (no card, no space) */
#define MP_SAVE_BACKUP_MARGIN (64ull<<20)                /* free space kept on the card */
#define MP_SAVE_BACKUP_DEPTH 4

enum { MP_SAVE_BACKUP_OK=0, MP_SAVE_BACKUP_UNCHANGED=1, MP_SAVE_BACKUP_FAILED=2 };

struct mp_save_backup_scan { uint32_t signature; unsigned long long bytes; unsigned files; };

static inline int mp_save_backup_walk(const char *root,const char *relative,int depth,struct mp_save_backup_scan *s)
{
 char path[PATH_MAX];if(snprintf(path,sizeof path,"%s/%s",root,relative)>=(int)sizeof path)return -1;
 struct dirent **list=NULL;int count=scandir(path,&list,NULL,alphasort);
 if(count<0)return errno==ENOENT?0:-1;
 int rc=0;
 for(int i=0;i<count;i++){
  const char *name=list[i]->d_name;char child[PATH_MAX];struct stat st;
  if(!rc&&name[0]!='.'&&snprintf(child,sizeof child,"%s/%s",relative,name)<(int)sizeof child){
   char full[PATH_MAX];
   if(snprintf(full,sizeof full,"%s/%s",root,child)>=(int)sizeof full||lstat(full,&st))rc=-1;
   else if(S_ISDIR(st.st_mode)&&depth>0)rc=mp_save_backup_walk(root,child,depth-1,s);
   else if(S_ISREG(st.st_mode)){
    long long t[3]={(long long)st.st_size,(long long)st.st_mtim.tv_sec,(long long)st.st_mtim.tv_nsec};
    s->signature=mp_rom_cache_crc(s->signature,(const unsigned char *)child,strlen(child)+1);
    s->signature=mp_rom_cache_crc(s->signature,(const unsigned char *)t,sizeof t);
    s->bytes+=(unsigned long long)st.st_size;s->files++;
   }
  }
  free(list[i]);
 }
 free(list);return rc;
}

/* Saves/ and States/ under `data_root`: names, sizes and mtimes. */
static inline int mp_save_backup_scan(const char *data_root,struct mp_save_backup_scan *s)
{
 *s=(struct mp_save_backup_scan){0};
 return mp_save_backup_walk(data_root,"Saves",MP_SAVE_BACKUP_DEPTH,s)||mp_save_backup_walk(data_root,"States",MP_SAVE_BACKUP_DEPTH,s)?-1:0;
}

/* State file: "MPSB1 <last attempt> <last backup> <signature> <result>\n". */
struct mp_save_backup_state { long long attempt,success; uint32_t signature; int result; };

static inline int mp_save_backup_state_read(const char *data_root,struct mp_save_backup_state *st)
{
 char path[PATH_MAX],text[128];*st=(struct mp_save_backup_state){0};
 if(snprintf(path,sizeof path,"%s" MP_SAVE_BACKUP_STATE,data_root)>=(int)sizeof path)return -1;
 int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return -1;
 ssize_t n=read(fd,text,sizeof text-1);close(fd);if(n<=0)return -1;text[n]=0;
 unsigned signature=0;
 if(sscanf(text,"MPSB1 %lld %lld %x %d",&st->attempt,&st->success,&signature,&st->result)!=4){*st=(struct mp_save_backup_state){0};return -1;}
 st->signature=signature;return 0;
}

static inline int mp_save_backup_state_write(const char *data_root,const struct mp_save_backup_state *st)
{
 char path[PATH_MAX],temporary[PATH_MAX],text[128];
 if(snprintf(path,sizeof path,"%s" MP_SAVE_BACKUP_STATE,data_root)>=(int)sizeof path||
    snprintf(temporary,sizeof temporary,"%s.tmp",path)>=(int)sizeof temporary)return -1;
 int length=snprintf(text,sizeof text,"MPSB1 %lld %lld %08x %d\n",st->attempt,st->success,st->signature,st->result);
 int fd=open(temporary,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC|O_NOFOLLOW,0600);if(fd<0)return -1;
 int ok=write(fd,text,(size_t)length)==length&&!fsync(fd);
 if(close(fd))ok=0;
 if(!ok||rename(temporary,path)){(void)unlink(temporary);return -1;}
 return 0;
}

/* Time-based only (cheap enough for the launcher's idle tick): daily after a backup or an unchanged check,
 * hourly after a failure. A clock that moved back by more than a day counts as due. */
static inline int mp_save_backup_due(const char *data_root,long long now)
{
 struct mp_save_backup_state st;if(mp_save_backup_state_read(data_root,&st))return 1;
 long long wait=st.result==MP_SAVE_BACKUP_FAILED?MP_SAVE_BACKUP_RETRY_S:MP_SAVE_BACKUP_INTERVAL_S;
 return now<st.attempt-86400||now-st.attempt>=wait;
}

static inline int mp_save_backup_name(const char *name)
{
 /* YYYY-MM-DD_HHMMSS */
 static const char shape[]="dddd-dd-dd_dddddd";
 if(strlen(name)!=sizeof shape-1)return 0;
 for(size_t i=0;shape[i];i++)if(shape[i]=='d'?!isdigit((unsigned char)name[i]):name[i]!=shape[i])return 0;
 return 1;
}

/* Recursive delete limited to `path` (no symlink following). */
static inline int mp_save_backup_remove(const char *path,int depth)
{
 struct stat st;if(lstat(path,&st))return errno==ENOENT?0:-1;
 if(!S_ISDIR(st.st_mode))return unlink(path);
 if(depth<0)return -1;
 DIR *d=opendir(path);if(!d)return -1;
 struct dirent *ent;int rc=0;
 while((ent=readdir(d))){
  if(ent->d_name[0]=='.'&&(!ent->d_name[1]||(ent->d_name[1]=='.'&&!ent->d_name[2])))continue;
  char child[PATH_MAX];if(snprintf(child,sizeof child,"%s/%s",path,ent->d_name)>=(int)sizeof child){rc=-1;continue;}
  if(mp_save_backup_remove(child,depth-1))rc=-1;
 }
 closedir(d);
 return rmdir(path)||rc?-1:0;
}

/* Keep the newest `keep` complete backups; remove every ".partial-" folder. */
static inline int mp_save_backup_rotate(const char *backups,unsigned keep)
{
 struct dirent **list=NULL;int count=scandir(backups,&list,NULL,alphasort);if(count<0)return errno==ENOENT?0:-1;
 unsigned complete=0;int rc=0;
 for(int i=0;i<count;i++)complete+=mp_save_backup_name(list[i]->d_name)?1u:0u;
 for(int i=0;i<count;i++){
  const char *name=list[i]->d_name;char path[PATH_MAX];
  int partial=!strncmp(name,".partial-",9),old=mp_save_backup_name(name)&&complete>keep;
  if((partial||old)&&snprintf(path,sizeof path,"%s/%s",backups,name)<(int)sizeof path&&mp_save_backup_remove(path,MP_SAVE_BACKUP_DEPTH+2))rc=-1;
  if(old)complete--;
  free(list[i]);
 }
 free(list);return rc;
}

static inline int mp_save_backup_mkdirs(char *path,size_t base)
{
 for(char *p=path+base;(p=strchr(p,'/'));p++){*p=0;int bad=mkdir(path,0755)&&errno!=EEXIST;*p='/';if(bad)return -1;}
 return 0;
}

static inline int mp_save_backup_copy_tree(const char *data_root,const char *relative,const char *target,int depth,
                                           const volatile sig_atomic_t *stop,unsigned *skipped)
{
 char path[PATH_MAX];if(snprintf(path,sizeof path,"%s/%s",data_root,relative)>=(int)sizeof path)return -1;
 struct dirent **list=NULL;int count=scandir(path,&list,NULL,alphasort);
 if(count<0)return errno==ENOENT?0:-1;
 int rc=0;
 for(int i=0;i<count;i++){
  const char *name=list[i]->d_name;char child[PATH_MAX],source[PATH_MAX],destination[PATH_MAX],temporary[PATH_MAX];struct stat st;
  if(!rc&&stop&&*stop)rc=-1;
  if(!rc&&name[0]!='.'&&snprintf(child,sizeof child,"%s/%s",relative,name)<(int)sizeof child&&
     snprintf(source,sizeof source,"%s/%s",data_root,child)<(int)sizeof source&&!lstat(source,&st)){
   if(S_ISDIR(st.st_mode)&&depth>0)rc=mp_save_backup_copy_tree(data_root,child,target,depth-1,stop,skipped);
   else if(S_ISREG(st.st_mode)){
    if(snprintf(destination,sizeof destination,"%s/%s",target,child)>=(int)sizeof destination||
       snprintf(temporary,sizeof temporary,"%s/%s.mp-tmp",target,child)>=(int)sizeof temporary||
       mp_save_backup_mkdirs(destination,strlen(target)+1))rc=-1;
    else{
     struct mp_rom_cache_file f={0};
     if(mp_rom_cache_copy(source,destination,temporary,&f)){
      /* A name the card's filesystem refuses (exFAT forbids some characters) is skipped, not fatal. */
      if(errno==EINVAL||errno==EILSEQ||errno==ENAMETOOLONG)(*skipped)++;else rc=-1;
     }
    }
   }
  }
  free(list[i]);
 }
 free(list);return rc;
}

/* One backup into `backups` (created if missing). `when` names it. Returns MP_SAVE_BACKUP_OK or _FAILED.
 * `stop` (may be NULL) aborts between files. The caller has the card writable and syncs it afterwards. */
static inline int mp_save_backup_run(const char *data_root,const char *backups,time_t when,const struct mp_save_backup_scan *scan,
                                     const volatile sig_atomic_t *stop,unsigned *skipped)
{
 char name[32],partial[PATH_MAX],final[PATH_MAX];struct tm tm;
 *skipped=0;
 if(!gmtime_r(&when,&tm)||!strftime(name,sizeof name,"%Y-%m-%d_%H%M%S",&tm))return MP_SAVE_BACKUP_FAILED;
 if(snprintf(partial,sizeof partial,"%s/.partial-%s",backups,name)>=(int)sizeof partial||
    snprintf(final,sizeof final,"%s/%s",backups,name)>=(int)sizeof final)return MP_SAVE_BACKUP_FAILED;
 char parent[PATH_MAX];if(snprintf(parent,sizeof parent,"%s/",backups)>=(int)sizeof parent||mp_save_backup_mkdirs(parent,1))return MP_SAVE_BACKUP_FAILED;
 (void)mp_save_backup_rotate(backups,MP_SAVE_BACKUP_KEEP);          /* old partial folders first */
 struct statvfs fs;
 if(statvfs(backups,&fs)||(unsigned long long)fs.f_bavail*fs.f_frsize<scan->bytes+MP_SAVE_BACKUP_MARGIN){errno=ENOSPC;return MP_SAVE_BACKUP_FAILED;}
 if(!access(final,F_OK)){errno=EEXIST;return MP_SAVE_BACKUP_FAILED;}
 if(mkdir(partial,0755))return MP_SAVE_BACKUP_FAILED;
 int rc=mp_save_backup_copy_tree(data_root,"Saves",partial,MP_SAVE_BACKUP_DEPTH,stop,skipped);
 if(!rc)rc=mp_save_backup_copy_tree(data_root,"States",partial,MP_SAVE_BACKUP_DEPTH,stop,skipped);
 if(!rc){int d=open(partial,O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(d>=0){if(fsync(d))rc=-1;close(d);}}
 if(!rc&&rename(partial,final))rc=-1;
 if(rc){int error=errno;(void)mp_save_backup_remove(partial,MP_SAVE_BACKUP_DEPTH+2);errno=error;return MP_SAVE_BACKUP_FAILED;}
 (void)mp_save_backup_rotate(backups,MP_SAVE_BACKUP_KEEP);
 return MP_SAVE_BACKUP_OK;
}
#endif
