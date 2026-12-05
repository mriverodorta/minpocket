/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "include/minpocket-runtime-image.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/magic.h>
#include <linux/openat2.h>
#include <string.h>
#include <sys/stat.h>
#ifndef STATX_TYPE
#include <linux/stat.h>
#endif
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <unistd.h>

static int image_identifier(const char *text,size_t capacity,int release)
{
 if(!text)return 0;
 size_t n=strnlen(text,capacity);
 if(!n||n==capacity||text[0]=='.')return 0;
 for(size_t i=0;i<n;i++) {
  unsigned char c=(unsigned char)text[i];
  if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||
       c=='-'||c=='_'||c=='.'||(release&&c=='+')))return 0;
 }
 return 1;
}
static int image_nonzero(const unsigned char *bytes,size_t size)
{
 unsigned char value=0;
 for(size_t i=0;i<size;i++)value|=bytes[i];
 return value!=0;
}
static int image_path(const char *path,uint32_t kind)
{
 size_t n=strnlen(path,256);
 if(!n||n==256||path[0]=='/'||path[n-1]=='/')return 0;
 if(n==1&&path[0]=='.')return kind==MP_RUNTIME_IMAGE_DIRECTORY;
 size_t start=0;
 for(size_t i=0;i<=n;i++) {
  if(i==n||path[i]=='/') {
   size_t length=i-start;
   if(!length||(length==1&&path[start]=='.')||
      (length==2&&path[start]=='.'&&path[start+1]=='.'))return 0;
   start=i+1;
  }else {
   unsigned char c=(unsigned char)path[i];
   if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||
        c=='-'||c=='_'||c=='.'||c=='+'))return 0;
  }
 }
 return 1;
}
int mp_runtime_image_header_valid(const struct mp_runtime_image_header *h)
{
 if(!h)return EINVAL;
 if(memcmp(h->magic,"MPIMAGE1",8)||h->version!=1||h->reserved||
    !h->roots||h->roots>MP_RUNTIME_IMAGE_ROOTS||!h->entries||h->entries>MP_RUNTIME_IMAGE_ENTRIES||
    !image_identifier(h->app,sizeof h->app,0)||!image_identifier(h->release,sizeof h->release,1)||
    !image_nonzero(h->declaration_sha256,sizeof h->declaration_sha256))return EBADMSG;
 for(unsigned i=0;i<h->roots;i++) {
  const struct mp_runtime_image_root *m=&h->mounts[i];
  if(m->descriptor<3||m->descriptor>1023||m->reserved||!m->mount_id||!m->inode||
     m->device_major>0xfff||m->device_minor>0xfffff||
     !image_nonzero(m->verity_root,sizeof m->verity_root))return EBADMSG;
  for(unsigned j=0;j<i;j++)if(h->mounts[j].descriptor==m->descriptor)return EBADMSG;
 }
 struct mp_runtime_image_root zero_root={0};
 for(unsigned i=h->roots;i<MP_RUNTIME_IMAGE_ROOTS;i++)
  if(memcmp(&h->mounts[i],&zero_root,sizeof zero_root))return EBADMSG;
 for(unsigned i=0;i<h->entries;i++) {
  const struct mp_runtime_image_entry *e=&h->objects[i];
  if(!image_identifier(e->label,sizeof e->label,0)||e->root>=h->roots||!e->inode||
     (e->kind!=MP_RUNTIME_IMAGE_FILE&&e->kind!=MP_RUNTIME_IMAGE_DIRECTORY)||
     !image_path(e->path,e->kind)||
     (e->kind==MP_RUNTIME_IMAGE_FILE&&(!e->bytes||e->bytes>MP_RUNTIME_IMAGE_FILE_LIMIT))||
     (e->kind==MP_RUNTIME_IMAGE_DIRECTORY&&e->bytes))return EBADMSG;
  for(unsigned j=0;j<i;j++)if(!strcmp(h->objects[j].label,e->label))return EBADMSG;
 }
 struct mp_runtime_image_entry zero_entry={0};
 for(unsigned i=h->entries;i<MP_RUNTIME_IMAGE_ENTRIES;i++)
  if(memcmp(&h->objects[i],&zero_entry,sizeof zero_entry))return EBADMSG;
 return 0;
}
static int image_read_header(int fd,struct mp_runtime_image_header *h)
{
 int copy=fcntl(fd,F_DUPFD_CLOEXEC,32);
 if(copy<0)return errno;
 int error=0,seals=fcntl(copy,F_GET_SEALS);
 const int required=F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL;
 struct stat st;
 if(seals<0||(seals&required)!=required)error=EPERM;
 else if(fstat(copy,&st))error=errno;
 else if(!S_ISREG(st.st_mode)||st.st_uid!=0)error=EPERM;
 else if(st.st_size!=(off_t)sizeof *h)error=EBADMSG;
 else {
  ssize_t count=pread(copy,h,sizeof *h,0);
  if(count<0)error=errno;
  else if(count!=(ssize_t)sizeof *h)error=EBADMSG;
  else error=mp_runtime_image_header_valid(h);
 }
 close(copy);
 return error;
}
static int image_stat(int fd,struct statx *st)
{
 const unsigned mask=STATX_TYPE|STATX_INO|STATX_SIZE|STATX_MNT_ID;
#ifdef SYS_statx
 if(syscall(SYS_statx,fd,"",AT_EMPTY_PATH|AT_STATX_SYNC_AS_STAT,mask,st))
  return errno==ENOSYS||errno==EINVAL?ENOTSUP:errno;
 return (st->stx_mask&mask)==mask?0:ENOTSUP;
#else
 (void)fd;(void)st;(void)mask;
 return ENOTSUP;
#endif
}
static int image_root(int fd,const struct mp_runtime_image_root *m)
{
 int flags=fcntl(fd,F_GETFL);
 if(flags<0)return errno;
 if((flags&O_ACCMODE)!=O_RDONLY||(flags&O_PATH))return EPERM;
 struct statx st;
 int error=image_stat(fd,&st);
 if(error)return error;
 if(!S_ISDIR(st.stx_mode))return ENOTDIR;
 struct statfs fs;
 struct statvfs vfs;
 if(fstatfs(fd,&fs)||fstatvfs(fd,&vfs))return errno;
 if((unsigned long)fs.f_type!=SQUASHFS_MAGIC)return ENOTSUP;
 if(!(vfs.f_flag&ST_RDONLY))return EPERM;
 if(st.stx_mnt_id!=m->mount_id||st.stx_ino!=m->inode||
    st.stx_dev_major!=m->device_major||st.stx_dev_minor!=m->device_minor)return ESTALE;
 return 0;
}
int mp_runtime_image_inspect(int fd,struct mp_runtime_image_header *out)
{
 if(!out)return EINVAL;
 memset(out,0,sizeof *out);
 struct mp_runtime_image_header h;
 int error=image_read_header(fd,&h);
 if(error)return error;
 for(unsigned i=0;i<h.roots;i++) {
  int root=fcntl((int)h.mounts[i].descriptor,F_DUPFD_CLOEXEC,32);
  if(root<0)return errno;
  error=image_root(root,&h.mounts[i]);
  close(root);
  if(error)return error;
 }
 *out=h;
 return 0;
}
int mp_runtime_image_open(int metadata,const char *app,const char *release,const char *label,
                         struct mp_runtime_image_object *out)
{
 if(!out){errno=EINVAL;return -1;}
 *out=(struct mp_runtime_image_object){.fd=-1};
 if(!image_identifier(app,40,0)||!image_identifier(release,64,1)||!image_identifier(label,64,0)) {
  errno=EINVAL;return -1;
 }
 struct mp_runtime_image_header h;
 int error=image_read_header(metadata,&h);
 if(error){errno=error;return -1;}
 if(strcmp(h.app,app)||strcmp(h.release,release)){errno=ESTALE;return -1;}
 const struct mp_runtime_image_entry *entry=NULL;
 for(unsigned i=0;i<h.entries;i++)if(!strcmp(h.objects[i].label,label)){entry=&h.objects[i];break;}
 if(!entry){errno=ENOENT;return -1;}
 const struct mp_runtime_image_root *mount=&h.mounts[entry->root];
 int root=fcntl((int)mount->descriptor,F_DUPFD_CLOEXEC,32);
 if(root<0)return -1;
 error=image_root(root,mount);
 if(error){close(root);errno=error;return -1;}
 struct open_how how={0};
 how.flags=O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK;
 if(entry->kind==MP_RUNTIME_IMAGE_DIRECTORY)how.flags|=O_DIRECTORY;
 how.resolve=RESOLVE_BENEATH|RESOLVE_NO_SYMLINKS|RESOLVE_NO_MAGICLINKS|RESOLVE_NO_XDEV;
 int file=-1;
#ifdef SYS_openat2
 file=(int)syscall(SYS_openat2,root,entry->path,&how,sizeof how);
 error=file<0?(errno==ENOSYS||errno==EINVAL?ENOTSUP:errno):0;
#else
 error=ENOTSUP;
#endif
 close(root);
 if(error){errno=error;return -1;}
 struct statx st;
 error=image_stat(file,&st);
 if(!error&&(st.stx_mnt_id!=mount->mount_id||st.stx_dev_major!=mount->device_major||
             st.stx_dev_minor!=mount->device_minor||st.stx_ino!=entry->inode))error=ESTALE;
 if(!error&&((entry->kind==MP_RUNTIME_IMAGE_FILE&&(!S_ISREG(st.stx_mode)||st.stx_size!=entry->bytes))||
             (entry->kind==MP_RUNTIME_IMAGE_DIRECTORY&&!S_ISDIR(st.stx_mode))))error=ESTALE;
 int result=-1;
 if(!error){result=fcntl(file,F_DUPFD_CLOEXEC,32);if(result<0)error=errno;}
 close(file);
 if(error){errno=error;return -1;}
 out->fd=result;out->kind=entry->kind;out->bytes=entry->bytes;
 return 0;
}
