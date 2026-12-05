// SPDX-License-Identifier: GPL-2.0-only
#define _GNU_SOURCE
#include "asset-platform.h"
#include "library-paths.h"
#include "storage-layout.h"
#include "startup-trace.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <pthread.h>
#include <glob.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>
static int ensure_dir(int parent, const char *name)
{
 if(mkdirat(parent,name,0770)&&errno!=EEXIST)return -1;
 return openat(parent,name,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
}

/* A move can be retried after a reboot. Never replace an existing entry. */
static int move_data_entry(int source, const char *name, int target)
{
 if(!renameat2(source,name,target,name,RENAME_NOREPLACE)||errno==ENOENT)return 0;
 if(errno==EEXIST){fprintf(stderr,"Data layout: kept the duplicate %s at its original path\n",name);return 0;}
 return -1;
}

static void own_v2(int root);
static void mount_games_v2(void);

static int prepare_layout(void)
{
 mp_startup_trace("data_layout_begin");
 int root=open(MP_DATA_ROOT,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
 if(root<0)return -1;
 if(mp_library_prepare_user_directories(root)){close(root);return -1;}
 int system=ensure_dir(root,"System"), scratch=ensure_dir(root,"tmp"), diagnostics=-1;
 int result=-1;
 if(system<0||scratch<0)goto done;
 const char *folders[]={"Library","AppData","RuntimePacks","Cache","Settings","Diagnostics",".minpocket"};
 for(unsigned i=0;i<sizeof folders/sizeof folders[0];i++)
  if(move_data_entry(root,folders[i],system))goto done;
 const char *directories[]={"Library","AppData","RuntimePacks","Cache","Settings","Diagnostics"};
 for(unsigned i=0;i<sizeof directories/sizeof directories[0];i++){
  int fd=ensure_dir(system,directories[i]);
  if(fd<0)goto done;
  close(fd);
 }
 diagnostics=ensure_dir(system,"Diagnostics");
 if(diagnostics<0||move_data_entry(root,"minpocket-rk817-before.txt",diagnostics)||
    move_data_entry(root,".minpocket-rk817-calibrated-v1",system)||
    move_data_entry(root,"reference-provenance.json",system)||
    move_data_entry(root,"AppPlatformTests",scratch))goto done;
 own_v2(root);mount_games_v2();
 mp_startup_trace("data_layout_sync_begin");if(syncfs(root))goto done;mp_startup_trace("data_layout_sync_end");
 int marker=open(MP_DATA_LAYOUT_READY,O_WRONLY|O_CREAT|O_CLOEXEC|O_NOFOLLOW,0600);
 if(marker<0)goto done;
 result=close(marker);
 done:
 if(diagnostics>=0)close(diagnostics);
 if(system>=0)close(system);
 if(scratch>=0)close(scratch);
 close(root);
 mp_startup_trace("data_layout_end");return result;
}

static int mounted_at(const char *device,const char *target_path,const char *fstype)
{
 FILE *f=fopen("/proc/mounts","r");if(!f)return 0;
 char line[1024],source[256],target[256],type[64];int ok=0;
 while(fgets(line,sizeof line,f))if(sscanf(line,"%255s %255s %63s",source,target,type)==3&&(!device||!strcmp(source,device))&&!strcmp(target,target_path)&&!strcmp(type,fstype)){ok=1;break;}
 fclose(f);return ok;
}

#ifndef MS_LAZYTIME
#define MS_LAZYTIME (1<<25)
#endif
/* Layout v2: ext4 `data` partition at /media/Data (journaled, real ownership).
 * eMMC todo 8.2: noatime + lazytime. Timestamp-only inode updates stay in memory until the inode is written
 * for another reason, a sync (shutdown seal) or 24 h; file data and size are unaffected. */
static int mount_data_v2(const char *target_path)
{
 char device[80];
 if(mp_storage_sd_partition("data",mp_storage_v3_find("data"),device,sizeof device))return 0;
 if(mkdir(target_path,0755)&&errno!=EEXIST)return 0;
 return mounted_at(device,target_path,"ext4")||
        !mount(device,target_path,"ext4",MS_NOSUID|MS_NODEV|MS_NOEXEC|MS_NOATIME|MS_LAZYTIME,"errors=remount-ro");
}

/* Layout v2 user folders are owned by the app account (uid/gid 2000, 0770), matching
 * the exFAT presentation without group-writable files. */
static void own_v2(int root)
{
 if(fchown(root,2000,2000)==0)(void)fchmod(root,0770);
 const char *folders[]={"Bios","Palettes","Roms","Saves","States","System","tmp","System/Library","System/AppData",
                        "System/RuntimePacks","System/Cache","System/Settings","System/Diagnostics"};
 for(unsigned i=0;i<sizeof folders/sizeof folders[0];i++){
  int fd=openat(root,folders[i],O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
  if(fd<0)continue;
  if(fchown(fd,2000,2000)==0)(void)fchmod(fd,0770);
  close(fd);
 }
}

/* Layout v2: exFAT `games` (SD only) at /media/Games; Roms and Bios appear under
 * /media/Data so every existing path keeps working. Missing card: empty folders. */
static void mount_games_v2(void)
{
 char device[80],status[32]={0};
 FILE *f=fopen("/run/minpocket-data.status","r");if(f){if(!fgets(status,sizeof status,f))status[0]=0;fclose(f);}
 int first_boot=!strncmp(status,"initialized",11);
 if(mp_storage_sd_partition("games",NULL,device,sizeof device)&&
    (!first_boot||mp_storage_sd_unnamed_at(MP_STORAGE_V3_GAMES_START,device,sizeof device)))return;
 if(mkdir(MP_STORAGE_GAMES_ROOT,0755)&&errno!=EEXIST)return;
 /* Read-only from boot (todo 2.3): no dirty exFAT flag, safe to pull. File Manager makes it
  * writable on request until it exits (minpocket-library storage games-writable). */
 const unsigned long flags=MS_NOSUID|MS_NODEV|MS_NOEXEC;const char *options="uid=2000,gid=2000,umask=0007";
 if(!mounted_at(device,MP_STORAGE_GAMES_ROOT,"exfat")&&
    mount(device,MP_STORAGE_GAMES_ROOT,"exfat",flags|MS_RDONLY,options)){
  perror("MinPocket games mount");return;
 }
 int games=open(MP_STORAGE_GAMES_ROOT,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
 if(games<0)return;
 /* Create Bios, Palettes/<systems> and Roms/<systems> only when missing (first boot, or Palettes added to an
  * existing card), in a short read-write window. */
 if((faccessat(games,"Roms",F_OK,0)||faccessat(games,"Bios",F_OK,0)||faccessat(games,"Palettes/nes",F_OK,0))&&
    !mount(NULL,MP_STORAGE_GAMES_ROOT,NULL,MS_REMOUNT|flags,options)){
  (void)mp_library_prepare_user_directories(games);
  (void)syncfs(games);
  if(mount(NULL,MP_STORAGE_GAMES_ROOT,NULL,MS_REMOUNT|MS_RDONLY|flags,options))perror("MinPocket games read-only");
 }
 close(games);
 const char *folders[]={"Roms","Bios","Palettes"};
 for(unsigned i=0;i<sizeof folders/sizeof folders[0];i++){
  char source[128],target[128];
  snprintf(source,sizeof source,MP_STORAGE_GAMES_ROOT "/%s",folders[i]);
  snprintf(target,sizeof target,MP_DATA_ROOT "/%s",folders[i]);
  if(!mkdir(target,0770))(void)!chown(target,2000,2000); /* mount point on cards set up before Palettes */
  if(!mounted_at(NULL,target,"exfat")&&mount(source,target,NULL,MS_BIND,NULL))perror("MinPocket games bind");
 }
}

static int mount_data(const char *target_path)
{
 char status[32]={0};FILE *f=fopen("/run/minpocket-data.status","r");if(!f)return 0;
 int ok=fgets(status,sizeof status,f)!=NULL;fclose(f);
 if(!ok||(strcmp(status,"existing\n")&&strcmp(status,"initialized\n")&&strcmp(status,"existing")&&strcmp(status,"initialized")))return 0;
 if(access(MP_STORAGE_V3_MARKER,F_OK))return 0; /* layout v1 retired 2026-12-01 */
 return mount_data_v2(target_path);
}

int mp_asset_data_ready(void *context)
{
 const char *target=context?(const char *)context:MP_DATA_ROOT;
 if(strcmp(target,MP_DATA_ROOT))return mount_data(target);
 static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
 if(pthread_mutex_trylock(&lock))return 0;
 int ready=!access(MP_DATA_LAYOUT_READY,F_OK);
 if(!ready&&mount_data(target)){
  ready=prepare_layout()==0;
  if(!ready)perror("MinPocket Data layout");
 }
 pthread_mutex_unlock(&lock);
 return ready;
}
