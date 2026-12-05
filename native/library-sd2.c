/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "library-paths.h"
#include "library-source.h"
#include <dirent.h>
#include <errno.h>
#include <glob.h>
#include <sys/mount.h>
#include <sys/file.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/sysmacros.h>

#define SD2_HOST "/sys/bus/platform/devices/fe000000.mmc"
#define SD2_DISKS SD2_HOST "/mmc_host/mmc*/mmc*:*/block/mmcblk*"
#define SD2_SEQUENCE "/run/minpocket-sd2.sequence"

static int read_token(const char *path, char value[64])
{
    FILE *file = fopen(path, "r");
    if (!file)
        return -1;
    int result = fscanf(file, "%63s", value) == 1 ? 0 : -1;
    fclose(file);
    return result;
}

static void detach_volumes(void)
{
    DIR *dir = opendir(MP_SD2_ROOT);
    if (!dir)
        return;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        if (entry->d_name[0] == '.')
            continue;
        char target[sizeof MP_SD2_ROOT + 256];
        snprintf(target, sizeof target, MP_SD2_ROOT "/%s", entry->d_name);
        (void)umount2(target, MNT_DETACH);
        (void)rmdir(target);
    }
    closedir(dir);
}

static int mount_volume(const char *source, const char *cid, unsigned part)
{
    char device[96], target[128];
    if (snprintf(device, sizeof device, "/dev/%s", strrchr(source, '/') + 1)
        >= (int)sizeof device)
        return 0;
    snprintf(target, sizeof target, MP_SD2_ROOT "/%s-p%u", cid, part);
    if (mkdir(target, 0755) && errno != EEXIST)
        return 0;

    struct stat medium, mounted;
    if (stat(device, &medium) || !S_ISBLK(medium.st_mode) || stat(target, &mounted))
        goto unused;
    if (mounted.st_dev == medium.st_rdev)
        return 1;
    const unsigned long flags = MS_NOSUID | MS_NODEV | MS_NOEXEC | MS_NOATIME;
    const char *filesystems[]={"exfat","vfat","ext4"};
    const char *options[]={"uid=2000,gid=2000,umask=0007",
                           "uid=2000,gid=2000,umask=0007,utf8=1",NULL};
    for(unsigned i=0;i<sizeof filesystems/sizeof *filesystems;i++){
        if(!mount(device,target,filesystems[i],flags,options[i]))
            return 1;
        if((errno==EROFS||errno==EACCES)&&
           !mount(device,target,filesystems[i],flags|MS_RDONLY,i==2?"noload":options[i]))
            return 1;
    }
unused:
    (void)rmdir(target);
    return 0;
}

static int mount_sd2(int explicit)
{
    if (access(SD2_HOST "/driver", F_OK)) {
        /* The primary SD startup has enabled these deferred probes already. */
        int fd = open("/sys/bus/platform/drivers/dwmmc_rockchip/bind", O_WRONLY | O_CLOEXEC);
        if (fd >= 0) {
            static const char device[] = "fe000000.mmc\n";
            (void)write(fd, device, sizeof device - 1);
            close(fd);
        }
    }

    glob_t disks = {0};
    if (glob(SD2_DISKS, 0, NULL, &disks) || disks.gl_pathc != 1) {
        globfree(&disks);
        (void)unlink(SD2_SEQUENCE);
        detach_volumes();
        return ENODEV;
    }
    int error=EIO;
    const char *disk = disks.gl_pathv[0];
    char path[1024], sequence[64], previous[64], cid[64];
    snprintf(path, sizeof path, "%s/diskseq", disk);
    if (read_token(path, sequence))
        goto done;
    if (mkdir(MP_SD2_ROOT, 0755) && errno != EEXIST)
        goto done;
    int same_sequence=!read_token(SD2_SEQUENCE,previous)&&!strcmp(previous,sequence);
    if(same_sequence&&!explicit){error=0;goto done;}
    if(!same_sequence){
        detach_volumes();
        (void)unlink(SD2_SEQUENCE);
    }
    snprintf(path, sizeof path, "%s/device/cid", disk);
    if (read_token(path, cid) || strlen(cid) != 32 ||
        strspn(cid, "0123456789abcdef") != 32)
        goto done;

    snprintf(path, sizeof path, "%s/mmcblk*p*", disk);
    glob_t partitions = {0};
    int result = glob(path, 0, NULL, &partitions);
    int mounted = 0;
    if (result == GLOB_NOMATCH)
        mounted = mount_volume(disk, cid, 0);
    for (size_t i = 0; !result && i < partitions.gl_pathc; ++i) {
        unsigned part;
        snprintf(path, sizeof path, "%s/partition", partitions.gl_pathv[i]);
        if (!read_token(path, previous) && sscanf(previous, "%u", &part) == 1 && part)
            mounted |= mount_volume(partitions.gl_pathv[i], cid, part);
    }
    globfree(&partitions);
    snprintf(path, sizeof path, "%s/diskseq", disk);
    if (mounted && (read_token(path, previous) || strcmp(previous, sequence))) {
        detach_volumes();
        goto done;
    }
    if (mounted) {
        error=0;
        FILE *file = fopen(SD2_SEQUENCE, "w");
        if (file) {
            fprintf(file, "%s\n", sequence);
            fclose(file);
        }
    }
done:
    globfree(&disks);
    return error;
}

