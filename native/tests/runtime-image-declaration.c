/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "apps/platform/runtime-image-declaration.h"
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/openat2.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

static unsigned negatives;
static int secure_open_error;
long __real_syscall(long,...);
long __wrap_syscall(long number,...)
{
 assert(number==SYS_openat2);va_list args;va_start(args,number);
 int dir=va_arg(args,int);const char *path=va_arg(args,const char *);
 struct open_how *how=va_arg(args,struct open_how *);size_t bytes=va_arg(args,size_t);va_end(args);
 if(secure_open_error){errno=secure_open_error;return -1;}
 return __real_syscall(number,dir,path,how,bytes);
}
static const char valid[]="{\"runtime_images\":{\"format\":1,\"profiles\":{\"mgba\":{\"images\":[{"
 "\"data\":\"images/runtime.sqfs\",\"tree\":\"images/runtime.verity\",\"data_bytes\":1048576,\"tree_bytes\":12288,"
 "\"root\":\"1111111111111111111111111111111111111111111111111111111111111111\","
 "\"salt\":\"2222222222222222222222222222222222222222222222222222222222222222\","
 "\"objects\":[{\"label\":\"frontend\",\"path\":\"bin/engine\",\"kind\":\"file\",\"bytes\":4096},"
 "{\"label\":\"libraries\",\"path\":\".\",\"kind\":\"directory\",\"bytes\":0}]}]}}}}";
