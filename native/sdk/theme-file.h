/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_THEME_FILE_H
#define MINPOCKET_THEME_FILE_H
#include <sys/stat.h>
#ifdef __linux__
#include <sys/vfs.h>
#endif
/* exFAT/FAT mount masks synthesize group-write permission on every Data file.
 * These files contain only independently validated theme data, never code.
 * Ordinary POSIX files still require non-writable group/other permissions. */
static inline int mp_theme_file_safe(int fd,const struct stat *st){
 if(!S_ISREG(st->st_mode)||(st->st_mode&0002))return 0;
 if(!(st->st_mode&0020))return 1;
#ifdef __linux__
 struct statfs fs;if((st->st_uid==0||st->st_uid==2000)&&!fstatfs(fd,&fs)&&((unsigned long)fs.f_type==0x2011bab0ul||(unsigned long)fs.f_type==0x4d44ul))return 1;
#else
 (void)fd;
#endif
 return 0;
}
#endif
