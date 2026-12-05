/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "../session/startup-boot.h"
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
static uint64_t now(void){struct timespec t;assert(!clock_gettime(CLOCK_BOOTTIME,&t));return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;}
static unsigned descriptors(void){DIR *d=opendir("/proc/self/fd");assert(d);unsigned count=0;struct dirent *e;while((e=readdir(d)))if(e->d_name[0]!='.')count++;closedir(d);return count;}
static int stall_capsule_read;
ssize_t __real_pread(int,void *,size_t,off_t);
ssize_t __wrap_pread(int fd,void *buf,size_t len,off_t offset)
{
 if(stall_capsule_read&&geteuid()==2000)sleep(5);
 return __real_pread(fd,buf,len,offset);
}

static void check_on_demand(const char *target,unsigned baseline)
{
 /* An exact app/version lookup works without the asynchronous selection. */
 assert(!mp_startup_boot_load_for("org.minpocket.fixture","1.0.0"));
 struct mp_startup_header h;
 assert(!mp_startup_cache_inspect(MP_STARTUP_METADATA_FD,&h));
 assert(!strcmp(h.app,"org.minpocket.fixture")&&!strcmp(h.release,"1.0.0"));
 for(unsigned i=0;i<h.count;i++){
  int fd=MP_STARTUP_FIRST_FD+(int)i;
  struct stat st;
  assert(!fstat(fd,&st)&&(uint64_t)st.st_size==h.files[i].raw_bytes);
  assert(fcntl(fd,F_GETFD)==0);
  assert(fcntl(fd,F_GET_SEALS)==(F_SEAL_SEAL|F_SEAL_SHRINK|F_SEAL_GROW|F_SEAL_WRITE));
  close(fd);
 }
 close(MP_STARTUP_METADATA_FD);
 assert(descriptors()==baseline);

 char stale[256];
 snprintf(stale,sizeof stale,MP_STARTUP_CACHE_ROOT "/org.minpocket.fixture@1.0.1.mpsc");
 assert(mp_startup_boot_load_for("org.minpocket.fixture","1.0.1"));
 assert(!link(target,stale));
 assert(mp_startup_boot_load_for("org.minpocket.fixture","1.0.1"));
 assert(!unlink(stale));
 assert(mp_startup_boot_load_for("../fixture","1.0.0")==EINVAL);
 assert(descriptors()==baseline);

 int writable=open(target,O_RDWR|O_CLOEXEC);
 assert(writable>=0);
 off_t offset=lseek(writable,-1,SEEK_END);
 unsigned char original;
 assert(offset>0&&pread(writable,&original,1,offset)==1);
 unsigned char damaged=original^0x80;
 assert(pwrite(writable,&damaged,1,offset)==1);
 assert(mp_startup_boot_load_for("org.minpocket.fixture","1.0.0"));
 assert(pwrite(writable,&original,1,offset)==1);
 close(writable);
 assert(descriptors()==baseline);

 int occupied=open("/dev/null",O_RDONLY|O_CLOEXEC);
 assert(occupied>=0&&occupied!=MP_STARTUP_METADATA_FD);
 assert(dup2(occupied,MP_STARTUP_METADATA_FD)==MP_STARTUP_METADATA_FD);
 close(occupied);
 assert(mp_startup_boot_load_for("org.minpocket.fixture","1.0.0")==EBUSY);
 assert(fcntl(MP_STARTUP_METADATA_FD,F_GETFD)==0);
 close(MP_STARTUP_METADATA_FD);

 stall_capsule_read=1;
 uint64_t started=now();
 assert(mp_startup_boot_load_for("org.minpocket.fixture","1.0.0")==ETIMEDOUT);
 assert(now()-started<2000);
 assert(waitpid(-1,NULL,WNOHANG)==-1&&errno==ECHILD);
 assert(descriptors()==baseline);
 puts("On-demand capsule exact generation, corrupt cache, fixed descriptor protection and bounded worker cleanup passed.");
}
int main(int argc,char **argv)
{
 assert(argc==2);if(geteuid()){puts("Startup worker privilege test requires root; codec checks remain available without root.");return 0;}
 assert(!mkdir(MP_STARTUP_CACHE_ROOT,0755)||errno==EEXIST);
 char target[256];snprintf(target,sizeof target,MP_STARTUP_CACHE_ROOT "/org.minpocket.fixture@1.0.0.mpsc");
 FILE *source=fopen(argv[1],"rb"),*out=fopen(target,"wb");assert(source&&out);char buffer[65536];size_t n;
 while((n=fread(buffer,1,sizeof buffer,source)))assert(fwrite(buffer,1,n,out)==n);assert(!ferror(source));assert(!fclose(source)&&!fclose(out));
 unsigned baseline=descriptors();
 /* The fixture's header, for the transfer checks below. */
 struct mp_startup_header h;int decoded[MP_STARTUP_FILES];int input=open(target,O_RDONLY|O_CLOEXEC);assert(input>=0);
 assert(!mp_startup_decode(input,&h,decoded));close(input);for(unsigned i=0;i<h.count;i++)close(decoded[i]);
 /* A valid header cannot bless writable descriptors. Reject and close them. */
 struct mp_startup_boot b;int pair[2],files[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));
 for(unsigned i=0;i<2;i++){files[i]=memfd_create("unsealed",MFD_ALLOW_SEALING);assert(files[i]>=0&&!ftruncate(files[i],(off_t)h.files[i].raw_bytes));}
 char ancillary[CMSG_SPACE(sizeof files)]={0};struct iovec iov={&h,sizeof h};struct msghdr m={.msg_iov=&iov,.msg_iovlen=1,.msg_control=ancillary,.msg_controllen=sizeof ancillary};
 struct cmsghdr *c=CMSG_FIRSTHDR(&m);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(sizeof files);memcpy(CMSG_DATA(c),files,sizeof files);assert(sendmsg(pair[1],&m,0)==sizeof h);
 mp_startup_boot_init(&b);b.started=1;b.channel=pair[0];b.deadline=now()+1000;mp_startup_boot_tick(&b,now());assert(b.done&&b.error);mp_startup_boot_close(&b);close(pair[1]);close(files[0]);close(files[1]);assert(descriptors()==baseline);
 /* Expiry preserves the installed-file fallback. */
 mp_startup_boot_init(&b);b.started=1;b.deadline=1;mp_startup_boot_tick(&b,2);assert(b.done&&b.error==ETIMEDOUT);assert(descriptors()==baseline);
 check_on_demand(target,baseline);
 assert(!unlink(target)&&!rmdir(MP_STARTUP_CACHE_ROOT));
 puts("On-demand capsule: sealed descriptor transfer, unsealed rejection, expiry and descriptor cleanup passed.");return 0;
}
