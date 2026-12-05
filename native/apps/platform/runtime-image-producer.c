/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "runtime-image-producer.h"
#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <linux/dm-ioctl.h>
#include <linux/loop.h>
#include "platform-libs.h"
#include <mbedtls/version.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#ifndef STATX_TYPE
#include <linux/stat.h>
#endif
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define IMAGE_REPLY_MAGIC 0x4d50494du
#define IMAGE_WORK_MS 2000u
#define DM_BYTES 8192u
struct reply {uint32_t magic,version,error,count;};
struct image_job {
 char directory[96],names[MP_RUNTIME_IMAGE_ROOTS][80];
 char uuids[MP_RUNTIME_IMAGE_ROOTS][96];
 int control,dir,lease;
};
static uint64_t milliseconds(void)
{struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000+(unsigned long)t.tv_nsec/1000000;}
void mp_image_bundle_init(struct mp_image_bundle *b)
{if(b){memset(b,0,sizeof *b);b->metadata=-1;for(unsigned i=0;i<MP_RUNTIME_IMAGE_ROOTS;i++)b->roots[i]=-1;}}
void mp_image_bundle_close(struct mp_image_bundle *b)
{
 if(!b)return;
 if(b->metadata>=0)close(b->metadata);
 for(unsigned i=0;i<MP_RUNTIME_IMAGE_ROOTS;i++)if(b->roots[i]>=0)close(b->roots[i]);
 mp_image_bundle_init(b);
}
static int copy_text(char *out,size_t size,const char *in)
{size_t n=in?strnlen(in,size):size;if(n>=size){errno=EINVAL;return -1;}memcpy(out,in,n+1);return 0;}
static int identity(const char *s,int release)
{
 if(!s||!s[0]||s[0]=='.')return 0;
 for(;*s;s++)if(!strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.",*s)&&!(release&&*s=='+'))return 0;
 return 1;
}
static int hex_decode(const char *text,unsigned char out[32])
{
 if(!text||strlen(text)!=64){errno=EINVAL;return -1;}
 for(unsigned i=0;i<32;i++) {
  unsigned value=0;
  for(unsigned j=0;j<2;j++) {char c=text[2*i+j];if(!((c>='0'&&c<='9')||(c>='a'&&c<='f'))){errno=EINVAL;return -1;}
   value=value*16+(c<='9'?(unsigned)(c-'0'):(unsigned)(c-'a'+10));}
  out[i]=(unsigned char)value;
 }
 return 0;
}
static struct dm_ioctl *request(unsigned char buffer[DM_BYTES],const struct image_job *job,unsigned index)
{
 memset(buffer,0,DM_BYTES);struct dm_ioctl *io=(void *)buffer;
 io->version[0]=DM_VERSION_MAJOR;io->version[1]=DM_VERSION_MINOR;io->version[2]=DM_VERSION_PATCHLEVEL;
 io->data_size=DM_BYTES;io->data_start=(sizeof *io+7u)&~7u;
 snprintf(io->name,sizeof io->name,"%s",job->names[index]);return io;
}
static int loop_attach(int ctl,int backing)
{
 int index=ioctl(ctl,LOOP_CTL_GET_FREE);if(index<0)return -1;
 char path[64];snprintf(path,sizeof path,"/dev/loop%d",index);
 int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return -1;
 struct stat st;struct loop_config config={0};config.fd=(uint32_t)backing;config.block_size=4096;
 config.info.lo_flags=LO_FLAGS_READ_ONLY|LO_FLAGS_AUTOCLEAR;
 if(fstat(fd,&st)||!S_ISBLK(st.st_mode)||st.st_rdev!=makedev(7,index)||ioctl(fd,LOOP_CONFIGURE,&config)) {
  int e=errno?errno:ENODEV;close(fd);errno=e;return -1;
 }
 return fd;
}
static int stat_fd(int fd,struct statx *st)
{
#ifdef SYS_statx
 if(syscall(SYS_statx,fd,"",AT_EMPTY_PATH,STATX_TYPE|STATX_INO|STATX_SIZE|STATX_MNT_ID,st))return -1;
 if((st->stx_mask&(STATX_TYPE|STATX_INO|STATX_SIZE|STATX_MNT_ID))!=(STATX_TYPE|STATX_INO|STATX_SIZE|STATX_MNT_ID)) {errno=ENOTSUP;return -1;}
 return 0;
#else
 (void)fd;(void)st;errno=ENOTSUP;return -1;
#endif
}
static int mount_image(struct image_job *job,unsigned index,const struct mp_image_declared_root *r,int data,int tree)
{
 int lc=-1,dl=-1,tl=-1,block=-1,root=-1,error=0;char device[128],mountpoint[128];
 unsigned char buffer[DM_BYTES] __attribute__((aligned(8)));
 if(flock(data,LOCK_SH|LOCK_NB)||flock(tree,LOCK_SH|LOCK_NB))goto out;
 lc=open("/dev/loop-control",O_RDWR|O_CLOEXEC|O_NOFOLLOW);if(lc<0)goto out;
 struct stat ctl;if(fstat(lc,&ctl)||!S_ISCHR(ctl.st_mode)||ctl.st_rdev!=makedev(10,237)){errno=ENODEV;goto out;}
 dl=loop_attach(lc,data);if(dl<0)goto out;tl=loop_attach(lc,tree);if(tl<0)goto out;
 struct stat ds,ts;if(fstat(dl,&ds)||fstat(tl,&ts))goto out;
 struct dm_ioctl *io=request(buffer,job,index);io->flags=DM_READONLY_FLAG;
 snprintf(io->uuid,sizeof io->uuid,"%s",job->uuids[index]);
 if(ioctl(job->control,DM_DEV_CREATE,io))goto out;
 io=request(buffer,job,index);io->flags=DM_READONLY_FLAG;io->target_count=1;
 struct dm_target_spec *target=(void *)(buffer+io->data_start);target->length=r->data_bytes/512;
 snprintf(target->target_type,sizeof target->target_type,"verity");char *params=(char *)(target+1);
 size_t capacity=DM_BYTES-(size_t)(params-(char *)buffer);
 int n=snprintf(params,capacity,"1 %u:%u %u:%u 4096 4096 %llu 0 sha256 %s %s",
  major(ds.st_rdev),minor(ds.st_rdev),major(ts.st_rdev),minor(ts.st_rdev),
  (unsigned long long)(r->data_bytes/4096),r->root_hash,r->salt);
 if(n<0||(size_t)n>=capacity){errno=E2BIG;goto out;}
 target->next=(sizeof *target+(size_t)n+1+7)&~(size_t)7;
 if(ioctl(job->control,DM_TABLE_LOAD,io))goto out;
 io=request(buffer,job,index);io->flags=DM_READONLY_FLAG;if(ioctl(job->control,DM_DEV_SUSPEND,io))goto out;
 io=request(buffer,job,index);
 if(ioctl(job->control,DM_DEV_STATUS,io)||!(io->flags&DM_READONLY_FLAG)||strcmp(io->uuid,job->uuids[index])){errno=ESTALE;goto out;}
 snprintf(device,sizeof device,"%s/block-%u",job->directory,index);
 if(mknod(device,S_IFBLK|0600,(dev_t)io->dev))goto out;
 block=open(device,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(block<0)goto out;
 /* Keep an open reference before scheduling kernel cleanup. This also
  * covers mount failure or worker death after this boundary. */
 io=request(buffer,job,index);io->flags=DM_DEFERRED_REMOVE;
 if(ioctl(job->control,DM_DEV_REMOVE,io))goto out;
 snprintf(mountpoint,sizeof mountpoint,"%s/mount-%u",job->directory,index);
 if(mkdir(mountpoint,0700)||mount(device,mountpoint,"squashfs",MS_RDONLY|MS_NODEV|MS_NOSUID,NULL))goto out;
 root=open(mountpoint,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
out:
 error=errno;
 if(block>=0)close(block);
 if(tl>=0)close(tl);
 if(dl>=0)close(dl);
 if(lc>=0)close(lc);
 if(root<0)errno=error?error:EIO;
 return root;
}
static int fill_objects(const struct mp_image_profile *p,struct mp_image_bundle *b,struct mp_runtime_image_header *h)
{
 for(unsigned i=0;i<p->roots;i++) {
  struct statx st;if(stat_fd(b->roots[i],&st))return -1;
  h->mounts[i]=(struct mp_runtime_image_root){.descriptor=MP_RUNTIME_IMAGE_FIRST_ROOT_FD+i,
   .mount_id=st.stx_mnt_id,.inode=st.stx_ino,.device_major=st.stx_dev_major,.device_minor=st.stx_dev_minor};
  if(hex_decode(p->mounts[i].root_hash,h->mounts[i].verity_root))return -1;
 }
 for(unsigned i=0;i<p->objects;i++) {
  const struct mp_image_declared_object *declared=&p->entries[i];struct mp_runtime_image_entry *e=&h->objects[i];
  if(copy_text(e->label,sizeof e->label,declared->label)||copy_text(e->path,sizeof e->path,declared->path))return -1;
  e->root=declared->root;e->kind=declared->kind;e->bytes=declared->bytes;
  /* Declaration paths are bounded physical components. Walk without any
   * symlink and pin every intermediate directory. Same-mount identity below
   * rejects a nested mount; the image itself is immutable. */
  int dir=fcntl(b->roots[e->root],F_DUPFD_CLOEXEC,64);if(dir<0)return -1;
  char path[256];strcpy(path,e->path);char *cursor=path;int file=-1,error=0;
  for(;;) {
   char *slash=strchr(cursor,'/');if(slash)*slash=0;
   file=openat(dir,cursor,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC|((slash||e->kind==MP_RUNTIME_IMAGE_DIRECTORY)?O_DIRECTORY:0));
   error=errno;close(dir);if(file<0){errno=error;return -1;}
   if(!slash)break;
   dir=file;cursor=slash+1;
  }
  struct statx st;int status=stat_fd(file,&st);error=errno;close(file);if(status){errno=error;return -1;}
  if(st.stx_mnt_id!=h->mounts[e->root].mount_id||
     (e->kind==MP_RUNTIME_IMAGE_FILE?(!S_ISREG(st.stx_mode)||st.stx_size!=e->bytes):!S_ISDIR(st.stx_mode))) {errno=ESTALE;return -1;}
  e->inode=st.stx_ino;
 }
 int error=mp_runtime_image_header_valid(h);if(error){errno=error;return -1;}return 0;
}
static int reply_send(int fd,int error,const struct mp_image_bundle *b)
{
 struct reply r={IMAGE_REPLY_MAGIC,1,(uint32_t)error,error?0:b->count};
 struct iovec iov={&r,sizeof r};char buffer[CMSG_SPACE((MP_RUNTIME_IMAGE_ROOTS+1)*sizeof(int))]={0};
 struct msghdr msg={.msg_iov=&iov,.msg_iovlen=1};
 if(!error) {
  int fds[MP_RUNTIME_IMAGE_ROOTS+1];fds[0]=b->metadata;for(unsigned i=0;i<b->count;i++)fds[i+1]=b->roots[i];
  msg.msg_control=buffer;msg.msg_controllen=CMSG_SPACE((b->count+1)*sizeof(int));
  struct cmsghdr *c=CMSG_FIRSTHDR(&msg);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;
  c->cmsg_len=CMSG_LEN((b->count+1)*sizeof(int));memcpy(CMSG_DATA(c),fds,(b->count+1)*sizeof(int));
 }
 return sendmsg(fd,&msg,MSG_NOSIGNAL)==sizeof r?0:-1;
}
static int worker(int socket,struct image_job *job,const struct mp_image_profile *p,
 int *data,int *tree,struct mp_runtime_image_header *h,pid_t parent)
{
 int error=0;struct mp_image_bundle b;mp_image_bundle_init(&b);
 struct rlimit cpu={2,2};
 if(prctl(PR_SET_PDEATHSIG,SIGKILL)||getppid()!=parent||setrlimit(RLIMIT_CPU,&cpu)){error=errno?errno:ECHILD;goto out;}
 alarm(3);
 /* The parent must publish both birth identities before this worker may
  * create any mapper. EOF after controller death cannot authorize work. */
 char go=0;
 if(recv(socket,&go,1,0)!=1||go!='G'){error=ECHILD;goto out;}
 if(unshare(CLONE_NEWNS)||mount(NULL,"/",NULL,MS_REC|MS_PRIVATE,NULL)){error=errno;goto out;}
 for(unsigned i=0;i<p->roots;i++) {
  b.roots[i]=mount_image(job,i,&p->mounts[i],data[i],tree[i]);
  if(b.roots[i]<0){error=errno;goto out;}b.count++;
 }
 if(fill_objects(p,&b,h)){error=errno;goto out;}
 b.metadata=memfd_create("minpocket-image-metadata",MFD_ALLOW_SEALING|MFD_CLOEXEC);
 if(b.metadata<0){error=errno;goto out;}
 if(write(b.metadata,h,sizeof *h)!=sizeof *h||fchmod(b.metadata,0400)||
    fcntl(b.metadata,F_ADD_SEALS,F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL)){error=errno?errno:EIO;goto out;}
out:
 if(reply_send(socket,error,&b))error=errno?errno:EPIPE;
 mp_image_bundle_close(&b);
 for(unsigned i=0;i<p->roots;i++){close(data[i]);close(tree[i]);}
 return error?1:0;
}
static int reply_receive(int socket,struct mp_image_bundle *b)
{
 struct reply r={0};struct iovec iov={&r,sizeof r};
 char buffer[CMSG_SPACE((MP_RUNTIME_IMAGE_ROOTS+1)*sizeof(int))]={0};
 struct msghdr msg={.msg_iov=&iov,.msg_iovlen=1,.msg_control=buffer,.msg_controllen=sizeof buffer};
 ssize_t n=recvmsg(socket,&msg,MSG_CMSG_CLOEXEC);int fds[MP_RUNTIME_IMAGE_ROOTS+1],count=0,error=0;
 for(struct cmsghdr *c=CMSG_FIRSTHDR(&msg);c;c=CMSG_NXTHDR(&msg,c)) {
  if(c->cmsg_level!=SOL_SOCKET||c->cmsg_type!=SCM_RIGHTS||c->cmsg_len<CMSG_LEN(0)){error=EBADMSG;continue;}
  size_t bytes=c->cmsg_len-CMSG_LEN(0);if(bytes%sizeof(int)){error=EBADMSG;continue;}
  int *received=(int *)(void *)CMSG_DATA(c);
  for(size_t i=0;i<bytes/sizeof(int);i++) {
   if(count<(int)(MP_RUNTIME_IMAGE_ROOTS+1))fds[count++]=received[i];else{close(received[i]);error=EBADMSG;}
  }
 }
 if(n!=sizeof r||(msg.msg_flags&(MSG_TRUNC|MSG_CTRUNC))||r.magic!=IMAGE_REPLY_MAGIC||r.version!=1||
    r.error>4095||r.count>MP_RUNTIME_IMAGE_ROOTS||(r.error?(count||r.count):!r.count||count!=(int)r.count+1))error=EBADMSG;
 if(!error&&r.error)error=(int)r.error;
 if(!error) {
  int copies[MP_RUNTIME_IMAGE_ROOTS+1];for(int i=0;i<count;i++)copies[i]=-1;
  for(int i=0;i<count;i++){copies[i]=fcntl(fds[i],F_DUPFD_CLOEXEC,64);if(copies[i]<0){error=errno;break;}}
  if(!error){b->metadata=copies[0];b->count=r.count;for(unsigned i=0;i<r.count;i++)b->roots[i]=copies[i+1];}
  else for(int i=0;i<count;i++)if(copies[i]>=0)close(copies[i]);
 }
 for(int i=0;i<count;i++)close(fds[i]);
 if(error){errno=error;return -1;}return 0;
}
static int cleanup_job(struct image_job *job,unsigned roots,int failure)
{
 int error=0;
 if(failure&&job->control>=0)for(unsigned i=0;i<roots;i++) {
  unsigned char buffer[DM_BYTES] __attribute__((aligned(8)));struct dm_ioctl *io=request(buffer,job,i);
  if(ioctl(job->control,DM_DEV_STATUS,io)){if(errno!=ENXIO)error=errno;continue;}
  if(strcmp(io->uuid,job->uuids[i])){error=ESTALE;continue;}
  io=request(buffer,job,i);io->flags=DM_DEFERRED_REMOVE;
  if(ioctl(job->control,DM_DEV_REMOVE,io)&&errno!=ENXIO)error=errno;
 }
 if(job->control>=0){close(job->control);job->control=-1;}
 /* A failed identity/remove check must preserve the ownership record and
  * private nodes for a subsequent exact recovery, never erase its evidence. */
 if(error)goto out;
 if(job->dir>=0) {
  for(unsigned i=0;i<roots;i++) {
   char name[32];snprintf(name,sizeof name,"block-%u",i);
   if(unlinkat(job->dir,name,0)&&errno!=ENOENT)error=errno;
   snprintf(name,sizeof name,"mount-%u",i);
   if(unlinkat(job->dir,name,AT_REMOVEDIR)&&errno!=ENOENT)error=errno;
  }
  if(unlinkat(job->dir,"control",0)&&errno!=ENOENT)error=errno;
  if(!error) {
   const char *files[]={"record.new","record","lease"};
   for(unsigned i=0;i<3;i++)if(unlinkat(job->dir,files[i],0)&&errno!=ENOENT)error=errno;
  }
 }
 if(!error&&job->directory[0]&&rmdir(job->directory))error=errno;
out:
 if(job->dir>=0){close(job->dir);job->dir=-1;}
 if(job->lease>=0){close(job->lease);job->lease=-1;}
 if(error){errno=error;return -1;}return 0;
}
#include "runtime-image-recovery.inc"
int mp_image_prepare(int root,json_object *manifest,const char *profile,struct mp_image_bundle *out)
{
 if(!out){errno=EINVAL;return -1;}mp_image_bundle_init(out);
 if(geteuid()!=0){errno=EPERM;return -1;}
 struct mp_image_profile p;if(mp_image_metadata(manifest,profile,&p))return -1;
 json_object *id=NULL,*version=NULL,*declaration=NULL;
 if(!json_object_object_get_ex(manifest,"id",&id)||!json_object_object_get_ex(manifest,"version",&version)||
    !json_object_is_type(id,json_type_string)||!json_object_is_type(version,json_type_string)||
    !json_object_object_get_ex(manifest,"runtime_images",&declaration)){errno=EINVAL;return -1;}
 struct mp_runtime_image_header h={.magic="MPIMAGE1",.version=1,.roots=p.roots,.entries=p.objects};
 const char *app=json_object_get_string(id),*release=json_object_get_string(version);
 if((size_t)json_object_get_string_len(id)!=strlen(app)||(size_t)json_object_get_string_len(version)!=strlen(release)||
    !identity(app,0)||!identity(release,1)||
    copy_text(h.app,sizeof h.app,app)||copy_text(h.release,sizeof h.release,release)){errno=EINVAL;return -1;}
 const char *serialized=json_object_to_json_string_ext(declaration,JSON_C_TO_STRING_PLAIN);
 if(!serialized||strlen(serialized)>65536){errno=serialized?E2BIG:ENOMEM;return -1;}
 char *material=NULL;int length=asprintf(&material,"%s\n%s\n%s\n%s",app,release,profile,serialized);
 if(length<0){errno=ENOMEM;return -1;}
 int hash_error;
#if MBEDTLS_VERSION_NUMBER < 0x03000000
 hash_error=mbedtls_sha256_ret((unsigned char *)material,(size_t)length,h.declaration_sha256,0);
#else
 hash_error=mbedtls_sha256((unsigned char *)material,(size_t)length,h.declaration_sha256,0);
#endif
 free(material);if(hash_error){errno=EIO;return -1;}
 int data[MP_RUNTIME_IMAGE_ROOTS],tree[MP_RUNTIME_IMAGE_ROOTS];
 if(mp_image_open_backings(root,&p,data,tree))return -1;
 struct image_job job={.control=-1,.dir=-1,.lease=-1};int channel[2]={-1,-1},error=0,status=0;pid_t child=-1;
 char temporary[]="/run/minpocket-image-XXXXXX";
 if(!mkdtemp(temporary)){error=errno;goto out;}
 strcpy(job.directory,temporary);job.dir=open(temporary,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
 if(job.dir<0){error=errno;goto out;}
 struct image_record record;
 if(image_record_begin(&job,p.roots,&record)){error=errno;goto out;}
 for(unsigned i=0;i<p.roots;i++) {
  snprintf(job.names[i],sizeof job.names[i],"mp-image-%ld-%s-%u",(long)getpid(),strrchr(temporary,'-')+1,i);
  snprintf(job.uuids[i],sizeof job.uuids[i],"minpocket-image:%ld:%s:%u",(long)getpid(),strrchr(temporary,'-')+1,i);
 }
 if(mknodat(job.dir,"control",S_IFCHR|0600,makedev(10,236))){error=errno;goto out;}
 job.control=openat(job.dir,"control",O_RDWR|O_NOFOLLOW|O_CLOEXEC);if(job.control<0){error=errno;goto out;}
 if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,channel)){error=errno;goto out;}
 pid_t parent=getpid();child=fork();if(child<0){error=errno;goto out;}
 if(!child){close(channel[0]);_exit(worker(channel[1],&job,&p,data,tree,&h,parent));}
 close(channel[1]);channel[1]=-1;
 record.worker=child;
 int exited=0;
 if(image_process_birth(child,&record.worker_start,&exited)||exited||
    image_record_write(job.dir,&record)||send(channel[0],"G",1,MSG_NOSIGNAL)!=1){error=errno?errno:ECHILD;goto out;}
 for(unsigned i=0;i<p.roots;i++){close(data[i]);close(tree[i]);data[i]=tree[i]=-1;}
 uint64_t deadline=milliseconds()+IMAGE_WORK_MS;struct pollfd watched={channel[0],POLLIN,0};
 for(;;) {
  uint64_t now=milliseconds();if(now>=deadline){error=ETIMEDOUT;break;}
  int ready=poll(&watched,1,(int)(deadline-now));if(ready<0&&errno==EINTR)continue;
  if(ready<0){error=errno;break;}if(!ready){error=ETIMEDOUT;break;}
  if(reply_receive(channel[0],out))error=errno;
  break;
 }
 if(!error)for(;;) {
  pid_t reaped=waitpid(child,&status,WNOHANG);
  if(reaped==child)break;
  if(reaped<0&&errno!=EINTR){error=errno;break;}
  if(milliseconds()>=deadline){error=ETIMEDOUT;break;}
  struct timespec delay={0,5000000};nanosleep(&delay,NULL);
 }
 if(error){kill(child,SIGKILL);while(waitpid(child,&status,0)<0)if(errno!=EINTR)break;}
 child=-1;
 if(!error&&(!WIFEXITED(status)||WEXITSTATUS(status)))error=ECHILD;
out:
 if(child>0){kill(child,SIGKILL);while(waitpid(child,NULL,0)<0&&errno==EINTR){}}
 if(error)mp_image_bundle_close(out);
 for(unsigned i=0;i<p.roots;i++){if(data[i]>=0)close(data[i]);if(tree[i]>=0)close(tree[i]);}
 if(channel[0]>=0)close(channel[0]);
 if(channel[1]>=0)close(channel[1]);
 if(cleanup_job(&job,p.roots,error!=0)&&!error){error=errno;mp_image_bundle_close(out);}
 if(error){errno=error;return -1;}return 0;
}
int mp_image_bundle_install(struct mp_image_bundle *b)
{
 if(!b||!b->count||b->count>MP_RUNTIME_IMAGE_ROOTS||b->metadata<64){errno=EINVAL;return -1;}
 int error=0;unsigned count=b->count;
 for(unsigned i=0;i<count;i++) {
  if(b->roots[i]<64){error=EINVAL;break;}
  if(dup2(b->roots[i],MP_RUNTIME_IMAGE_FIRST_ROOT_FD+(int)i)<0){error=errno;break;}
 }
 if(!error&&dup2(b->metadata,MP_RUNTIME_IMAGE_METADATA_FD)<0)error=errno;
 if(!error) {
  struct mp_runtime_image_header h;
  error=mp_runtime_image_inspect(MP_RUNTIME_IMAGE_METADATA_FD,&h);
  if(!error&&h.roots!=count)error=EBADMSG;
 }
 mp_image_bundle_close(b);
 if(error) {
  for(int fd=MP_RUNTIME_IMAGE_METADATA_FD;fd<MP_RUNTIME_IMAGE_FIRST_ROOT_FD+(int)MP_RUNTIME_IMAGE_ROOTS;fd++)close(fd);
  errno=error;return -1;
 }
 b->metadata=MP_RUNTIME_IMAGE_METADATA_FD;b->count=count;
 for(unsigned i=0;i<count;i++)b->roots[i]=MP_RUNTIME_IMAGE_FIRST_ROOT_FD+(int)i;
 return 0;
}
