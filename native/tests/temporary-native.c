/* SPDX-License-Identifier: GPL-2.0-only */
/* Privileged hardware control: all activation paths are masked by anonymous
 * tmpfs in a private mount namespace. Never call platform mount/install. */
#define _GNU_SOURCE
#define main unused_temporary_platform_main
#include "../apps/platform/appctl.c"
#undef main
#include <assert.h>
#include <sched.h>
static const unsigned char payload[]={0,1,2,3,13,10,255,128,33,44,55,66,77,88,99,100};
static void write_sentinel(const char *name)
{
 int fd=open(name,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);assert(fd>=0);
 full_write(fd,payload,sizeof payload);assert(!close(fd));
}
static void check_sentinel(const char *name)
{
 unsigned char bytes[sizeof payload+1];int fd=open(name,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);assert(fd>=0);
 assert(read(fd,bytes,sizeof bytes)==sizeof payload&&!memcmp(bytes,payload,sizeof payload));assert(!close(fd));
}
static void anonymous_mount(const char *target)
{
 assert(!mount("s17-anonymous",target,"tmpfs",MS_NOSUID|MS_NODEV,"mode=0700,size=8388608"));
 struct statfs fs;assert(!statfs(target,&fs)&&(unsigned long)fs.f_type==0x01021994UL);
}
int main(int argc,char **argv)
{
 assert(geteuid()==0&&argc==3);
 const char *mode=argv[1];int empty=!strcmp(mode,"empty"),repeat=!strcmp(mode,"repeat");
 int wrong=!strcmp(mode,"wrong-source"),readonly=!strcmp(mode,"readonly-store");
 assert(empty||repeat||wrong||readonly||!strcmp(mode,"nonempty"));
 /* Retain a checked, read-only executable reference before masking AppStore.
  * Busybox already executes natively without a per-runtime loader wrapper. */
 assert(!strncmp(argv[2],STORE "/runtimes/shell/1/",strlen(STORE "/runtimes/shell/1/")));
 int executable=open(argv[2],O_RDONLY|O_NOFOLLOW);struct stat binary;
 assert(executable>=0&&!fstat(executable,&binary)&&S_ISREG(binary.st_mode)&&binary.st_uid==0&&
        !(binary.st_mode&0022)&&(binary.st_mode&0111)&&binary.st_size>0&&binary.st_size<16*1024*1024);
 char busybox[64];assert(snprintf(busybox,sizeof busybox,"/proc/self/fd/%d",executable)<(int)sizeof busybox);
 assert(!unshare(CLONE_NEWNS));assert(!mount(NULL,"/",NULL,MS_REC|MS_PRIVATE,NULL));
 /* /run includes diagnostics as well as helper files. Mask it so even phase
  * recording remains inside this short-lived namespace. Existing mappings
  * and the read-only busybox fd retain their original backing references. */
 /* Remove inherited scratch binds inside the private namespace before
  * hiding their parent paths. Otherwise /proc/mounts still reports a hidden
  * Data/tmp bind, although the fresh parent no longer exposes that inode. */
 if(umount2(DATA_TMP,0))assert(errno==EINVAL||errno==ENOENT);
 if(umount2("/tmp",0))assert(errno==EINVAL||errno==ENOENT);
 anonymous_mount("/run");anonymous_mount(MP_DATA_ROOT);anonymous_mount(STORE);
 directory(DATA_TMP,0770);directory(SYSTEM_TMP,0700);
 if(!empty){write_sentinel(DATA_TMP "/sentinel");write_sentinel(DATA_TMP "/.hidden");write_sentinel(DATA_TMP "/\n");}
 if(wrong){anonymous_mount("/tmp");write_sentinel(SYSTEM_TMP "/untouched");}
 if(readonly){write_sentinel(SYSTEM_TMP "/untouched");assert(!mount(NULL,STORE,NULL,MS_REMOUNT|MS_RDONLY,NULL));}
 pid_t child=fork();assert(child>=0);
 if(!child){
  activate_tmp(busybox);
  if(repeat){write_sentinel("/tmp/live-scratch");activate_tmp(busybox);check_sentinel("/tmp/live-scratch");}
  _exit(0);
 }
 int status;assert(waitpid(child,&status,0)==child&&WIFEXITED(status));
 assert(WEXITSTATUS(status)==(wrong||readonly?1:0));
 if(wrong||readonly){check_sentinel(DATA_TMP "/sentinel");check_sentinel(DATA_TMP "/.hidden");check_sentinel(DATA_TMP "/\n");}
 else{
  struct stat source,tmp,data;assert(!stat(SYSTEM_TMP,&source)&&!stat("/tmp",&tmp)&&!stat(DATA_TMP,&data));
  assert(source.st_dev==tmp.st_dev&&source.st_ino==tmp.st_ino&&source.st_dev==data.st_dev&&source.st_ino==data.st_ino);
  assert(source.st_uid==0&&(source.st_mode&07777)==01777);
  if(!empty){check_sentinel(SYSTEM_TMP "/sentinel");check_sentinel(DATA_TMP "/.hidden");check_sentinel("/tmp/\n");}
  if(repeat)check_sentinel(DATA_TMP "/live-scratch");
 }
 assert(!close(executable));
 printf("PASS fast=%d case=%s source=anonymous_tmpfs store=anonymous_tmpfs namespace_private=1\n",1,mode);
 FILE *trace=fopen("/run/minpocket-startup-phases","r");
 if(trace){char bytes[2048];size_t size;puts("TRACE_BEGIN");while((size=fread(bytes,1,sizeof bytes,trace)))assert(fwrite(bytes,1,size,stdout)==size);assert(!fclose(trace));puts("TRACE_END");}
 /* Exiting the last process releases all private mounts and their RAM data. */
 return 0;
}
