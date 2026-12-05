/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "../session/checkpoint-store.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdlib.h>
int main(void){
 char base[]="/tmp/mp-checkpoint-XXXXXX";assert(mkdtemp(base));char dir[256];snprintf(dir,sizeof dir,"%s/resume",base);
 struct mp_boot_checkpoint a={0},b={0};strcpy(a.app,"org.example.game");strcpy(a.version,"1.2.3");strcpy(a.content,"Roms/GB/Fixture.gb");strcpy(a.token,"0123456789abcdef0123456789abcdef");
 assert(mp_checkpoint_claim(dir,&b)==ENOENT);assert(!mp_checkpoint_store(dir,&a));assert(!mp_checkpoint_peek(dir,&b));assert(!memcmp(&a,&b,sizeof a));assert(!mp_checkpoint_claim(dir,&b));assert(mp_checkpoint_claim(dir,&b)==ENOENT);
 assert(!mp_checkpoint_store(dir,&a));struct mp_boot_checkpoint bad=a;strcpy(bad.token,"../bad");assert(mp_checkpoint_store(dir,&bad)==EINVAL);assert(!mp_checkpoint_peek(dir,&b)&&!memcmp(&a,&b,sizeof a));
 char path[320];snprintf(path,sizeof path,"%s/armed",dir);int fd=open(path,O_WRONLY|O_TRUNC);assert(fd>=0&&write(fd,"bad",3)==3);close(fd);assert(mp_checkpoint_claim(dir,&b)==EBADMSG);assert(mp_checkpoint_claim(dir,&b)==ENOENT);
 assert(!mp_checkpoint_store(dir,&a));fd=open(path,O_RDWR);assert(fd>=0);unsigned char x;assert(pread(fd,&x,1,30)==1);x^=1;assert(pwrite(fd,&x,1,30)==1);close(fd);assert(mp_checkpoint_claim(dir,&b)==EBADMSG);
 assert(!mp_checkpoint_store(dir,&a));assert(!mp_checkpoint_clear(dir));assert(!symlink("/etc/passwd",path));assert(mp_checkpoint_peek(dir,&b)==ELOOP);assert(!mp_checkpoint_clear(dir));
 assert(!mp_checkpoint_store(dir,&a));assert(!chmod(dir,0500));if(geteuid()!=0){assert(mp_checkpoint_store(dir,&a)==EACCES);assert(!mp_checkpoint_peek(dir,&b)&&!memcmp(&a,&b,sizeof a));}assert(!chmod(dir,0700));assert(!mp_checkpoint_clear(dir));
 char link[256];snprintf(link,sizeof link,"%s/link",base);assert(!symlink(dir,link));assert(mp_checkpoint_store(link,&a)==ELOOP);unlink(link);
 snprintf(path,sizeof path,"%s/attempt",dir);unlink(path);rmdir(dir);rmdir(base);puts("Checkpoint store: atomic commit, exact claim, corruption, failed replacement, symlinks and unchanged prior commit passed.");return 0;
}
