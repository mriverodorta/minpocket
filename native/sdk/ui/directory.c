/* SPDX-License-Identifier: GPL-2.0-only */
#define _DARWIN_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#include "directory.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

enum { MAX_ENTRIES=65536 };

static int compare_entries(const void *a,const void *b)
{
    const struct mp_dir_entry *first=a,*second=b;
    if(first->kind!=second->kind)
        return (int)first->kind-(int)second->kind;
    int order=strcasecmp(first->name,second->name);
    return order?order:strcmp(first->name,second->name);
}

static int scan(struct mp_directory *directory,int fd)
{
    int snapshot=openat(fd,".",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if(snapshot<0)return -1;
    DIR *stream=fdopendir(snapshot);
    if(!stream){int error=errno;close(snapshot);errno=error;return -1;}
    struct mp_dir_entry *entries=NULL;
    size_t count=0,capacity=0;
    int error=0,limited=0;
    for(;;){
        errno=0;
        struct dirent *item=readdir(stream);
        if(!item){error=errno;break;}
        if(!strcmp(item->d_name,".")||!strcmp(item->d_name,".."))continue;
        if(count==MAX_ENTRIES){limited=1;break;}
        if(strlen(item->d_name)>=sizeof entries[0].name)continue;
        struct stat status;
        if(fstatat(fd,item->d_name,&status,AT_SYMLINK_NOFOLLOW))continue;
        if(count==capacity){
            size_t next=capacity?capacity*2:64;
            struct mp_dir_entry *larger=realloc(entries,next*sizeof *entries);
            if(!larger){error=errno;break;}
            entries=larger;
            capacity=next;
        }
        struct mp_dir_entry *entry=&entries[count++];
        snprintf(entry->name,sizeof entry->name,"%s",item->d_name);
        entry->kind=S_ISDIR(status.st_mode)?MP_DIR_FOLDER:S_ISREG(status.st_mode)?MP_DIR_FILE:MP_DIR_OTHER;
        entry->marked=0;
        entry->size=status.st_size>0?(uint64_t)status.st_size:0;
    }
    closedir(stream);
    if(error){free(entries);errno=error;return -1;}
    if(count>1)qsort(entries,count,sizeof *entries,compare_entries);
    free(directory->entries);
    directory->entries=entries;
    directory->count=count;
    directory->cursor=0;
    directory->limited=(unsigned)limited;
    return 0;
}

void mp_ui_directory_close(struct mp_directory *directory)
{
    while(directory->depth)close(directory->descriptors[--directory->depth]);
    free(directory->entries);
    *directory=(struct mp_directory){0};
}

int mp_ui_directory_open(struct mp_directory *directory,const char *root,unsigned volume)
{
    if(!root){errno=ENOENT;return -1;}
    int fd=open(root,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    if(fd<0)return -1;
    if(scan(directory,fd)){int error=errno;close(fd);errno=error;return -1;}
    while(directory->depth)close(directory->descriptors[--directory->depth]);
    directory->descriptors[directory->depth++]=fd;
    directory->volume=volume;
    return 0;
}

int mp_ui_directory_fd(const struct mp_directory *directory)
{
    return directory->depth?directory->descriptors[directory->depth-1]:-1;
}

void mp_ui_directory_select(struct mp_directory *directory,size_t index)
{
    directory->cursor=!directory->count?0:index<directory->count?index:directory->count-1;
}

int mp_ui_directory_refresh(struct mp_directory *directory)
{
    size_t previous=directory->cursor;
    if(scan(directory,mp_ui_directory_fd(directory)))return -1;
    mp_ui_directory_select(directory,previous);
    return 0;
}

int mp_ui_directory_writable(const struct mp_directory *directory)
{
    /* The second card's parent is a system-owned container for its volumes. */
    int fd=mp_ui_directory_fd(directory);
    struct statvfs fs;
    return fd>=0&&(!directory->volume||directory->depth>1)&&
           !fstatvfs(fd,&fs)&&!(fs.f_flag&ST_RDONLY)&&!faccessat(fd,".",W_OK|X_OK,0);
}

int mp_ui_directory_enter(struct mp_directory *directory)
{
    if(!directory->depth||directory->cursor>=directory->count||
       directory->entries[directory->cursor].kind!=MP_DIR_FOLDER){errno=ENOTDIR;return -1;}
    if(directory->depth==MP_DIR_MAX_DEPTH){errno=ENAMETOOLONG;return -1;}
    char *name=directory->names[directory->depth];
    strcpy(name,directory->entries[directory->cursor].name);
    int fd=openat(mp_ui_directory_fd(directory),name,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    if(fd<0)return -1;
    if(scan(directory,fd)){int error=errno;close(fd);errno=error;return -1;}
    directory->descriptors[directory->depth++]=fd;
    return 0;
}

int mp_ui_directory_parent(struct mp_directory *directory)
{
    if(directory->depth<2){errno=ENOENT;return -1;}
    if(scan(directory,directory->descriptors[directory->depth-2]))return -1;
    close(directory->descriptors[--directory->depth]);
    const char *name=directory->names[directory->depth];
    for(size_t i=0;i<directory->count;i++)
        if(!strcmp(directory->entries[i].name,name)){directory->cursor=i;break;}
    return 0;
}