static json_object *fresh(void){json_object *o=json_tokener_parse(valid);assert(o);return o;}
static json_object *profiles(json_object *o){return json_object_object_get(json_object_object_get(o,"runtime_images"),"profiles");}
static json_object *images(json_object *o){return json_object_object_get(json_object_object_get(profiles(o),"mgba"),"images");}
static json_object *image(json_object *o){return json_object_array_get_idx(images(o),0);}
static json_object *objects(json_object *o){return json_object_object_get(image(o),"objects");}
static json_object *object(json_object *o){return json_object_array_get_idx(objects(o),0);}
static void invalid(json_object *o)
{
 struct mp_image_profile out,zero={0};memset(&out,0xa5,sizeof out);errno=0;
 assert(mp_image_metadata(o,"mgba",&out)==-1&&errno==EINVAL&&!memcmp(&out,&zero,sizeof out));
 negatives++;json_object_put(o);
}
static void set(json_object *o,const char *key,json_object *v){assert(!json_object_object_add(o,key,v));}
static void string_bad(int target,const char *key,const char *value)
{json_object *o=fresh();set(target?object(o):image(o),key,json_object_new_string(value));invalid(o);}
static unsigned fd_count(void)
{DIR *d=opendir("/proc/self/fd");assert(d);unsigned n=0;while(readdir(d))n++;assert(!closedir(d));return n;}
static void make_file(int dir,const char *name,size_t bytes)
{int fd=openat(dir,name,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0644);assert(fd>=0&&!ftruncate(fd,(off_t)bytes)&&!close(fd));}
static void close_backings(int *data,int *tree)
{for(unsigned i=0;i<MP_RUNTIME_IMAGE_ROOTS;i++){if(data[i]>=0)assert(!close(data[i]));if(tree[i]>=0)assert(!close(tree[i]));}}
static void open_fails(int root,const struct mp_image_profile *p,int expected)
{
 unsigned before=fd_count();int data[MP_RUNTIME_IMAGE_ROOTS],tree[MP_RUNTIME_IMAGE_ROOTS];errno=0;
 assert(mp_image_open_backings(root,p,data,tree)==-1&&(!expected||errno==expected));
 for(unsigned i=0;i<MP_RUNTIME_IMAGE_ROOTS;i++)assert(data[i]==-1&&tree[i]==-1);
 assert(fd_count()==before);negatives++;
}
int main(void)
{
 assert(geteuid()==0);struct mp_image_profile p,zero={0};
 json_object *o=fresh();assert(!mp_image_metadata(o,"mgba",&p)&&p.roots==1&&p.objects==2);
 assert(p.entries[0].kind==MP_RUNTIME_IMAGE_FILE&&p.entries[1].kind==MP_RUNTIME_IMAGE_DIRECTORY);
 assert(!mp_image_metadata(o,NULL,NULL));errno=0;assert(mp_image_metadata(o,"absent",&p)==-1&&errno==ENOENT&&!memcmp(&p,&zero,sizeof p));
 assert(!mp_image_metadata(o,"mgba",&p));json_object_put(o);
 o=json_object_new_object();assert(!mp_image_metadata(o,NULL,NULL));errno=0;
 assert(mp_image_metadata(o,"mgba",&p)==-1&&errno==ENOENT);json_object_put(o);
 assert(mp_image_metadata(NULL,NULL,NULL)==-1&&errno==EINVAL);negatives++;
 const char *paths[]={"../owner","/owner","images//file","images/../owner","./images/file","images/file/","images/space file","images/line\nfile"};
 for(unsigned i=0;i<sizeof paths/sizeof paths[0];i++)string_bad(0,"data",paths[i]);
 string_bad(0,"tree","images/runtime.sqfs");string_bad(0,"root","bad");
 string_bad(0,"salt","AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA");
 string_bad(1,"kind","symlink");string_bad(1,"label",".hidden");string_bad(1,"path",".");
 for(unsigned i=0;i<3;i++) {
  o=fresh();set(image(o),"data_bytes",i==0?json_object_new_int64(-1):i==1?json_object_new_int64(1048575):json_object_new_int64(MP_IMAGE_BYTES_LIMIT+4096));invalid(o);
 }
 o=fresh();set(image(o),"tree_bytes",json_object_new_int64(4096));invalid(o);
 o=fresh();set(image(o),"data_bytes",json_object_new_double(1048576));invalid(o);
 o=fresh();set(image(o),"data_bytes",json_object_new_boolean(1));invalid(o);
 o=fresh();set(image(o),"unexpected",json_object_new_int(1));invalid(o);
 o=fresh();json_object_object_del(image(o),"tree");invalid(o);
 o=fresh();set(object(o),"bytes",json_object_new_int(0));invalid(o);
 o=fresh();set(object(o),"bytes",json_object_new_int64(MP_RUNTIME_IMAGE_FILE_LIMIT+1ull));invalid(o);
 o=fresh();set(json_object_array_get_idx(objects(o),1),"bytes",json_object_new_int(1));invalid(o);
 o=fresh();set(json_object_array_get_idx(objects(o),1),"label",json_object_new_string("frontend"));invalid(o);
 o=fresh();set(object(o),"path",json_object_new_string_len("bin/engine\0suffix",17));invalid(o);
 o=fresh();json_object_array_add(images(o),json_object_get(image(o)));invalid(o);
 o=fresh();for(unsigned i=0;i<17;i++)json_object_array_add(objects(o),json_object_get(object(o)));invalid(o);
 o=fresh();set(profiles(o),"bad",json_object_new_int(1));invalid(o);
 o=fresh();json_object *profile=json_object_object_get(profiles(o),"mgba");
 for(unsigned i=0;i<64;i++){char key[32];snprintf(key,sizeof key,"profile%u",i);set(profiles(o),key,json_object_get(profile));}invalid(o);
 o=fresh();set(json_object_object_get(o,"runtime_images"),"format",json_object_new_int(2));invalid(o);
 o=fresh();set(json_object_object_get(o,"runtime_images"),"profiles",json_object_new_object());invalid(o);
 o=fresh();set(json_object_object_get(profiles(o),"mgba"),"images",json_object_new_array());invalid(o);
 o=fresh();for(unsigned i=0;i<4;i++)json_object_array_add(images(o),json_object_get(image(o)));invalid(o);

 char path[]="/tmp/mp-image-declaration-XXXXXX";assert(mkdtemp(path));
 int root=open(path,O_RDONLY|O_DIRECTORY|O_CLOEXEC);assert(root>=0&&!mkdirat(root,"images",0755));
 int dir=openat(root,"images",O_RDONLY|O_DIRECTORY|O_CLOEXEC);assert(dir>=0);
 make_file(dir,"runtime.sqfs",1048576);make_file(dir,"runtime.verity",12288);
 o=fresh();assert(!mp_image_metadata(o,"mgba",&p)&&!mp_image_validate_files(root,o));
 secure_open_error=ENOSYS;open_fails(root,&p,ENOTSUP);secure_open_error=0;
 secure_open_error=EAGAIN;open_fails(root,&p,EAGAIN);secure_open_error=0;
 unsigned before=fd_count();int data[MP_RUNTIME_IMAGE_ROOTS],tree[MP_RUNTIME_IMAGE_ROOTS];
 assert(!mp_image_open_backings(root,&p,data,tree));
 assert((fcntl(data[0],F_GETFL)&O_ACCMODE)==O_RDONLY&&(fcntl(data[0],F_GETFD)&FD_CLOEXEC));
 /* Keep the exact opened inode after a pathname replacement. No reopen. */
 struct stat original,pinned,replacement;assert(!fstat(data[0],&original));
 assert(!renameat(dir,"runtime.sqfs",dir,"old.sqfs"));make_file(dir,"runtime.sqfs",1048576);
 assert(!fstat(data[0],&pinned)&&!fstatat(dir,"runtime.sqfs",&replacement,AT_SYMLINK_NOFOLLOW));
 assert(pinned.st_ino==original.st_ino&&pinned.st_ino!=replacement.st_ino);
 close_backings(data,tree);assert(fd_count()==before);
 assert(!unlinkat(dir,"old.sqfs",0));
 assert(!fchmodat(dir,"runtime.sqfs",0664,0));open_fails(root,&p,EACCES);
 assert(!fchmodat(dir,"runtime.sqfs",0644,0)&&!fchownat(dir,"runtime.sqfs",2000,2000,0));open_fails(root,&p,EACCES);
 assert(!fchownat(dir,"runtime.sqfs",0,0,0)&&!linkat(dir,"runtime.sqfs",dir,"hardlink",0));open_fails(root,&p,EACCES);
 assert(!unlinkat(dir,"hardlink",0)&&!unlinkat(dir,"runtime.sqfs",0)&&!symlinkat("runtime.verity",dir,"runtime.sqfs"));open_fails(root,&p,0);
 assert(!unlinkat(dir,"runtime.sqfs",0));make_file(dir,"runtime.sqfs",4096);open_fails(root,&p,EACCES);
 assert(!unlinkat(dir,"runtime.sqfs",0)&&!mkfifoat(dir,"runtime.sqfs",0644));open_fails(root,&p,EACCES);
 assert(!unlinkat(dir,"runtime.sqfs",0));make_file(dir,"runtime.sqfs",1048576);
 assert(!fchmod(dir,0775));open_fails(root,&p,EACCES);assert(!fchmod(dir,0755));
 assert(!fchown(dir,2000,2000));open_fails(root,&p,EACCES);assert(!fchown(dir,0,0));
 assert(!fchmod(root,0770));open_fails(root,&p,EACCES);assert(!fchmod(root,0700));
 assert(!fchown(root,2000,2000));open_fails(root,&p,EACCES);assert(!fchown(root,0,0));
 assert(!renameat(root,"images",root,"actual")&&!symlinkat("actual",root,"images"));open_fails(root,&p,0);
 assert(!unlinkat(root,"images",0)&&!renameat(root,"actual",root,"images"));
 assert(!unlinkat(dir,"runtime.verity",0));open_fails(root,&p,ENOENT);
 assert(!unlinkat(dir,"runtime.sqfs",0));json_object_put(o);
 assert(!close(dir)&&!unlinkat(root,"images",AT_REMOVEDIR)&&!close(root)&&!rmdir(path));
 printf("PASS runtime-image declaration: %u malformed/backing controls, all-profile validation, secure pinned inode replacement, readonly descriptors and no FD leaks. No mount/authentication/deployment proof.\n",negatives);
 return 0;
}
