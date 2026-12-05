/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "apps/platform/runtime-image-producer.c"
#include "sdk/include/minpocket-startup-cache.h"
#include <assert.h>
#include <dirent.h>

_Static_assert(MP_STARTUP_FIRST_FD+MP_STARTUP_FILES<=MP_RUNTIME_IMAGE_METADATA_FD,"capsule/image slots overlap");
_Static_assert(MP_RUNTIME_IMAGE_FIRST_ROOT_FD==MP_RUNTIME_IMAGE_METADATA_FD+1,"image slot gap");
static unsigned controls;
static unsigned fd_count(void)
{DIR *d=opendir("/proc/self/fd");assert(d);unsigned n=0;while(readdir(d))n++;assert(!closedir(d));return n;}
static void pair_new(int p[2]){assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,p));}
static void pair_close(int p[2]){assert(!close(p[0])&&!close(p[1]));}
static void send_raw(int fd,const struct reply *r,size_t bytes,const int *fds,unsigned count)
{
 struct iovec iov={(void *)r,bytes};char buffer[CMSG_SPACE(8*sizeof(int))]={0};
 struct msghdr m={.msg_iov=&iov,.msg_iovlen=1};
 if(count){m.msg_control=buffer;m.msg_controllen=CMSG_SPACE(count*sizeof(int));
  struct cmsghdr *c=CMSG_FIRSTHDR(&m);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(count*sizeof(int));memcpy(CMSG_DATA(c),fds,count*sizeof(int));}
 assert(sendmsg(fd,&m,0)==(ssize_t)bytes);
}
static void reject_reply(struct reply r,size_t size,const int *fds,unsigned count,int expected)
{
 unsigned before=fd_count();int p[2];pair_new(p);struct mp_image_bundle b;mp_image_bundle_init(&b);
 send_raw(p[0],&r,size,fds,count);errno=0;
 assert(reply_receive(p[1],&b)==-1&&errno==expected&&!b.count&&b.metadata==-1);
 for(unsigned i=0;i<MP_RUNTIME_IMAGE_ROOTS;i++)assert(b.roots[i]==-1);
 pair_close(p);assert(fd_count()==before);controls++;
}
static json_object *profile_manifest(void)
{
 return json_tokener_parse("{\"id\":\"org.example.image\",\"version\":\"1.0.0\",\"runtime_images\":{\"format\":1,\"profiles\":{\"default\":{\"images\":[{\"data\":\"image\",\"tree\":\"tree\",\"data_bytes\":1048576,\"tree_bytes\":12288,\"root\":\"1111111111111111111111111111111111111111111111111111111111111111\",\"salt\":\"2222222222222222222222222222222222222222222222222222222222222222\",\"objects\":[{\"label\":\"engine\",\"path\":\"engine\",\"kind\":\"file\",\"bytes\":4096}]}]}}}}");
}
int main(void)
{
 assert(geteuid()==0);unsigned initial=fd_count();unsigned char hash[32];
 assert(!hex_decode("1111111111111111111111111111111111111111111111111111111111111111",hash)&&hash[0]==0x11);
 assert(hex_decode("bad",hash)==-1&&errno==EINVAL);controls++;
 assert(hex_decode("GG11111111111111111111111111111111111111111111111111111111111111",hash)==-1);controls++;
 assert(identity("org.example.image",0)&&identity("1.2.3-build+git",1));
 assert(!identity("bad\nname",0)&&!identity(".bad",0)&&!identity("bad/name",1));controls++;
 struct image_job job={.control=-1,.dir=-1};strcpy(job.names[0],"test-request");
 unsigned char buffer[DM_BYTES] __attribute__((aligned(8)));memset(buffer,0xff,sizeof buffer);
 struct dm_ioctl *io=request(buffer,&job,0);assert(io->data_start>=sizeof *io&&!(io->data_start%8)&&io->data_size==DM_BYTES&&!strcmp(io->name,"test-request"));controls++;
 int root=open("/tmp",O_RDONLY|O_DIRECTORY|O_CLOEXEC);assert(root>=0);
 int metadata=memfd_create("image-transport-test",MFD_CLOEXEC|MFD_ALLOW_SEALING);assert(metadata>=0);
 struct mp_image_bundle input;mp_image_bundle_init(&input);input.count=1;input.metadata=metadata;input.roots[0]=root;
 int p[2];pair_new(p);assert(!reply_send(p[0],0,&input));struct mp_image_bundle received;mp_image_bundle_init(&received);
 assert(!reply_receive(p[1],&received)&&received.count==1&&received.metadata>=64&&received.roots[0]>=64);
 assert(fcntl(received.metadata,F_GETFD)&FD_CLOEXEC);pair_close(p);mp_image_bundle_close(&received);controls++;
 int fds[8]={metadata,root,metadata,root,metadata,root,metadata,root};
 struct reply r={IMAGE_REPLY_MAGIC,1,0,1};reject_reply(r,sizeof r,fds,1,EBADMSG);
 r.magic=0;reject_reply(r,sizeof r,fds,2,EBADMSG);r.magic=IMAGE_REPLY_MAGIC;
 r.version=2;reject_reply(r,sizeof r,fds,2,EBADMSG);r.version=1;
 r.count=5;reject_reply(r,sizeof r,fds,6,EBADMSG);r.count=1;
 reject_reply(r,sizeof r-1,fds,2,EBADMSG);
 r.error=EIO;reject_reply(r,sizeof r,fds,2,EBADMSG);
 r.count=0;reject_reply(r,sizeof r,NULL,0,EIO);
 r.error=5000;reject_reply(r,sizeof r,NULL,0,EBADMSG);
 r.error=0;r.count=1;reject_reply(r,sizeof r,fds,8,EBADMSG);
 /* A transported ordinary directory/unsealed header is not accepted by the
  * genuine SDK install check. Exact reserved slots and all copies close. */
 pair_new(p);assert(!reply_send(p[0],0,&input));mp_image_bundle_init(&received);
 assert(!reply_receive(p[1],&received));pair_close(p);
 unsigned before=fd_count();errno=0;assert(mp_image_bundle_install(&received)==-1&&errno==EPERM);
 assert(!received.count&&received.metadata==-1&&fd_count()+2==before);controls++;
 struct mp_image_bundle empty;mp_image_bundle_init(&empty);
 assert(mp_image_bundle_install(&empty)==-1&&errno==EINVAL);controls++;
 mp_image_bundle_close(&empty);
 json_object *m=json_object_new_object();assert(mp_image_prepare(root,m,"missing",&empty)==-1&&errno==ENOENT&&!empty.count);json_object_put(m);controls++;
 m=profile_manifest();assert(m);json_object_object_add(m,"id",json_object_new_string("bad\nname"));
 assert(mp_image_prepare(root,m,"default",&empty)==-1&&errno==EINVAL&&!empty.count);json_object_put(m);controls++;
 m=profile_manifest();assert(mp_image_prepare(-1,m,"default",&empty)==-1&&errno==EBADF&&!empty.count);json_object_put(m);controls++;
 pid_t child=fork();assert(child>=0);
 if(!child){assert(!setgid(2000)&&!setuid(2000));m=profile_manifest();errno=0;
  assert(mp_image_prepare(root,m,"default",&empty)==-1&&errno==EPERM&&!empty.count);json_object_put(m);_exit(0);}
 int status;assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&!WEXITSTATUS(status));controls++;
 close(metadata);close(root);assert(fd_count()==initial);
 printf("PASS actual runtime-image producer: %u identity/transport/truncation/descriptor/permission controls, real SCM_RIGHTS and SDK rejection, no FD leaks. Native mounts/crash/timing remain separate.\n",controls);
 return 0;
}
