/* SPDX-License-Identifier: GPL-2.0-only
 * Actual SDK code and Linux FDs/statx/openat2. Only FS type/readonly are mocked;
 * this is a capability-contract test, not native verity authentication proof. */
#define _GNU_SOURCE
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/magic.h>
#include <linux/openat2.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#ifndef STATX_TYPE
#include <linux/stat.h>
#endif
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <unistd.h>
#include "../include/minpocket-startup-cache.h"
#include "../../crc32.h"
static int mock_squashfs=1,mock_readonly=1,unsupported_open,unsupported_stat;
static int fixture_statx(int fd,const char *path,int flags,unsigned mask,struct statx *st)
{
 return (int)syscall(SYS_statx,fd,path,flags,mask,st);
}
static int test_fstatfs(int fd,struct statfs *st)
{
 int result=fstatfs(fd,st);
 if(!result&&mock_squashfs)st->f_type=SQUASHFS_MAGIC;
 return result;
}
static int test_fstatvfs(int fd,struct statvfs *st)
{
 int result=fstatvfs(fd,st);
 if(!result){if(mock_readonly)st->f_flag|=ST_RDONLY;else st->f_flag&=~ST_RDONLY;}
 return result;
}
static long test_syscall(long number,...)
{
 va_list args;va_start(args,number);
 int fd=va_arg(args,int);const char *path=va_arg(args,const char *);
 if(number==SYS_statx) {
  int flags=va_arg(args,int);unsigned mask=va_arg(args,unsigned);
  struct statx *st=va_arg(args,struct statx *);va_end(args);
  if(unsupported_stat){errno=ENOSYS;return -1;}
  return syscall(number,fd,path,flags,mask,st);
 }
 assert(number==SYS_openat2);
 const struct open_how *how=va_arg(args,const struct open_how *);
 size_t size=va_arg(args,size_t);va_end(args);
 assert(how->resolve==(RESOLVE_BENEATH|RESOLVE_NO_SYMLINKS|RESOLVE_NO_MAGICLINKS|RESOLVE_NO_XDEV));
 if(unsupported_open){errno=ENOSYS;return -1;}
 return syscall(number,fd,path,how,size);
}
#define fstatfs test_fstatfs
#define fstatvfs test_fstatvfs
#define syscall test_syscall
#include "../runtime-image.c"
#undef fstatfs
#undef fstatvfs
#undef syscall