static int storage_lock(void)
{
    int fd=open("/run/minpocket-sd2.lock",O_CREAT|O_NOFOLLOW|O_RDWR|O_CLOEXEC,0600);
    if(fd>=0&&flock(fd,LOCK_EX)){int error=errno;close(fd);errno=error;return -1;}
    return fd;
}

void mp_library_mount_sd2(void)
{
    int fd=storage_lock();
    if(fd>=0){(void)mount_sd2(0);close(fd);}
}

static int unmount_volume(const char *name)
{
    if(!mp_library_sd2_volume(name))return EINVAL;
    char target[128];
    snprintf(target,sizeof target,MP_SD2_ROOT "/%s",name);
    if(umount2(target,0))return errno;
    (void)rmdir(target);
    return 0;
}

/* Layout v2 games partition: every mount of it (/media/Games and its Roms/Bios/Palettes binds) follows
 * one mode. Writable: superblock first, then each mount. Read-only: superblock first (EBUSY
 * while a file is open for writing), then each mount. exFAT needs its options restated. */
static int games_mode(int readonly)
{
    struct stat root;struct statfs fs;
    if(stat(MP_GAMES_ROOT,&root)||statfs(MP_GAMES_ROOT,&fs))return errno;
    if((unsigned long)fs.f_type!=0x2011bab0UL)return ENODEV;
    const unsigned long base=MS_NOSUID|MS_NODEV|MS_NOEXEC;
    if(mount(NULL,MP_GAMES_ROOT,NULL,MS_REMOUNT|base|(readonly?MS_RDONLY:0),"uid=2000,gid=2000,umask=0007"))return errno;
    FILE *info=fopen("/proc/self/mountinfo","r");
    if(!info)return errno;
    char line[4096],path[512],options[256];unsigned major,minor;int result=0;
    while(fgets(line,sizeof line,info)){
        if(sscanf(line,"%*u %*u %u:%u %*s %511s %255s",&major,&minor,path,options)!=4)continue;
        if(makedev(major,minor)!=root.st_dev)continue;
        unsigned long flags=MS_REMOUNT|MS_BIND|base|(readonly?MS_RDONLY:0);
        if(strstr(options,"noatime"))flags|=MS_NOATIME;
        if(mount(NULL,path,NULL,flags,NULL)&&!result)result=errno;
    }
    fclose(info);
    return result;
}

int mp_library_storage(const char *operation,const char *name)
{
    int fd=storage_lock();
    if(fd<0)return errno;
    int result=0;
    if(!strcmp(operation,"mount")&&!*name)result=mount_sd2(1);
    else if(!strcmp(operation,"unmount"))result=unmount_volume(name);
    else if(!strcmp(operation,"games-writable")&&!*name)result=games_mode(0);
    else if(!strcmp(operation,"games-readonly")&&!*name)result=games_mode(1);
    /* eMMC todo 7.2: a write window may change the games card; the next library pass rescans it. */
    if(!result&&!*name&&(!strcmp(operation,"games-writable")||!strcmp(operation,"games-readonly")))
        (void)mp_library_generation_bump(MP_DATA_ROOT);
    else if(!strcmp(operation,"eject")&&!*name){
        DIR *directory=opendir(MP_SD2_ROOT);
        if(!directory)result=errno;
        else{
            struct dirent *entry;
            while((entry=readdir(directory))){
                if(!mp_library_sd2_volume(entry->d_name))continue;
                int rc=unmount_volume(entry->d_name);
                if(rc&&rc!=EINVAL){result=rc;break;}
            }
            closedir(directory);
        }
    }else result=EINVAL;
    close(fd);
    return result>0&&result<256?result:result?EIO:0;
}
