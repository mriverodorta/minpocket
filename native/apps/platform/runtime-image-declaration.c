/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "runtime-image-declaration.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/openat2.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

static json_object *member(json_object *o,const char *name,enum json_type type)
{
 json_object *v=NULL;
 return json_object_object_get_ex(o,name,&v)&&v&&json_object_is_type(v,type)?v:NULL;
}
static const char *text(json_object *o,const char *name)
{
 json_object *v=member(o,name,json_type_string);if(!v)return NULL;
 const char *s=json_object_get_string(v);
 return (size_t)json_object_get_string_len(v)==strlen(s)?s:NULL;
}
static int identifier(const char *s)
{
 if(!s)return 0;
 size_t n=strnlen(s,64);
 if(!n||n==64||s[0]=='.')return 0;
 return strspn(s,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.")==n;
}
static int physical_path(const char *s,int directory)
{
 if(!s)return 0;
 size_t n=strnlen(s,256);
 if(!n||n==256||s[0]=='/'||s[n-1]=='/')return 0;
 if(!strcmp(s,"."))return directory;
 const char *part=s;
 for(size_t i=0;i<=n;i++) {
  if(i==n||s[i]=='/') {
   size_t count=(size_t)(s+i-part);
   if(!count||(count==1&&part[0]=='.')||(count==2&&part[0]=='.'&&part[1]=='.'))return 0;
   part=s+i+1;
  }else if(!strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.+",s[i]))return 0;
 }
 return 1;
}
static int digest(const char *s)
{return s&&strlen(s)==64&&strspn(s,"0123456789abcdef")==64;}
static int size_field(json_object *o,const char *name,uint64_t *out)
{
 json_object *v=member(o,name,json_type_int);if(!v)return -1;
 int64_t n=json_object_get_int64(v);if(n<0)return -1;*out=(uint64_t)n;return 0;
}
static uint64_t tree_bytes(uint64_t data)
{
 uint64_t blocks=data/4096,total=0;
 while(blocks>1){blocks=(blocks+127)/128;total+=blocks;}
 return total*4096;
}
static int parse_profile(json_object *value,struct mp_image_profile *out)
{
 if(!value||!json_object_is_type(value,json_type_object)||json_object_object_length(value)!=1)return -1;
 json_object *images=member(value,"images",json_type_array);if(!images)return -1;
 size_t count=json_object_array_length(images);if(!count||count>MP_RUNTIME_IMAGE_ROOTS)return -1;
 struct mp_image_profile p={0};uint64_t total=0;
 for(size_t i=0;i<count;i++) {
  json_object *im=json_object_array_get_idx(images,i);
  if(!im||!json_object_is_type(im,json_type_object)||json_object_object_length(im)!=7)return -1;
  struct mp_image_declared_root *r=&p.mounts[p.roots++];
  r->data=text(im,"data");r->tree=text(im,"tree");r->root_hash=text(im,"root");r->salt=text(im,"salt");
  if(!physical_path(r->data,0)||!physical_path(r->tree,0)||!strcmp(r->data,r->tree)||
     !digest(r->root_hash)||!digest(r->salt)||size_field(im,"data_bytes",&r->data_bytes)||
     size_field(im,"tree_bytes",&r->tree_bytes)||r->data_bytes<8192||
     r->data_bytes>MP_IMAGE_BYTES_LIMIT||r->data_bytes%4096||r->tree_bytes!=tree_bytes(r->data_bytes))return -1;
  total+=r->data_bytes+r->tree_bytes;if(total>MP_IMAGE_TOTAL_LIMIT)return -1;
  for(unsigned j=0;j<i;j++) {
   const struct mp_image_declared_root *other=&p.mounts[j];
   if(!strcmp(other->data,r->data)||!strcmp(other->tree,r->data)||
      !strcmp(other->data,r->tree)||!strcmp(other->tree,r->tree))return -1;
  }
  json_object *objects=member(im,"objects",json_type_array);if(!objects)return -1;
  size_t n=json_object_array_length(objects);
  if(!n||n>MP_RUNTIME_IMAGE_ENTRIES-p.objects)return -1;
  for(size_t j=0;j<n;j++) {
   json_object *object=json_object_array_get_idx(objects,j);
   if(!object||!json_object_is_type(object,json_type_object)||json_object_object_length(object)!=4)return -1;
   struct mp_image_declared_object *e=&p.entries[p.objects++];
   e->label=text(object,"label");e->path=text(object,"path");const char *kind=text(object,"kind");
   if(!kind)return -1;
   if(!strcmp(kind,"file"))e->kind=MP_RUNTIME_IMAGE_FILE;
   else if(!strcmp(kind,"directory"))e->kind=MP_RUNTIME_IMAGE_DIRECTORY;
   else return -1;
   e->root=(uint32_t)i;
   if(!identifier(e->label)||!physical_path(e->path,e->kind==MP_RUNTIME_IMAGE_DIRECTORY)||
      size_field(object,"bytes",&e->bytes)||
      (e->kind==MP_RUNTIME_IMAGE_FILE&&(!e->bytes||e->bytes>MP_RUNTIME_IMAGE_FILE_LIMIT))||
      (e->kind==MP_RUNTIME_IMAGE_DIRECTORY&&e->bytes))return -1;
   for(unsigned k=0;k<p.objects-1;k++)if(!strcmp(p.entries[k].label,e->label))return -1;
  }
 }
 *out=p;return 0;
}
int mp_image_metadata(json_object *manifest,const char *requested,struct mp_image_profile *out)
{
 if(out)memset(out,0,sizeof *out);
 if(!manifest||!json_object_is_type(manifest,json_type_object)||(requested&&(!identifier(requested)||!out)))goto invalid;
 json_object *declaration=NULL;
 if(!json_object_object_get_ex(manifest,"runtime_images",&declaration)) {
  if(requested){errno=ENOENT;return -1;}return 0;
 }
 if(!declaration||!json_object_is_type(declaration,json_type_object)||json_object_object_length(declaration)!=2)goto invalid;
 json_object *format=member(declaration,"format",json_type_int),*profiles=member(declaration,"profiles",json_type_object);
 if(!format||json_object_get_int64(format)!=1||!profiles||json_object_object_length(profiles)<1||
    (unsigned)json_object_object_length(profiles)>MP_IMAGE_PROFILES)goto invalid;
 int found=0;struct mp_image_profile result={0};
 json_object_object_foreach(profiles,key,value) {
  struct mp_image_profile current;
  if(!identifier(key)||parse_profile(value,&current))goto invalid;
  if(requested&&!strcmp(requested,key)){result=current;found=1;}
 }
 if(requested&&!found){errno=ENOENT;return -1;}
 if(out)*out=result;
 return 0;
invalid:
 if(out)memset(out,0,sizeof *out);
 errno=EINVAL;return -1;
}
static int trusted(int fd,int directory,uint64_t bytes)
{
 struct stat st;if(fstat(fd,&st))return -1;
 if(st.st_uid||(st.st_mode&0022)||(directory?!S_ISDIR(st.st_mode):
     !S_ISREG(st.st_mode)||st.st_nlink!=1||st.st_size<0||(uint64_t)st.st_size!=bytes)) {
  errno=EACCES;return -1;
 }
 return 0;
}
static int backing_at(int root,const char *relative,uint64_t bytes)
{
 if(!physical_path(relative,0)){errno=EINVAL;return -1;}
 if(trusted(root,1,0))return -1;
 int dir=fcntl(root,F_DUPFD_CLOEXEC,32);if(dir<0)return -1;
 char path[256];strcpy(path,relative);char *cursor=path;
 for(;;) {
  char *slash=strchr(cursor,'/');if(slash)*slash=0;
  struct open_how how={.flags=O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK,
   .resolve=RESOLVE_BENEATH|RESOLVE_NO_SYMLINKS|RESOLVE_NO_MAGICLINKS|RESOLVE_NO_XDEV};
  if(slash)how.flags|=O_DIRECTORY;
  int next=-1;
#ifdef SYS_openat2
  next=(int)syscall(SYS_openat2,dir,cursor,&how,sizeof how);
#else
  errno=ENOSYS;
#endif
  int error=errno;close(dir);
  if(next<0){errno=error==ENOSYS||error==EINVAL?ENOTSUP:error;return -1;}
  if(trusted(next,slash!=NULL,bytes)){error=errno;close(next);errno=error;return -1;}
  if(!slash)return next;
  dir=next;cursor=slash+1;
 }
}
int mp_image_open_backings(int root,const struct mp_image_profile *p,
 int data[MP_RUNTIME_IMAGE_ROOTS],int tree[MP_RUNTIME_IMAGE_ROOTS])
{
 if(!data||!tree||data==tree){errno=EINVAL;return -1;}
 for(unsigned i=0;i<MP_RUNTIME_IMAGE_ROOTS;i++)data[i]=tree[i]=-1;
 if(!p||!p->roots||p->roots>MP_RUNTIME_IMAGE_ROOTS){errno=EINVAL;return -1;}
 int error=0;
 for(unsigned i=0;i<p->roots;i++) {
  const struct mp_image_declared_root *r=&p->mounts[i];
  if(r->data_bytes<8192||r->data_bytes>MP_IMAGE_BYTES_LIMIT||r->data_bytes%4096||
     r->tree_bytes!=tree_bytes(r->data_bytes)){error=EINVAL;break;}
  data[i]=backing_at(root,r->data,r->data_bytes);if(data[i]<0){error=errno;break;}
  tree[i]=backing_at(root,r->tree,r->tree_bytes);if(tree[i]<0){error=errno;break;}
  struct stat a,b;
  if(fstat(data[i],&a)||fstat(tree[i],&b)){error=errno;break;}
  if(a.st_dev==b.st_dev&&a.st_ino==b.st_ino){error=EINVAL;break;}
 }
 if(!error)return 0;
 for(unsigned i=0;i<MP_RUNTIME_IMAGE_ROOTS;i++) {
  if(data[i]>=0)close(data[i]);
  if(tree[i]>=0)close(tree[i]);
  data[i]=tree[i]=-1;
 }
 errno=error;return -1;
}
int mp_image_validate_files(int root,json_object *manifest)
{
 if(mp_image_metadata(manifest,NULL,NULL))return -1;
 json_object *declaration=NULL;
 if(!json_object_object_get_ex(manifest,"runtime_images",&declaration))return 0;
 json_object *profiles=member(declaration,"profiles",json_type_object);
 json_object_object_foreach(profiles,key,value) {
  (void)value;struct mp_image_profile p;
  int data[MP_RUNTIME_IMAGE_ROOTS],tree[MP_RUNTIME_IMAGE_ROOTS];
  if(mp_image_metadata(manifest,key,&p)||mp_image_open_backings(root,&p,data,tree))return -1;
  for(unsigned i=0;i<p.roots;i++){close(data[i]);close(tree[i]);}
 }
 return 0;
}