static const char payload[]="verified-engine\n";
static const char app[]="org.minpocket.test";
static unsigned opened;
static int count_fds(void)
{
 DIR *d=opendir("/proc/self/fd");assert(d);int count=0;struct dirent *e;
 while((e=readdir(d)))if(strcmp(e->d_name,".")&&strcmp(e->d_name,".."))count++;
 assert(!closedir(d));return count;
}
static int metadata(const void *bytes,size_t size,int sealed,int uid)
{
 int fd=memfd_create("runtime-image-test",MFD_CLOEXEC|MFD_ALLOW_SEALING);assert(fd>=0);
 assert(write(fd,bytes,size)==(ssize_t)size);
 if(uid>=0)assert(!fchown(fd,(uid_t)uid,(gid_t)uid));
 if(sealed)assert(!fcntl(fd,F_ADD_SEALS,F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL));
 return fd;
}
static void error_case(int meta,const char *expected_app,const char *release,const char *label,int error)
{
 int before=count_fds();
 struct mp_runtime_image_object object={.fd=999,.kind=999,.bytes=999};errno=0;
 assert(mp_runtime_image_open(meta,expected_app,release,label,&object)==-1);
 assert(errno==error&&object.fd==-1&&!object.kind&&!object.bytes);
 assert(count_fds()==before);opened++;
}
static void header_bad(struct mp_runtime_image_header h)
{
 assert(mp_runtime_image_header_valid(&h)==EBADMSG);
 int fd=metadata(&h,sizeof h,1,-1);
 error_case(fd,app,"1.0","engine",EBADMSG);
 struct mp_runtime_image_header result;memset(&result,0xa5,sizeof result);
 assert(mp_runtime_image_inspect(fd,&result)==EBADMSG);
 struct mp_runtime_image_header zero={0};assert(!memcmp(&result,&zero,sizeof zero));close(fd);
}
static void write_file(const char *path)
{
 int fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);assert(fd>=0);
 assert(write(fd,payload,sizeof payload-1)==(ssize_t)sizeof payload-1);assert(!close(fd));
}
int main(void)
{
 assert(geteuid()==0);
 int original_fds=count_fds();char base[]="/tmp/mp-sdk-image-XXXXXX";assert(mkdtemp(base));
 char image[256],code[256],engine[256],outside[256],outside_file[256],old_engine[256];
 assert(snprintf(image,sizeof image,"%s/image",base)<(int)sizeof image);
 assert(snprintf(code,sizeof code,"%s/image/code",base)<(int)sizeof code);
 assert(snprintf(engine,sizeof engine,"%s/image/code/engine",base)<(int)sizeof engine);
 assert(snprintf(old_engine,sizeof old_engine,"%s/image/code/old-engine",base)<(int)sizeof old_engine);
 assert(snprintf(outside,sizeof outside,"%s/outside",base)<(int)sizeof outside);
 assert(snprintf(outside_file,sizeof outside_file,"%s/outside/engine",base)<(int)sizeof outside_file);
 assert(!mkdir(image,0700)&&!mkdir(code,0700)&&!mkdir(outside,0700));write_file(engine);write_file(outside_file);
 int original=open(image,O_RDONLY|O_DIRECTORY|O_CLOEXEC);assert(original>=0);
 int root=fcntl(original,F_DUPFD_CLOEXEC,64);assert(root>=64);
 struct statx st;unsigned mask=STATX_TYPE|STATX_INO|STATX_SIZE|STATX_MNT_ID;
 assert(!fixture_statx(root,"",AT_EMPTY_PATH,mask,&st)&&(st.stx_mask&mask)==mask);
 struct mp_runtime_image_header h={0};memcpy(h.magic,"MPIMAGE1",8);h.version=1;h.roots=1;h.entries=2;
 snprintf(h.app,sizeof h.app,"%s",app);snprintf(h.release,sizeof h.release,"1.0");h.declaration_sha256[0]=1;
 h.mounts[0]=(struct mp_runtime_image_root){.descriptor=(uint32_t)root,.mount_id=st.stx_mnt_id,.inode=st.stx_ino,
   .device_major=st.stx_dev_major,.device_minor=st.stx_dev_minor};h.mounts[0].verity_root[0]=2;
 assert(!fixture_statx(root,"code/engine",0,mask,&st));
 h.objects[0]=(struct mp_runtime_image_entry){.label="engine",.path="code/engine",.bytes=sizeof payload-1,
   .inode=st.stx_ino,.kind=MP_RUNTIME_IMAGE_FILE};
 assert(!fixture_statx(root,"code",0,mask,&st));
 h.objects[1]=(struct mp_runtime_image_entry){.label="libraries",.path="code",.inode=st.stx_ino,.kind=MP_RUNTIME_IMAGE_DIRECTORY};
 assert(!mp_runtime_image_header_valid(&h));
 int fd=metadata(&h,sizeof h,1,-1);struct mp_runtime_image_header inspected;
 assert(!mp_runtime_image_inspect(fd,&inspected)&&!memcmp(&h,&inspected,sizeof h));
 struct mp_runtime_image_object object;
 int before=count_fds();
 assert(!mp_runtime_image_open(fd,app,"1.0","engine",&object));
 assert(object.fd>=32&&object.kind==MP_RUNTIME_IMAGE_FILE&&object.bytes==sizeof payload-1);
 assert(fcntl(object.fd,F_GETFD)&FD_CLOEXEC);assert((fcntl(object.fd,F_GETFL)&O_ACCMODE)==O_RDONLY);
 char bytes[sizeof payload]={0};assert(pread(object.fd,bytes,sizeof payload-1,0)==(ssize_t)sizeof payload-1&&!memcmp(bytes,payload,sizeof payload-1));
 close(object.fd);assert(count_fds()==before);
 assert(!mp_runtime_image_open(fd,app,"1.0","libraries",&object)&&object.kind==MP_RUNTIME_IMAGE_DIRECTORY&&!object.bytes);close(object.fd);
 error_case(fd,"other","1.0","engine",ESTALE);error_case(fd,app,"2.0","engine",ESTALE);
 error_case(fd,app,"1.0","missing",ENOENT);error_case(fd,app,"1.0","../engine",EINVAL);
 error_case(-1,app,"1.0","engine",EBADF);
 unsupported_open=1;error_case(fd,app,"1.0","engine",ENOTSUP);unsupported_open=0;
 unsupported_stat=1;error_case(fd,app,"1.0","engine",ENOTSUP);unsupported_stat=0;
 mock_squashfs=0;error_case(fd,app,"1.0","engine",ENOTSUP);mock_squashfs=1;
 mock_readonly=0;error_case(fd,app,"1.0","engine",EPERM);mock_readonly=1;
 struct mp_runtime_image_header bad=h;
 bad.reserved=1;header_bad(bad);bad=h;bad.roots=MP_RUNTIME_IMAGE_ROOTS+1;header_bad(bad);
 bad=h;bad.objects[1]=bad.objects[0];header_bad(bad);
 bad=h;snprintf(bad.objects[0].path,sizeof bad.objects[0].path,"../outside/engine");header_bad(bad);
 bad=h;snprintf(bad.objects[0].path,sizeof bad.objects[0].path,"code//engine");header_bad(bad);
 bad=h;memset(bad.app,'a',sizeof bad.app);header_bad(bad);
 bad=h;bad.mounts[1].descriptor=8;header_bad(bad);
 bad=h;bad.objects[2].kind=1;header_bad(bad);
 bad=h;bad.objects[1].bytes=1;header_bad(bad);
 bad=h;memset(bad.mounts[0].verity_root,0,32);header_bad(bad);
 bad=h;bad.mounts[0].reserved=1;header_bad(bad);
 int other=metadata(&h,sizeof h,0,-1);error_case(other,app,"1.0","engine",EPERM);close(other);
 other=metadata(&h,sizeof h,1,2000);error_case(other,app,"1.0","engine",EPERM);close(other);
 other=metadata(&h,sizeof h-1,1,-1);error_case(other,app,"1.0","engine",EBADMSG);close(other);
 bad=h;bad.mounts[0].inode++;other=metadata(&bad,sizeof bad,1,-1);error_case(other,app,"1.0","engine",ESTALE);close(other);
 bad=h;bad.objects[0].inode++;other=metadata(&bad,sizeof bad,1,-1);error_case(other,app,"1.0","engine",ESTALE);close(other);
 bad=h;bad.objects[0].bytes++;other=metadata(&bad,sizeof bad,1,-1);error_case(other,app,"1.0","engine",ESTALE);close(other);
 int replacement=open(outside,O_RDONLY|O_DIRECTORY|O_CLOEXEC);assert(replacement>=0&&dup2(replacement,root)==root);
 error_case(fd,app,"1.0","engine",ESTALE);assert(dup2(original,root)==root);close(replacement);
 assert(!rename(engine,old_engine));write_file(engine);error_case(fd,app,"1.0","engine",ESTALE);
 assert(!unlink(engine)&&!rename(old_engine,engine));
 assert(!symlinkat("../outside",root,"jump"));
 bad=h;snprintf(bad.objects[0].path,sizeof bad.objects[0].path,"jump/engine");
 assert(!fixture_statx(root,"jump/engine",0,mask,&st));bad.objects[0].inode=st.stx_ino;
 other=metadata(&bad,sizeof bad,1,-1);error_case(other,app,"1.0","engine",ELOOP);close(other);
 assert(!unlinkat(root,"jump",0));
 /* Existing capsule APIs remain sealed-memory only and reject image metadata
  * and ordinary readonly image file descriptors. */
 struct mp_startup_header old={0},legacy_result;memcpy(old.magic,"MPSTRT1",8);old.version=1;old.count=1;
 snprintf(old.app,sizeof old.app,"%s",app);snprintf(old.release,sizeof old.release,"1.0");
 snprintf(old.files[0].name,sizeof old.files[0].name,"frontend");old.files[0].raw_bytes=sizeof payload-1;
 old.files[0].offset=sizeof old;old.files[0].blocks=1;old.files[0].packed_bytes=sizeof payload-1+16;
 old.bytes=sizeof old+old.files[0].packed_bytes;old.crc=mp_crc32_ieee(&old,sizeof old);
 assert(!mp_startup_header_valid(&old));int legacy=metadata(&old,sizeof old,1,-1);
 assert(!mp_startup_cache_inspect(legacy,&legacy_result));assert(mp_startup_cache_inspect(fd,&legacy_result));
 error_case(legacy,app,"1.0","engine",EBADMSG);
 int plain=open(engine,O_RDONLY|O_CLOEXEC);assert(plain>=0);
 assert(fcntl(8,F_GETFD)==-1&&errno==EBADF&&fcntl(9,F_GETFD)==-1&&errno==EBADF);
 assert(dup2(legacy,8)==8&&dup2(plain,9)==9);assert(!setenv("MP_APP_STARTUP_FD","8",1)&&!setenv("MP_APP_ID",app,1)&&!setenv("MP_APP_VERSION","1.0",1));
 errno=0;assert(mp_startup_cache_open("frontend")==-1&&errno==EBADMSG);
 close(8);close(9);close(plain);close(legacy);unsetenv("MP_APP_STARTUP_FD");unsetenv("MP_APP_ID");unsetenv("MP_APP_VERSION");
 assert(fcntl(fd,F_GETFD)>=0&&fcntl(root,F_GETFD)>=0);close(fd);close(root);close(original);
 assert(!unlink(engine)&&!unlink(outside_file)&&!rmdir(code)&&!rmdir(image)&&!rmdir(outside)&&!rmdir(base));
 assert(count_fds()==original_fds);
 printf("PASS actual SDK runtime-image contract: typed file/directory, immutable metadata, identities, secure paths, unsupported-kernel rejection, legacy sealed API and%uerror/FD controls. FS type/readonly mocks only; native verity proof remains separate.\n",opened);
 return 0;
}
