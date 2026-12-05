/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "../../session/protocol.h"
#include "../../session/direct-volume.h"
#include "../../library-paths.h"
#include "../../app-policy.h"
#include "../../system-image.h"
#include "../../startup-trace.h"
#include "../../sdk/include/minpocket-startup-cache.h"
#include "../../session/startup-boot.h"
#include "../../cache-slot.h"
#include "../../glibc-runtime.h"
#include "../../crc32.h"
#include <sched.h>
#include <linux/fs.h>
#include <json-c/json.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <elf.h>
#include <fcntl.h>
#include <grp.h>
#include <linux/loop.h>
#include <linux/ext4.h>
#include "platform-libs.h"
#include <signal.h>
#include <sys/mman.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/vfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "module-metadata.h"
#include "../../storage-layout.h"
#include "runtime-image-declaration.h"
#include "runtime-image-producer.h"
#include "temporary-source.h"
#include "../../session/module-job.h"

#include "platform-common.h"
#define PRIVATE "/run/minpocket-storage-private"
/* Layout v2: `apps` is read-only except during seeding and admin commands. Runtime state lives on
 * the ext4 `data` partition in a root-only folder and is bind-mounted over the same store paths. */
#define STATE_ROOT MP_DATA_ROOT MP_DATA_SYSTEM "/.apps-state"
#define DATA_TMP MP_DATA_ROOT "/tmp"
static char loop_device[128];
static int admin_lock=-1;
static int system_bundle;
static char archive_sha256[65];
static char cleanup_path[4096];
/* T046 reviewed installs: the archive descriptor opened with the app account's permissions, and the digest the user reviewed. */
static int source_fd=-1;
static char expected_sha256[65];
static int tool(const char *program,char *const argv[])
{
 pid_t pid=fork();if(pid<0)fail("fork");if(!pid){execv(program,argv);_exit(127);}
 int status;while(waitpid(pid,&status,0)<0)if(errno!=EINTR)fail("waitpid");return WIFEXITED(status)?WEXITSTATUS(status):128;
}
static void lock_admin(void)
{directory("/run/minpocket-storage-private",0700);chmod(PRIVATE,0700);admin_lock=open(PRIVATE "/admin.lock",O_RDWR|O_CREAT|O_NOFOLLOW|O_CLOEXEC,0600);if(admin_lock<0||flock(admin_lock,LOCK_EX))fail("Cannot lock application storage");}
static int mounted(const char *where)
{FILE *f=fopen("/proc/self/mounts","r");if(!f)return 0;char device[1024],mountpoint[1024],type[64],options[4096];int yes=0;while(fscanf(f,"%1023s %1023s %63s %4095s %*d %*d\n",device,mountpoint,type,options)==4)if(!strcmp(mountpoint,where)){yes=1;break;}fclose(f);return yes;}
static int store_readonly(void){struct statvfs st;return !statvfs(STORE,&st)&&(st.f_flag&ST_RDONLY);}
static void store_remount(int readonly)
{
 if(mount(NULL,STORE,NULL,MS_REMOUNT|MS_NOSUID|MS_NODEV|MS_NOATIME|(readonly?MS_RDONLY:0),"errors=remount-ro"))
  fail("Remount application storage %s: %s",readonly?"read-only":"read-write",strerror(errno));
}
/* Boot: make `apps` read-only after seeding. Never fail the platform for it (stay read-write). */
static void seal_store_boot(void)
{
 if(store_readonly())return;
 if(mount(NULL,STORE,NULL,MS_REMOUNT|MS_RDONLY|MS_NOSUID|MS_NODEV|MS_NOATIME,"errors=remount-ro"))
  fprintf(stderr,"MinPocket: application storage stays read-write: %s\n",strerror(errno));
}
static void cleanup_staging(void);
/* atexit runs handlers in reverse order: this one was registered after cleanup_staging, so it runs
 * first. Remove staging while still writable, then seal (a later cleanup_staging is a no-op). */
static void seal_store_at_exit(void){cleanup_staging();if(!store_readonly())(void)mount(NULL,STORE,NULL,MS_REMOUNT|MS_RDONLY|MS_NOSUID|MS_NODEV|MS_NOATIME,"errors=remount-ro");}
/* Admin commands (install, rollback, ...) write packages and registry records: read-write for the
 * duration of the command, read-only again when appctl exits (including on failure). */
static void writable_store(void)
{
 static int registered;
 if(!store_readonly())return;
 store_remount(0);
 if(!registered){registered=1;atexit(seal_store_at_exit);}
}
static void ensure_space(uint64_t bytes)
{struct statvfs fs;if(statvfs(STORE,&fs))fail("Application storage unavailable");uint64_t available=(uint64_t)fs.f_bavail*fs.f_frsize;if(available<bytes+32*MIB)fail("Application partition is full; existing applications are unchanged");}
/* `apps` is read-only from boot (2026-12-01). e2fsck runs only when the ext4 superblock says the filesystem was
 * not cleanly unmounted, has recorded errors, or needs journal recovery: the store is sealed read-only after
 * every change, so a normal boot skips it. */
static int ext4_clean(const char *device)
{
 unsigned char sb[1024];int fd=open(device,O_RDONLY|O_CLOEXEC);
 ssize_t n=fd<0?-1:pread(fd,sb,sizeof sb,1024);if(fd>=0)close(fd);
 if(n!=(ssize_t)sizeof sb||sb[0x38]!=0x53||sb[0x39]!=0xEF)return 0;
 unsigned state=(unsigned)sb[0x3A]|(unsigned)sb[0x3B]<<8;
 uint32_t incompat=(uint32_t)sb[0x60]|(uint32_t)sb[0x61]<<8|(uint32_t)sb[0x62]<<16|(uint32_t)sb[0x63]<<24;
 return (state&1)&&!(state&2)&&!(incompat&0x4);
}
static void activate_storage(void)
{
 mp_startup_trace("app_storage_begin");
 uint64_t start=now_ms();struct statfs fs;
 if(access(MP_STORAGE_V3_MARKER,F_OK)||statfs(MP_DATA_ROOT,&fs)||(unsigned long)fs.f_type!=MP_STORAGE_EXT4_MAGIC)
  fail("Expected storage layout v2 (ext4 Data)");
 /* The `apps` partition may already be mounted by the development runtime (dev.c). */
 char device[80];
 if(mp_storage_sd_partition("apps",mp_storage_v3_find("apps"),device,sizeof device))
  fail("Application partition not found");
 snprintf(loop_device,sizeof loop_device,"%s",device);
 directory(STORE,0755);
 mp_startup_trace("app_storage_loop_ready");
 if(!mounted(STORE)){
  if(!ext4_clean(device)){
   char *check[]={"e2fsck","-p",device,NULL};
   mp_startup_trace("app_storage_fsck_begin");
   int rc=tool(MP_SYSTEM_E2FSCK,check);
   mp_startup_trace("app_storage_fsck_end");
   if(rc>1)
    fail("Application filesystem needs repair; Home remains available");
  }
  /* Read-only from boot; boot work that must write opens a short window (main, "mount"). */
  if(mount(device,STORE,"ext4",MS_RDONLY|MS_NOSUID|MS_NODEV|MS_NOATIME,"errors=remount-ro"))
   fail("Mount ext4: %s",strerror(errno));
 }
 mp_startup_trace("app_storage_mount_checked");
 store_ready();
 mp_startup_trace("app_storage_store_ready");
 json_object *report=json_object_new_object();json_object_object_add(report,"version",json_object_new_int(1));json_object_object_add(report,"ready_ms",json_object_new_uint64(now_ms()));json_object_object_add(report,"started_ms",json_object_new_uint64(start));json_object_object_add(report,"loop",json_object_new_string(loop_device));json_object_object_add(report,"ready",json_object_new_boolean(0));json_object_object_add(report,"phase",json_object_new_string("storage"));atomic_json("/run/minpocket-app-platform.json",report);json_object_put(report);
}
static void rm_tree(const char *name)
{
 struct stat st;if(lstat(name,&st))return;if(!S_ISDIR(st.st_mode)){if(unlink(name))fail("Remove staging file");return;}DIR *d=opendir(name);if(!d)fail("Open staging directory");struct dirent *e;while((e=readdir(d)))if(strcmp(e->d_name,".")&&strcmp(e->d_name,"..")){char sub[4096];path(sub,"%s/%s",name,e->d_name);rm_tree(sub);}closedir(d);if(rmdir(name))fail("Remove staging directory");
}
/* Layout v2: move runtime state out of the store once, then bind it back over the same paths. */
static const struct {const char *name;mode_t mode;uid_t owner;} state_dirs[]={
 {"user",0711,0},{"logs",0755,0},{"resume",0700,0},{"vault",0700,0},{"system-network",0700,0},
};
static void activate_state(const char *busybox)
{
 directory(STATE_ROOT,0700);if(chown(STATE_ROOT,0,0)||chmod(STATE_ROOT,0700))fail("Protect application state");
 for(unsigned i=0;i<sizeof state_dirs/sizeof state_dirs[0];i++){
  char source[4096],target[4096];path(source,STATE_ROOT "/%s",state_dirs[i].name);path(target,STORE "/%s",state_dirs[i].name);
  if(mounted(target))continue;
  directory(target,state_dirs[i].mode);
  if(access(source,F_OK)){
   /* First boot on read-only apps: copy the existing state, publish it, then empty the store copy. */
   char staging[4096];path(staging,"%s.importing",source);rm_tree(staging);directory(staging,state_dirs[i].mode);
   pid_t child=fork();if(child<0)fail("Start state migration");
   if(!child){char from[4096];path(from,"%s/.",target);execl(busybox,"busybox","cp","-a",from,staging,(char *)NULL);_exit(127);}
   int status;while(waitpid(child,&status,0)<0)if(errno!=EINTR)fail("Wait for state migration");
   if(!WIFEXITED(status)||WEXITSTATUS(status))fail("Copy application state %s",state_dirs[i].name);
   int fd=open(staging,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(fd<0||syncfs(fd))fail("Sync application state");close(fd);
   if(rename(staging,source))fail("Publish application state %s",state_dirs[i].name);sync_parent(source);
   rm_tree(target);directory(target,state_dirs[i].mode);
  }
  if(chown(source,state_dirs[i].owner,0)||chmod(source,state_dirs[i].mode))fail("Application state permissions");
  if(mount(source,target,NULL,MS_BIND,NULL))fail("Bind application state %s: %s",state_dirs[i].name,strerror(errno));
 }
}
static void activate_tmp(const char *busybox)
{
 /* The /tmp source lives on `data` (STATE_ROOT/tmp) because `apps` is read-only. */
 const char *system_tmp=STATE_ROOT "/tmp";
 if(!mounted("/tmp")){
  /* This directory is private until the bind mount publishes it. Clear it
   * once per boot, before any app can open files there. */
  mp_startup_trace("tmp_clear_begin");rm_tree(system_tmp);mp_startup_trace("tmp_clear_end");
  directory(system_tmp,0700);

  /* Import the old Data scratch directory before replacing it with a bind.
   * Only remove the source after the copy has reached the ext4 filesystem. */
  directory(DATA_TMP,0770);
  mp_startup_trace("tmp_directories_ready");
  int migrate=!mp_tmp_empty_source(DATA_TMP);
  mp_startup_trace(migrate?"tmp_full_migration":"tmp_empty_cutover");
  if(migrate){
  mp_startup_trace("tmp_copy_begin");
  pid_t child=fork();
  if(child<0)fail("Start temporary file migration");
  if(!child){
   execl(busybox,"busybox","cp","-a",DATA_TMP "/.",system_tmp,(char *)NULL);
   _exit(127);
  }
  int status;
#if MP_STARTUP_DIAGNOSTICS
  struct rusage copied={0};
  while(wait4(child,&status,0,&copied)<0)if(errno!=EINTR)fail("Wait for temporary file migration");
  char usage_phase[192];
  int usage_length=snprintf(usage_phase,sizeof usage_phase,"tmp_copy_usage user_us=%llu system_us=%llu maxrss_kib=%ld",
   (unsigned long long)copied.ru_utime.tv_sec*1000000+(unsigned long long)copied.ru_utime.tv_usec,
   (unsigned long long)copied.ru_stime.tv_sec*1000000+(unsigned long long)copied.ru_stime.tv_usec,copied.ru_maxrss);
  if(usage_length>0&&(size_t)usage_length<sizeof usage_phase)mp_startup_trace(usage_phase);
#else
  while(waitpid(child,&status,0)<0)if(errno!=EINTR)fail("Wait for temporary file migration");
#endif
  mp_startup_trace("tmp_copy_end");
  if(!WIFEXITED(status)||WEXITSTATUS(status))fail("Import Data temporary files");
  }
  if(chown(system_tmp,0,0)||chmod(system_tmp,01777))fail("Set system /tmp permissions");
  if(migrate){
  mp_startup_trace("tmp_sync_begin");
  int fd=open(system_tmp,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
  if(fd<0||syncfs(fd))fail("Sync the ext4 temporary directory");
  close(fd);
  mp_startup_trace("tmp_sync_end");
  }
  mp_startup_trace("tmp_system_bind_begin");
  if(mount(system_tmp,"/tmp",NULL,MS_BIND,NULL))fail("Mount system /tmp: %s",strerror(errno));
  mp_startup_trace("tmp_system_bind_end");
 }
 struct stat source,tmp;
 if(stat(system_tmp,&source)||stat("/tmp",&tmp)||tmp.st_dev!=source.st_dev||tmp.st_ino!=source.st_ino)
  fail("System /tmp is mounted from an unexpected source");

 if(!mounted(DATA_TMP)){
  mp_startup_trace("tmp_data_bind_begin");
  rm_tree(DATA_TMP);
  directory(DATA_TMP,0770);
  if(mount(system_tmp,DATA_TMP,NULL,MS_BIND,NULL))fail("Mount Data/tmp: %s",strerror(errno));
  mp_startup_trace("tmp_data_bind_end");
 }
 if(stat(DATA_TMP,&tmp)||tmp.st_dev!=source.st_dev||tmp.st_ino!=source.st_ino)
  fail("Data/tmp is mounted from an unexpected source");
 mp_startup_trace("tmp_identity_ready");
}
static void cleanup_staging(void)
{if(cleanup_path[0]){char saved[4096];path(saved,"%s",cleanup_path);cleanup_path[0]=0;rm_tree(saved);}}
static uint64_t zip_extract(const char *archive_name,const char *dest,int extract)
{
 struct archive *a=archive_read_new();archive_read_support_format_zip(a);archive_read_support_filter_none(a);if(archive_read_open_filename(a,archive_name,65536)!=ARCHIVE_OK)fail("Open ZIP: %s",archive_error_string(a));struct archive *disk=NULL;
 if(extract){disk=archive_write_disk_new();archive_write_disk_set_options(disk,ARCHIVE_EXTRACT_TIME|ARCHIVE_EXTRACT_PERM|ARCHIVE_EXTRACT_SECURE_SYMLINKS|ARCHIVE_EXTRACT_SECURE_NODOTDOT|ARCHIVE_EXTRACT_SECURE_NOABSOLUTEPATHS);if(chdir(dest))fail("Enter staging directory");}
 char **names=calloc(16384,sizeof *names);if(!names)fail("Out of memory");unsigned count=0;uint64_t total=0;struct archive_entry *entry;int rc;
 while((rc=archive_read_next_header(a,&entry))==ARCHIVE_OK){
  const char *name=archive_entry_pathname(entry);char normalized[4096];path(normalized,"%s",name?name:"");size_t len=strlen(normalized);while(len&&normalized[len-1]=='/')normalized[--len]=0;
  if(!relative(normalized,0)||archive_entry_hardlink(entry)||archive_entry_is_encrypted(entry)>0||count==16384)fail("Unsafe or excessive ZIP entry");
  for(unsigned i=0;i<count;i++)if(!strcmp(names[i],normalized))fail("Duplicate ZIP entry");names[count++]=strdup(normalized);
  mode_t kind=archive_entry_filetype(entry);if(kind!=AE_IFREG&&kind!=AE_IFDIR&&kind!=AE_IFLNK)fail("Unsupported ZIP file type");
  la_int64_t size=archive_entry_size(entry);if(size<0||(uint64_t)size>MAX_EXPANDED-total)fail("ZIP exceeds 2 GiB expanded limit");total+=(uint64_t)size;
  if(kind==AE_IFLNK){const char *link=archive_entry_symlink(entry);if(!link||!*link||*link=='/'||strchr(link,'\\'))fail("Unsafe symbolic link");int depth=0;for(const char *p=normalized;*p;p++)if(*p=='/')depth++;char *parts=strdup(link),*save;for(char *p=strtok_r(parts,"/",&save);p;p=strtok_r(NULL,"/",&save)){if(!strcmp(p,"..")){if(--depth<0)fail("Escaping symbolic link");}else if(strcmp(p,"."))depth++;}free(parts);}
  if(extract){archive_entry_set_pathname(entry,normalized);archive_entry_set_uid(entry,0);archive_entry_set_gid(entry,0);archive_entry_set_perm(entry,kind==AE_IFDIR?0755:(archive_entry_perm(entry)&0111)?0755:0644);if(archive_write_header(disk,entry)!=ARCHIVE_OK)fail("Extract ZIP header: %s",archive_error_string(disk));
   const void *data;size_t bytes;la_int64_t offset;uint64_t actual=0;while((rc=archive_read_data_block(a,&data,&bytes,&offset))==ARCHIVE_OK){if(offset<0||actual+bytes>(uint64_t)size||(uint64_t)offset+bytes>(uint64_t)size)fail("ZIP data exceeds declared size");actual+=bytes;if(archive_write_data_block(disk,data,bytes,offset)!=ARCHIVE_OK)fail("Extract ZIP data: %s",archive_error_string(disk));}if(rc!=ARCHIVE_EOF||archive_write_finish_entry(disk)!=ARCHIVE_OK)fail("Incomplete ZIP data");
  }else if(archive_read_data_skip(a)!=ARCHIVE_OK)fail("Incomplete ZIP");
 }
 if(rc!=ARCHIVE_EOF||!count)fail("Invalid ZIP");for(unsigned i=0;i<count;i++)free(names[i]);free(names);archive_read_free(a);if(disk)archive_write_free(disk);if(extract&&chdir("/"))fail("Leave staging");return total;
}
static void native_entry(const char *name,json_object *manifest)
{
 int fd=open(name,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);char line[256]={0};ssize_t got=fd<0?-1:pread(fd,line,sizeof line-1,0);
 if(got>=2&&line[0]=='#'&&line[1]=='!'){char *p=line+2;while(*p==' '||*p=='\t')p++;char *end=p;while(*end&&!isspace((unsigned char)*end))end++;*end=0;json_object *requires=field(manifest,"requires",json_type_object,1),*shell=field(requires,"shell",json_type_int,0);if(strcmp(p,"/bin/sh")||!shell||json_object_get_int(shell)!=1)fail("Shebang requires /bin/sh and the declared shell runtime");close(fd);return;}
 Elf64_Ehdr header;
 if(fd<0||pread(fd,&header,sizeof header,0)!=sizeof header||memcmp(header.e_ident,"\177ELF\2\1",6)||header.e_machine!=EM_AARCH64||(header.e_type!=ET_EXEC&&header.e_type!=ET_DYN)||header.e_phentsize!=sizeof(Elf64_Phdr)||header.e_phnum>256)fail("Entry must be an AArch64 ELF or declare an interpreter");
 for(unsigned i=0;i<header.e_phnum;i++){Elf64_Phdr ph;if(pread(fd,&ph,sizeof ph,(off_t)header.e_phoff+(off_t)i*sizeof ph)!=sizeof ph)fail("Invalid ELF program headers");if(ph.p_type==PT_INTERP){char interpreter[256];if(ph.p_filesz<2||ph.p_filesz>sizeof interpreter||pread(fd,interpreter,(size_t)ph.p_filesz,(off_t)ph.p_offset)!=(ssize_t)ph.p_filesz||interpreter[ph.p_filesz-1]||strcmp(interpreter,"/lib/ld-musl-aarch64.so.1"))fail("Native entry requires the MinPocket musl loader");}}
 close(fd);
}
static json_object *manifest_validate(const char *root,int runtime)
{
 char file[4096];path(file,"%s/%s",root,runtime?"runtime.json":"manifest.json");json_object *m=read_json(file);
 keys(m,runtime?"|format||id||abi||release||requires||commands||libraries|":"|format||id||name||version||target||kind||icon||banner||entry||requires||background||integration||restart||activation||color||extensions||runtime_minimums||startup_cache||runtime_images||modules||worker|");
 if(json_object_get_int(field(m,"format",json_type_int,1))!=1)fail("Unsupported manifest format");const char *id=string(m,"id",1);size_t id_length=strlen(id);if(!token(id,40)||id_length<3||!isalnum((unsigned char)id[0])||!isalnum((unsigned char)id[id_length-1])||!strcmp(id,"home")||((!strcmp(id,"tasks")||!strcmp(id,MP_SCRAPER_LEGACY_APP_ID)||(!strcmp(id,"test-emulator")||!strcmp(id,"test-emulator2")||!strcmp(id,"test-worker")))&&!system_bundle)||!strcmp(id,"system")||!strncmp(id,"system.",7)||!strncmp(id,"minpocket.",10))fail("Invalid or reserved ID (initial implementation limit: 40 characters)");
 if(runtime){if(json_object_get_int(field(m,"abi",json_type_int,1))!=1||!token(string(m,"release",1),64))fail("Unsupported runtime ABI/release");json_object *commands=field(m,"commands",json_type_object,0);if(commands){json_object_object_foreach(commands,key,v){char real[4096];if((strcmp(key,"[")&&!token(key,64))||!json_object_is_type(v,json_type_string))fail("Invalid runtime command");regular_inside(root,json_object_get_string(v),0,real);}}return m;}
 const char *name=string(m,"name",1),*version=string(m,"version",1),*kind=string(m,"kind",1);if(!*name||strlen(name)>79||strchr(name,'\n')||strchr(name,'\r')||!version_string(version))fail("Invalid app name/version");if(strcmp(string(m,"target",1),"minpocket-aarch64-musl-v1"))fail("Unsupported CPU/libc target");if(strcmp(kind,"cli")&&strcmp(kind,"service")&&strcmp(kind,"ui")&&strcmp(kind,"emulator"))fail("Unsupported application kind");
 int module_root=open(root,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
 int module_error=module_root<0?errno:mp_module_validate_files(module_root,m)?errno:0;
 int image_error=module_root<0?errno:mp_image_validate_files(module_root,m)?errno:0;
 if(module_root>=0)close(module_root);
 if(module_error)fail("Invalid optional module: %s",strerror(module_error));
 if(image_error)fail("Invalid optional runtime image: %s",strerror(image_error));
 json_object *startup=field(m,"startup_cache",json_type_object,0);
 if(startup){
  keys(startup,"|path||files|");json_object *hashes=field(startup,"files",json_type_object,1);
  char real[4096];regular_inside(root,string(startup,"path",1),0,real);int fd=open(real,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
  struct mp_startup_header h;struct stat st;
  int valid=fd>=0&&!fstat(fd,&st)&&S_ISREG(st.st_mode)&&pread(fd,&h,sizeof h,0)==sizeof h&&
   !mp_startup_header_valid(&h)&&(uint64_t)st.st_size==h.bytes&&!strcmp(h.app,id)&&!strcmp(h.release,version);
  if(fd>=0)close(fd);if(!valid)fail("Invalid application startup capsule");
  if((unsigned)json_object_object_length(hashes)!=h.count)fail("Startup capsule digest count");
  for(unsigned i=0;i<h.count;i++){
   const char *digest=string(hashes,h.files[i].name,1);
   if(strlen(digest)!=64||strspn(digest,"0123456789abcdef")!=64)fail("Invalid startup file digest");
  }
 }
 int service=!strcmp(kind,"service");
 int graphical=!strcmp(kind,"ui")||!strcmp(kind,"emulator");
 json_object *integration=field(m,"integration",json_type_object,0);const char *display=NULL;
 if(integration){keys(integration,"|display||audio||tray||events||watch||schedule||library_read||background_audio||direct_av||resident|");display=string(integration,"display",0);const char *audio=string(integration,"audio",0);field(integration,"tray",json_type_boolean,0);field(integration,"events",json_type_boolean,0);field(integration,"watch",json_type_boolean,0);field(integration,"schedule",json_type_boolean,0);field(integration,"library_read",json_type_boolean,0);field(integration,"background_audio",json_type_boolean,0);if((display&&strcmp(display,"none")&&strcmp(display,"minpocket-v1")&&strcmp(display,"sdl2-v1"))||(audio&&strcmp(audio,"none")&&strcmp(audio,"minpocket-v1")))fail("Unsupported integration backend");}
 /* sdl2-v1: an SDL2 app presents through the sdl2 runtime's MinPocket video/audio backend, which speaks the
  * same session protocol as minpocket-v1. Ordinary UI apps only: no service display, emulator or direct AV. */
 int native_display=display&&!strcmp(display,"minpocket-v1"),sdl_display=display&&!strcmp(display,"sdl2-v1");
 int has_display=native_display||sdl_display;
 if(sdl_display&&strcmp(kind,"ui"))fail("sdl2-v1 display is available to ui apps only");
 int resident=integration&&json_object_get_boolean(field(integration,"resident",json_type_boolean,0));
 if(resident&&(strcmp(kind,"emulator")||!json_object_get_boolean(field(m,"background",json_type_boolean,0))||!json_object_get_boolean(field(integration,"direct_av",json_type_boolean,0))))fail("Resident lifecycle requires background direct-AV emulator");
 if(integration&&json_object_get_boolean(field(integration,"direct_av",json_type_boolean,0))&&
    (!mp_app_policy_allows("direct-av",id)||strcmp(kind,"emulator")||!native_display))
    fail("Direct AV requires an emulator the OS policy grants direct-av");

 if((graphical&&!has_display)||(!graphical&&!service&&has_display))fail("UI/emulator requires minpocket-v1 or sdl2-v1 display; CLI requires none");
 if(service&&has_display&&!json_object_get_boolean(field(integration,"tray",json_type_boolean,0)))fail("Service display requires tray integration");
 const char *art_fields[]={"icon","banner"};
 for(unsigned j=0;j<2;j++){
  const char *art=string(m,art_fields[j],0);
  if(!art)continue;
  char real[4096];struct stat st;
  if(strlen(art)>127)fail("App artwork path too long");
  regular_inside(root,art,0,real);
  if(stat(real,&st)||st.st_size>512*1024)fail("App artwork exceeds 512 KiB");
 }

 json_object *background=field(m,"background",json_type_boolean,0);if((!strcmp(kind,"service")||(integration&&json_object_get_boolean(field(integration,"schedule",json_type_boolean,0))))&&(!background||!json_object_get_boolean(background)))fail("Service or scheduling requires background=true");
 const char *restart=string(m,"restart",0);if(restart&&strcmp(restart,"never")&&strcmp(restart,"on-failure"))fail("Invalid restart policy");
 if(restart&&!strcmp(restart,"on-failure")&&(!background||!json_object_get_boolean(background)))fail("Restart requires background=true");
 if(integration&&json_object_get_boolean(field(integration,"background_audio",json_type_boolean,0))){const char *audio=string(integration,"audio",0);if(!background||!json_object_get_boolean(background)||!audio||strcmp(audio,"minpocket-v1"))fail("Background audio requires background and audio integration");}
 const char *color=string(m,"color",0);if(color&&(strlen(color)!=7||*color!='#'||strspn(color+1,"0123456789abcdefABCDEF")!=6))fail("Invalid icon color");
 json_object *activation=field(m,"activation",json_type_object,0);if(activation){keys(activation,"|interval_seconds||daily||on_event|");json_object *interval=field(activation,"interval_seconds",json_type_int,0);const char *daily=string(activation,"daily",0),*event=string(activation,"on_event",0);if(interval&&(json_object_get_int64(interval)<60||json_object_get_int64(interval)>86400))fail("Invalid activation interval");
 if(daily){unsigned h,minute;char tail;if(strlen(daily)!=5||sscanf(daily,"%2u:%2u%c",&h,&minute,&tail)!=2||h>23||minute>59)fail("Invalid daily activation");}
 if(event&&(!*event||strlen(event)>63||strspn(event,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-")!=strlen(event)))fail("Invalid activation topic");
 if((interval||daily||event)&&(!background||!json_object_get_boolean(background)))fail("Activation requires background=true");
 if((interval||daily)&&(!integration||!json_object_get_boolean(field(integration,"schedule",json_type_boolean,0))))fail("Timed activation requires schedule integration");
 if(event&&(!integration||!json_object_get_boolean(field(integration,"events",json_type_boolean,0))))fail("Event activation requires events integration");}
 const char *worker=string(m,"worker",0);if(worker){char resolved[4096];regular_inside(root,worker,0,resolved);if(chmod(resolved,0755))fail("Set worker mode");}
 json_object *entry=field(m,"entry",json_type_object,1);keys(entry,"|path||args||cwd||interpreter|");char real[4096];regular_inside(root,string(entry,"path",1),0,real);const char *cwd=string(entry,"cwd",0);if(cwd)regular_inside(root,cwd,1,real);
 if(!string(entry,"interpreter",0)){regular_inside(root,string(entry,"path",1),0,real);native_entry(real,m);}
 json_object *requires=field(m,"requires",json_type_object,1);if(json_object_get_int(field(requires,"base",json_type_int,1))!=1)fail("Unsupported base ABI");if(native_display&&json_object_get_int(field(requires,"minpocket-sdk",json_type_int,1))!=1)fail("GUI requires minpocket-sdk ABI 1");if(sdl_display&&json_object_get_int(field(requires,"sdl2",json_type_int,1))!=1)fail("sdl2-v1 display requires sdl2 ABI 1");json_object_object_foreach(requires,runtime_id,abi){if(!token(runtime_id,40)||!json_object_is_type(abi,json_type_int)||json_object_get_int(abi)!=1)fail("Invalid runtime requirement");}
 json_object *minimums=field(m,"runtime_minimums",json_type_object,0);
 if(minimums){
  json_object_object_foreach(minimums,runtime_id,release){
   json_object *abi=NULL;
   if(!strcmp(runtime_id,"base")||!json_object_object_get_ex(requires,runtime_id,&abi)||
      !json_object_is_type(release,json_type_string)||
      (int)strlen(json_object_get_string(release))!=json_object_get_string_len(release)||
      !token(json_object_get_string(release),64))fail("Invalid runtime minimum for %s",runtime_id);
  }
 }
 json_object *args=field(entry,"args",json_type_array,0);if(args){if(json_object_array_length(args)>128)fail("Too many arguments");for(size_t i=0;i<json_object_array_length(args);i++){json_object *a=json_object_array_get_idx(args,i);if(!json_object_is_type(a,json_type_string)||json_object_get_string_len(a)>4096||(int)strlen(json_object_get_string(a))!=json_object_get_string_len(a))fail("Invalid argument");}}
 return m;
}
static void pin_runtime(json_object *lock,const char *id,json_object *record)
{
 json_object *previous=NULL;if(json_object_object_get_ex(lock,id,&previous)){if(strcmp(string(previous,"root",1),string(record,"root",1)))fail("Conflicting runtime releases for %s",id);return;}
 json_object *pin=json_object_new_object();const char *fields[]={"id","version","root","sha256"};for(unsigned i=0;i<4;i++)json_object_object_add(pin,fields[i],json_object_new_string(string(record,fields[i],1)));json_object_object_add(lock,id,pin);
}
static json_object *resolve(json_object *m)
{
 json_object *requires=field(m,"requires",json_type_object,1),*lock=json_object_new_object();json_object *base=field(requires,"base",json_type_int,1);if(json_object_get_int(base)!=1)fail("Unsupported base runtime");
 json_object *minimums=field(m,"runtime_minimums",json_type_object,0);
 json_object_object_foreach(requires,id,abi){
  if(!token(id,40)||!json_object_is_type(abi,json_type_int)||json_object_get_int(abi)!=1)fail("Unsupported runtime request");
  if(!strcmp(id,"base"))continue;
  char p[4096];path(p,STORE "/registry/runtime-%s.json",id);
  const char *minimum=minimums?string(minimums,id,0):NULL;
  if(minimum&&access(p,F_OK)&&errno==ENOENT)fail("Install %s %s or newer first",id,minimum);
  json_object *r=read_json(p);
  if(minimum&&strverscmp(string(r,"version",1),minimum)<0)
   fail("Install %s %s or newer first",id,minimum);
  json_object *transitive=field(r,"requires",json_type_object,1);
  json_object_object_foreach(transitive,dep,release){pin_runtime(lock,dep,release);}
  pin_runtime(lock,id,r);json_object_put(r);
 }
 return lock;
}
static void copy_file(const char *from,const char *to)
{int in=source_fd>=0?fcntl(source_fd,F_DUPFD_CLOEXEC,3):open(from,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(in>=0&&source_fd>=0&&lseek(in,0,SEEK_SET))fail("Rewind archive");int out=open(to,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);struct stat st;if(in<0||out<0||fstat(in,&st)||!S_ISREG(st.st_mode)||(st.st_size<0||(uint64_t)st.st_size>MAX_EXPANDED))fail("Invalid package archive");char bytes[65536];ssize_t n;mbedtls_sha256_context hash;mbedtls_sha256_init(&hash);if(mbedtls_sha256_starts(&hash,0))fail("SHA-256 init");while((n=read(in,bytes,sizeof bytes))>0){full_write(out,bytes,(size_t)n);if(mbedtls_sha256_update(&hash,(unsigned char *)bytes,(size_t)n))fail("SHA-256 update");}unsigned char digest[32];if(mbedtls_sha256_finish(&hash,digest))fail("SHA-256 finish");mbedtls_sha256_free(&hash);for(unsigned i=0;i<32;i++)snprintf(archive_sha256+2*i,3,"%02x",digest[i]);if(n<0||fsync(out))fail("Copy archive");close(in);close(out);}
static void publish_catalog_art(FILE *record,const char *directory,const char *root,
                                const char *field_name,const char *asset)
{
 if(!asset)return;
 mp_startup_trace_file("catalog_art_begin",0,field_name,0);
 char source[4096],target[4096],next[4096];
 regular_inside(root,asset,0,source);
 path(target,"%s/%s.mps",directory,field_name);
 path(next,"%s.tmp-%ld",target,(long)getpid());
 int in=open(source,O_RDONLY|O_CLOEXEC);
 int out=open(next,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0644);
 if(in<0||out<0)fail("Open catalog artwork");
 char data[16384];ssize_t n;
 while((n=read(in,data,sizeof data))>0)full_write(out,data,(size_t)n);
 if(n<0||fsync(out)||close(out)||rename(next,target))fail("Publish catalog artwork");
 close(in);
 fprintf(record,"%s=%s.mps\n",field_name,field_name);
 mp_startup_trace_file("catalog_art_end",0,field_name,0);
}
static void publish_catalog(json_object *m)
{
 mp_startup_trace("catalog_enter");
 const char *id=string(m,"id",1);char dir[4096],file[4096],temp[4096];path(dir,STORE "/catalog/%s.entry",id);directory(dir,0755);path(file,"%s/record",dir);
 mp_startup_trace("catalog_directory_end");mp_startup_trace("catalog_fingerprint_begin");
 char marker[4096],fingerprint[65],previous[65]={0};unsigned char digest[32];const char *encoded=json_object_to_json_string_ext(m,JSON_C_TO_STRING_PLAIN);if(mbedtls_sha256((const unsigned char *)encoded,strlen(encoded),digest,0))fail("Catalog fingerprint");for(unsigned i=0;i<32;i++)snprintf(fingerprint+i*2,3,"%02x",digest[i]);mp_startup_trace("catalog_fingerprint_end");mp_startup_trace("catalog_marker_begin");path(marker,"%s/.manifest-sha256",dir);int mark=open(marker,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);ssize_t got=mark<0?-1:read(mark,previous,sizeof previous);if(mark>=0)close(mark);mp_startup_trace("catalog_marker_end");
 const char *icon=string(m,"icon",0),*banner=string(m,"banner",0);
 char icon_path[4096],banner_path[4096];
 path(icon_path,"%s/icon.mps",dir);path(banner_path,"%s/banner.mps",dir);
 if(got==64&&!memcmp(previous,fingerprint,64)&&!access(file,R_OK)&&
    (!icon||!access(icon_path,R_OK))&&(!banner||!access(banner_path,R_OK))){mp_startup_trace("catalog_reused");return;}
 mp_startup_trace("catalog_publish_begin");
 path(temp,"%s.tmp-%ld",file,(long)getpid());FILE *f=fopen(temp,"wx");if(!f)fail("Catalog staging");json_object *bg=field(m,"background",json_type_boolean,0);
 fprintf(f,"id=%s\nname=%s\nversion=%s\nformat=1\narchitecture=aarch64\nentry=managed:app\nkind=%s\nbackground=%s\n",id,string(m,"name",1),string(m,"version",1),string(m,"kind",1),bg&&json_object_get_boolean(bg)?"yes":"no");
 json_object *integration=field(m,"integration",json_type_object,0);if(integration){fprintf(f,"permissions=");int comma=0;const char *names[]={"tray","events","audio","watch","schedule","library_read"};for(unsigned j=0;j<6;j++){json_object *v=NULL;if(j!=2)v=field(integration,names[j],json_type_boolean,0);const char *a=j==2?string(integration,"audio",0):NULL;int enabled=j==2?(a&&!strcmp(a,"minpocket-v1")):json_object_get_boolean(v);if(enabled){fprintf(f,"%s%s",comma?",":"",j==5?"library-read":names[j]);comma=1;}}fprintf(f,"\n");}
 const char *display=integration?string(integration,"display",0):NULL;
 if(integration&&json_object_get_boolean(field(integration,"direct_av",json_type_boolean,0)))fprintf(f,"direct_av=yes\n");
 if(!strcmp(string(m,"kind",1),"service")&&display&&!strcmp(display,"minpocket-v1"))fprintf(f,"service_display=yes\n");
 const char *restart=string(m,"restart",0),*color=string(m,"color",0);if(restart)fprintf(f,"restart=%s\n",restart);if(color)fprintf(f,"color=%s\n",color);
 if(integration&&json_object_get_boolean(field(integration,"background_audio",json_type_boolean,0)))fprintf(f,"background_audio=yes\n");
 if(integration&&json_object_get_boolean(field(integration,"resident",json_type_boolean,0)))fprintf(f,"resident=yes\n");
 json_object *activation=field(m,"activation",json_type_object,0);if(activation){json_object *interval=field(activation,"interval_seconds",json_type_int,0);const char *daily=string(activation,"daily",0),*event=string(activation,"on_event",0);if(interval)fprintf(f,"interval_seconds=%d\n",json_object_get_int(interval));if(daily)fprintf(f,"daily=%s\n",daily);if(event)fprintf(f,"on_event=%s\n",event);}
 char root[4096];path(root,STORE "/installed/%s/%s",id,string(m,"version",1));
 publish_catalog_art(f,dir,root,"icon",icon);
 publish_catalog_art(f,dir,root,"banner",banner);
 if(fflush(f)||fsync(fileno(f))||fclose(f)||rename(temp,file))fail("Publish catalog");sync_parent(file);path(temp,"%s.tmp-%ld",marker,(long)getpid());int saved=open(temp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);if(saved<0)fail("Catalog marker");full_write(saved,fingerprint,64);if(fsync(saved)||close(saved)||rename(temp,marker))fail("Catalog marker publication");sync_parent(marker);
 mp_startup_trace("catalog_publish_end");
}

/* Optional acceleration cache. The installed archive remains authoritative. */
static void publish_startup_cache(const char *root,json_object *manifest)
{
 json_object *startup=field(manifest,"startup_cache",json_type_object,0);if(!startup)return;
 const char *relative=string(startup,"path",1);
 const char *id=string(manifest,"id",1),*release=string(manifest,"version",1);
 char source[4096],name[4096],temp[128];regular_inside(root,relative,0,source);
 const char cache[]=MP_DATA_ROOT MP_DATA_CACHE "/Resume";
 if(mkdir(cache,0770)&&errno!=EEXIST)return;
 int dir=open(cache,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(dir<0)return;
 snprintf(temp,sizeof temp,".publish-%ld",(long)getpid());
 int in=open(source,O_RDONLY|O_NOFOLLOW|O_CLOEXEC),out=openat(dir,temp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
 int error=in<0||out<0;unsigned char buffer[65536];ssize_t n=0;
 while(!error){
  n=read(in,buffer,sizeof buffer);if(n<0&&errno==EINTR)continue;if(n<0){error=1;break;}if(!n)break;
  size_t at=0;while(at<(size_t)n){ssize_t written=write(out,buffer+at,(size_t)n-at);if(written<0&&errno==EINTR)continue;if(written<=0){error=1;break;}at+=(size_t)written;}
 }
 if(in>=0)close(in);if(out>=0){if(!error&&fsync(out))error=1;if(close(out))error=1;}
 path(name,"%s@%s.mpsc",id,release);
 if(!error&&renameat(dir,temp,dir,name))error=1;if(!error&&fsync(dir))error=1;
 if(error){unlinkat(dir,temp,0);fprintf(stderr,"MinPocket: Optional startup cache unavailable; installed files remain active.\n");}
 close(dir);
}
/* Store policy (owner decision 2026-12-01): every app keeps its active version and at most one fallback (the
 * rollback record). Other installed versions, their history records, and store runtime releases that no kept
 * record pins are removed. Runs after every install/rollback and once when this policy first applies. */
#define STORE_POLICY_STAMP STORE "/registry/store-policy.stamp"
struct kept_roots {char *roots[256];unsigned count;};
static void keep_root(struct kept_roots *kept,const char *root)
{for(unsigned i=0;i<kept->count;i++)if(!strcmp(kept->roots[i],root))return;if(kept->count==256)fail("Too many kept store roots");kept->roots[kept->count++]=strdup(root);}
static int root_kept(const struct kept_roots *kept,const char *root)
{for(unsigned i=0;i<kept->count;i++)if(!strcmp(kept->roots[i],root))return 1;return 0;}
/* Versions a running process still uses (its executable, working directory or a mapped file is under ROOT),
 * e.g. an app's idle warm service, are not pruned: removing them would delete files from under a live process.
 * They are recorded in PRUNE_PENDING and removed by the next prune: the next install or rollback, or the
 * write window of the next boot (boot_writes_needed), when no process of the old version can exist. */
#define PRUNE_PENDING STORE "/registry/prune-pending"
static int prune_skipped;
static int root_in_use(const char *root)
{
 size_t n=strlen(root);int used=0;DIR *proc=opendir("/proc");if(!proc)return 0;struct dirent *e;
 while(!used&&(e=readdir(proc))){
  if(e->d_name[0]<'1'||e->d_name[0]>'9')continue;
  static const char *const links[]={"exe","cwd"};char item[300],target[4096];
  for(unsigned i=0;i<2&&!used;i++){
   snprintf(item,sizeof item,"/proc/%s/%s",e->d_name,links[i]);ssize_t k=readlink(item,target,sizeof target-1);
   if(k>0){target[k]=0;if(!strncmp(target,root,n)&&(target[n]=='/'||!target[n]||target[n]==' '))used=1;}
  }
  if(used)break;
  snprintf(item,sizeof item,"/proc/%s/maps",e->d_name);FILE *maps=fopen(item,"re");if(!maps)continue;char line[4352];
  while(fgets(line,sizeof line,maps)){char *file=strchr(line,'/');if(file&&!strncmp(file,root,n)&&(file[n]=='/'||file[n]=='\n'||file[n]==' ')){used=1;break;}}
  fclose(maps);
 }
 closedir(proc);return used;
}
/* Runtime-image generations (T046): the producer holds LOCK_SH on every data/tree backing until the last
 * consumer of its mapper closes; a loop/dm-verity user is invisible in /proc maps. Before removing a superseded
 * version, take LOCK_EX|LOCK_NB on each backing its history manifest declares (all profiles) and keep the locks
 * until the files are unlinked, so no producer can start on them meanwhile. Returns 1 when one is busy. */
struct generation_locks {int fds[512];unsigned count;};
static void release_generation(struct generation_locks *locks)
{for(unsigned i=0;i<locks->count;i++)close(locks->fds[i]);locks->count=0;}
static int lock_generation(const char *root,const char *record,struct generation_locks *locks)
{
 locks->count=0;if(access(record,F_OK))return 0;
 json_object *r=read_json(record),*m=field(r,"manifest",json_type_object,0);
 json_object *images=m?field(m,"runtime_images",json_type_object,0):NULL,*profiles=images?field(images,"profiles",json_type_object,0):NULL;
 int busy=0,dir=profiles?open(root,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC):-1;
 if(profiles&&dir>=0){
  json_object_object_foreach(profiles,name,profile){
   (void)name;json_object *list=json_object_is_type(profile,json_type_object)?field(profile,"images",json_type_array,0):NULL;
   for(size_t i=0;!busy&&list&&i<json_object_array_length(list);i++){
    json_object *image=json_object_array_get_idx(list,i);if(!json_object_is_type(image,json_type_object))continue;
    const char *names[2]={string(image,"data",0),string(image,"tree",0)};
    for(unsigned k=0;k<2&&!busy;k++){
     if(!names[k]||!relative(names[k],0)||locks->count==sizeof locks->fds/sizeof locks->fds[0])continue;
     int fd=openat(dir,names[k],O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);if(fd<0)continue;
     if(flock(fd,LOCK_EX|LOCK_NB)){busy=errno==EWOULDBLOCK;close(fd);if(!busy)fail("Lock runtime image backing: %s",strerror(errno));continue;}
     locks->fds[locks->count++]=fd;
    }
   }
   if(busy)break;
  }
 }
 if(dir>=0)close(dir);json_object_put(r);
 if(busy)release_generation(locks);
 return busy;
}
static void prune_tree(const struct kept_roots *kept,const char *kind,const char *history)
{
 char top[4096];path(top,STORE "/%s",kind);DIR *ids=opendir(top);if(!ids)return;struct dirent *e;
 while((e=readdir(ids))){
  if(!token(e->d_name,40))continue;
  char versions[4096];path(versions,"%s/%s%s",top,e->d_name,strcmp(kind,"runtimes")?"":"/1");DIR *d=opendir(versions);if(!d)continue;struct dirent *v;
  while((v=readdir(d))){
   if(!strcmp(v->d_name,".")||!strcmp(v->d_name,".."))continue;
   char root[4096],record[4096];path(root,"%s/%s",versions,v->d_name);if(root_kept(kept,root))continue;
   path(record,STORE "/registry/%s%s-%s.json",history,e->d_name,v->d_name);
   struct generation_locks locks;
   if(root_in_use(root)||lock_generation(root,record,&locks)){prune_skipped=1;fprintf(stderr,"MinPocket: kept superseded %s %s %s until its running process exits\n",kind,e->d_name,v->d_name);continue;}
   rm_tree(root);release_generation(&locks);if(unlink(record)&&errno!=ENOENT)fail("Remove superseded history record");
   fprintf(stderr,"MinPocket: removed superseded %s %s %s\n",kind,e->d_name,v->d_name);
  }
  closedir(d);
  /* An app whose last version is gone (a retired, renamed app) leaves no empty folder; rmdir only removes it empty. */
  if(strcmp(kind,"runtimes")&&rmdir(versions)&&errno!=ENOTEMPTY&&errno!=EEXIST&&errno!=EBUSY)fail("Remove empty app folder %s",e->d_name);
 }
 closedir(ids);
}
/* Store writes hold the admin lock, so any staging entry other than this run's own work folder was left by an
 * interrupted install (power loss, kill). Clear it in the same write window. */
static void clear_stale_staging(void)
{
 DIR *d=opendir(STORE "/staging");if(!d){if(errno==ENOENT)return;fail("Open staging");}
 struct dirent *e;
 while((e=readdir(d))){
  if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;
  char entry[4096];path(entry,STORE "/staging/%s",e->d_name);
  if(cleanup_path[0]&&!strcmp(entry,cleanup_path))continue;
  rm_tree(entry);
 }
 closedir(d);
}
static void store_prune(void)
{
 clear_stale_staging();
 struct kept_roots kept={{0},0};DIR *registry=opendir(STORE "/registry");if(!registry)fail("Open installed registry");struct dirent *e;
 while((e=readdir(registry))){
  size_t n=strlen(e->d_name);if(n<6||strcmp(e->d_name+n-5,".json")||!strncmp(e->d_name,"history-",8)||!strncmp(e->d_name,"trial-",6))continue;
  char file[4096];path(file,STORE "/registry/%s",e->d_name);json_object *r=read_json(file),*requires=field(r,"requires",json_type_object,0);
  keep_root(&kept,string(r,"root",1));
  if(requires){json_object_object_foreach(requires,id,pin){(void)id;keep_root(&kept,string(pin,"root",1));}}
  json_object_put(r);
 }
 closedir(registry);
 prune_skipped=0;
 prune_tree(&kept,"installed","history-app-");
 prune_tree(&kept,"runtimes","history-runtime-");
 for(unsigned i=0;i<kept.count;i++)free(kept.roots[i]);
 if(prune_skipped){int pending=open(PRUNE_PENDING,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0644);if(pending<0||close(pending))fail("Record pending prune");}
 else if(unlink(PRUNE_PENDING)&&errno!=ENOENT)fail("Clear pending prune");
 int fd=open(STORE_POLICY_STAMP,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0644);if(fd<0)fail("Store policy stamp");full_write(fd,"2\n",2);if(fsync(fd)||close(fd))fail("Store policy stamp");
}
/* App trial (owner decision 2026-12-01): an update keeps the previous version as the fallback until the new
 * version has run 60 s without crashing. The session decides and calls trial-confirm or trial-fail. */
static int trial_paths(const char *id,char *trial,char *fallback,char *active)
{
 if(!token(id,40))fail("Invalid app ID");
 path(trial,STORE "/registry/trial-%s.json",id);path(fallback,STORE "/registry/rollback-%s.json",id);path(active,STORE "/registry/app-%s.json",id);
 return !access(trial,F_OK);
}
static void trial_confirm(const char *id)
{
 char trial[4096],fallback[4096],active[4096];if(!trial_paths(id,trial,fallback,active))return;
 if((unlink(fallback)&&errno!=ENOENT)||unlink(trial))fail("Confirm trial");sync_parent(trial);
 store_prune();printf("Confirmed %s; fallback removed\n",id);
}
static void trial_fail(const char *id)
{
 char trial[4096],fallback[4096],active[4096];if(!trial_paths(id,trial,fallback,active))return;
 json_object *previous=read_json(fallback),*failed=read_json(active);
 fprintf(stderr,"MinPocket: %s %s failed its trial; restoring %s\n",id,string(failed,"version",1),string(previous,"version",1));
 atomic_json(active,previous);publish_catalog(field(previous,"manifest",json_type_object,1));
 if(unlink(fallback)||unlink(trial))fail("Close failed trial");sync_parent(trial);
 json_object_put(previous);json_object_put(failed);store_prune();
}
/* Store policy 2: a fallback exists only while its update is on trial. */
static int store_policy_current(void)
{char text[8]={0};int fd=open(STORE_POLICY_STAMP,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return 0;ssize_t n=read(fd,text,sizeof text-1);close(fd);return n==2&&!strcmp(text,"2\n");}
static void store_policy_migrate(void)
{
 DIR *registry=opendir(STORE "/registry");if(!registry)fail("Open installed registry");struct dirent *e;
 while((e=readdir(registry))){
  size_t n=strlen(e->d_name);if(n<15||strncmp(e->d_name,"rollback-",9)||strcmp(e->d_name+n-5,".json"))continue;
  char id[64],trial[4096],fallback[4096];snprintf(id,sizeof id,"%.*s",(int)(n-14),e->d_name+9);
  path(trial,STORE "/registry/trial-%s.json",id);if(!access(trial,F_OK))continue;
  path(fallback,STORE "/registry/%s",e->d_name);if(unlink(fallback))fail("Remove confirmed fallback record");
 }
 closedir(registry);
}
/* OS runtimes (2026-12-01): provided by the /usr system image, described by MP_SYSTEM_RUNTIMES/<id>.json and
 * registered with root /usr (os_runtimes_register). */
static int os_runtime(const char *id)
{char p[4096];path(p,MP_SYSTEM_RUNTIMES "/%s.json",id);return !access(p,R_OK);}
static json_object *runtime_pin(json_object *record);
/* Runtime update re-pin (owner decision 2026-12-04, T115): a store runtime release replaces the pins of the same
 * runtime ID and ABI in every app, rollback, history and other runtime record, together with its own transitive
 * pins, so the next launch uses the new release (the cache slot holds only the active one). History records are
 * included: the session starts an app by its pinned version, and app-exec reads history-app-<id>-<version>.json.
 * The runtime's own history records keep their pins. Running processes keep their mapped files: store_prune keeps
 * an in-use root until the process exits. */
static unsigned repin_runtime(json_object *runtime_record)
{
 const char *id=string(runtime_record,"id",1),*root=string(runtime_record,"root",1);
 json_object *transitive=field(runtime_record,"requires",json_type_object,0);
 char own[4096],own_history[4096];snprintf(own,sizeof own,"runtime-%s.json",id);snprintf(own_history,sizeof own_history,"history-runtime-%s-",id);unsigned changed_records=0;
 DIR *registry=opendir(STORE "/registry");if(!registry)fail("Open installed registry");struct dirent *e;
 while((e=readdir(registry))){
  size_t n=strlen(e->d_name);if(n<6||strcmp(e->d_name+n-5,".json")||!strcmp(e->d_name,own))continue;
  if(!strncmp(e->d_name,own_history,strlen(own_history)))continue;
  if(strncmp(e->d_name,"app-",4)&&strncmp(e->d_name,"rollback-",9)&&strncmp(e->d_name,"runtime-",8)&&strncmp(e->d_name,"history-",8))continue;
  char file[4096];path(file,STORE "/registry/%s",e->d_name);
  json_object *r=read_json(file),*requires=field(r,"requires",json_type_object,0),*old=NULL;
  if(!requires||!json_object_object_get_ex(requires,id,&old)||!strcmp(string(old,"root",1),root)){json_object_put(r);continue;}
  json_object_object_add(requires,id,runtime_pin(runtime_record));
  if(transitive){json_object_object_foreach(transitive,dep,pin){json_object_object_add(requires,dep,json_object_get(pin));}}
  atomic_json(file,r);changed_records++;
  fprintf(stderr,"MinPocket: %s %s now uses %s %s\n",string(r,"id",1),string(r,"version",1),id,string(runtime_record,"version",1));
  json_object_put(r);
 }
 closedir(registry);
 return changed_records;
}
/* T075: first-party apps whose ID changed. Installing the new ID retires the old app: its per-app state
 * (STORE/user/<id> and Data/System/AppData/<id>) moves to the new ID unless the new ID already has its own, its
 * registry records (active, fallback, trial) and catalog entry go away, and store_prune then removes its installed
 * versions and their history records (deferred while a process still uses them). There is no fallback across the
 * rename: the first install of the new ID has no previous version of that ID. */
#ifndef MP_APP_DATA_ROOT
#define MP_APP_DATA_ROOT MP_DATA_ROOT
#endif
static const char *const renamed_apps[][2]={{MP_SCRAPER_LEGACY_APP_ID,MP_SCRAPER_APP_ID}};
static void move_app_state(const char *from,const char *to)
{
 struct stat st;if(lstat(from,&st)){if(errno==ENOENT)return;fail("Inspect app state %s",from);}
 if(!S_ISDIR(st.st_mode))fail("App state %s is not a folder",from);
 if(!lstat(to,&st)){fprintf(stderr,"MinPocket: kept %s; %s already has its own state\n",from,to);return;}
 if(errno!=ENOENT)fail("Inspect app state %s",to);
 if(rename(from,to))fail("Move app state %s",from);sync_parent(to);
}
static void retire_renamed(const char *id)
{
 for(unsigned i=0;i<sizeof renamed_apps/sizeof *renamed_apps;i++){
  if(strcmp(renamed_apps[i][1],id))continue;
  const char *old=renamed_apps[i][0];char file[4096],to[4096];
  path(file,STORE "/registry/app-%s.json",old);if(access(file,F_OK))continue;
  path(file,STORE "/user/%s",old);path(to,STORE "/user/%s",id);move_app_state(file,to);
  path(file,MP_APP_DATA_ROOT MP_DATA_APPDATA "/%s",old);path(to,MP_APP_DATA_ROOT MP_DATA_APPDATA "/%s",id);move_app_state(file,to);
  static const char *const records[]={"trial-%s.json","rollback-%s.json","app-%s.json"};
  for(unsigned k=0;k<sizeof records/sizeof *records;k++){char name[256];snprintf(name,sizeof name,records[k],old);path(file,STORE "/registry/%s",name);if(unlink(file)&&errno!=ENOENT)fail("Remove record %s",name);}
  path(file,STORE "/registry/app-%s.json",old);sync_parent(file);
  path(file,STORE "/catalog/%s.entry",old);rm_tree(file);
  /* The app log follows the new ID (kept if the new ID already logs, so no old log is left behind). */
  path(file,STORE "/logs/%s.log",old);path(to,STORE "/logs/%s.log",id);
  if(!access(to,F_OK)){if(unlink(file)&&errno!=ENOENT)fail("Remove log %s",old);}
  else if(rename(file,to)&&errno!=ENOENT)fail("Move log %s",old);
  char prefix[64];snprintf(prefix,sizeof prefix,"%s@",old);DIR *cache=opendir(MP_APP_DATA_ROOT MP_DATA_CACHE "/Resume");
  if(cache){struct dirent *e;while((e=readdir(cache)))if(!strncmp(e->d_name,prefix,strlen(prefix))){path(file,MP_APP_DATA_ROOT MP_DATA_CACHE "/Resume/%s",e->d_name);(void)unlink(file);}closedir(cache);}
  fprintf(stderr,"MinPocket: %s replaces %s; the old app was retired\n",id,old);
 }
}
static void install(const char *source,int runtime)
{
 store_ready();clear_stale_staging();uint64_t begin=now_ms();struct stat source_stat;if((source_fd>=0?fstat(source_fd,&source_stat):lstat(source,&source_stat))||!S_ISREG(source_stat.st_mode)||source_stat.st_size<0||(uint64_t)source_stat.st_size>MAX_EXPANDED)fail("Invalid application archive");ensure_space((uint64_t)source_stat.st_size);char work[4096],archive_name[4096],unpack[4096];path(work,STORE "/staging/install-XXXXXX");if(!mkdtemp(work))fail("Create staging");path(cleanup_path,"%s",work);path(archive_name,"%s/archive.zip",work);copy_file(source,archive_name);if(expected_sha256[0]&&strcmp(expected_sha256,archive_sha256))fail("The archive changed after it was reviewed");uint64_t bytes=zip_extract(archive_name,NULL,0);ensure_space(bytes);path(unpack,"%s/root",work);directory(unpack,0755);zip_extract(archive_name,unpack,1);json_object *m=manifest_validate(unpack,runtime);json_object *dependencies=resolve(m);
 const char *id=string(m,"id",1),*version=string(m,runtime?"release":"version",1);if(runtime&&(!strcmp(id,"base")||os_runtime(id)))fail("Runtime %s is provided by the OS system image",id);char parent[4096],destination[4096],registry[4096];path(parent,STORE "/%s/%s",runtime?"runtimes":"installed",id);directory(parent,0755);path(destination,runtime?"%s/1/%s":"%s/%s",parent,version);if(runtime){char abi[4096];path(abi,"%s/1",parent);directory(abi,0755);}
 if(!access(destination,F_OK))fail("Version already installed; use a new version or release");
 if(!runtime){json_object *entry=field(m,"entry",json_type_object,1);const char *interpreter=string(entry,"interpreter",0);char real[4096];regular_inside(unpack,string(entry,"path",1),0,real);if(!interpreter)native_entry(real,m);else{char *v=strdup(interpreter),*colon=strchr(v,':');if(!colon)fail("Invalid interpreter");*colon++=0;json_object *r=NULL;if(!token(v,40)||!token(colon,64)||!json_object_object_get_ex(dependencies,v,&r))fail("Interpreter runtime is not declared");char file[4096];runtime_manifest(file,v,string(r,"root",1));json_object *rm=read_json(file);json_object *commands=field(rm,"commands",json_type_object,1);json_object *command=NULL;if(!json_object_object_get_ex(commands,colon,&command))fail("Runtime command unavailable");json_object_put(rm);free(v);}if(chmod(real,0755))fail("Set executable mode");}
 int tree=open(unpack,O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(tree<0||syncfs(tree))fail("Synchronize installation");close(tree);if(rename(unpack,destination))fail("Activate files");sync_parent(destination);
 json_object *record=json_object_new_object();json_object_object_add(record,"id",json_object_new_string(id));json_object_object_add(record,"version",json_object_new_string(version));json_object_object_add(record,"root",json_object_new_string(destination));json_object_object_add(record,"sha256",json_object_new_string(archive_sha256));json_object_object_add(record,"requires",dependencies);json_object_object_add(record,"manifest",json_object_get(m));if(system_bundle)json_object_object_add(record,"system",json_object_new_boolean(1));
 char history[4096];path(history,STORE "/registry/history-%s%s-%s.json",runtime?"runtime-":"app-",id,version);atomic_json(history,record);
 path(registry,STORE "/registry/%s%s.json",runtime?"runtime-":"app-",id);if(!runtime&&!access(registry,F_OK)){json_object *previous=read_json(registry);char old[4096];path(old,STORE "/registry/rollback-%s.json",id);atomic_json(old,previous);json_object_put(previous);
  json_object *trial=json_object_new_object();json_object_object_add(trial,"id",json_object_new_string(id));json_object_object_add(trial,"version",json_object_new_string(version));
  char trial_path[4096];path(trial_path,STORE "/registry/trial-%s.json",id);atomic_json(trial_path,trial);json_object_put(trial);}atomic_json(registry,record);if(runtime)(void)repin_runtime(record);else{publish_catalog(m);publish_startup_cache(destination,m);retire_renamed(id);}
 json_object_put(record);json_object_put(m);rm_tree(work);cleanup_path[0]=0;store_prune();printf("{\"installed\":true,\"milliseconds\":%llu,\"expanded_bytes\":%llu}\n",(unsigned long long)(now_ms()-begin),(unsigned long long)bytes);
}
static void rollback(const char *id)
{
 if(!token(id,40))fail("Invalid app ID");char p[4096],active[4096];path(p,STORE "/registry/rollback-%s.json",id);path(active,STORE "/registry/app-%s.json",id);json_object *old=read_json(p),*current=read_json(active);atomic_json(active,old);atomic_json(p,current);publish_catalog(field(old,"manifest",json_type_object,1));json_object_put(old);json_object_put(current);
 char trial[4096];path(trial,STORE "/registry/trial-%s.json",id);if(unlink(trial)&&errno!=ENOENT)fail("Remove trial record");
}
/* This path runs only after an explicit request in a separate root worker.
 * Installation history identifies the running generation, not the active
 * registry, which can legitimately change while an older app is running. */
static int module_from_history(const char *id,const char *version,const char *key)
{
 if(!token(id,40)||!version_string(version)||!mp_module_key_valid(key)){errno=EINVAL;return -1;}
 int store=open(STORE,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(store<0)return -1;
 int registry=mp_module_directory_at(store,"registry");
 if(registry<0){int error=errno;close(store);errno=error;return -1;}
 char history[4096];path(history,"history-app-%s-%s.json",id,version);
 int fd=openat(registry,history,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);struct stat st;
 int error=fd<0?errno:fstat(fd,&st)?errno:!S_ISREG(st.st_mode)||st.st_uid||(st.st_mode&0022)||st.st_nlink!=1?EACCES:0;
 if(fd>=0)close(fd);close(registry);
 if(error){close(store);errno=error;return -1;}
 path(history,STORE "/registry/history-app-%s-%s.json",id,version);
 json_object *record=read_json(history),*m=field(record,"manifest",json_type_object,1);
 char expected[4096];path(expected,STORE "/installed/%s/%s",id,version);
 if(strcmp(string(record,"id",1),id)||strcmp(string(record,"version",1),version)||
    strcmp(string(record,"root",1),expected)||strcmp(string(m,"id",1),id)||strcmp(string(m,"version",1),version)){
  json_object_put(record);close(store);errno=ESTALE;return -1;
 }
 struct mp_module_record module;
 if(mp_module_metadata(m,key,&module)){error=errno;json_object_put(record);close(store);errno=error;return -1;}
 char relative_root[128];snprintf(relative_root,sizeof relative_root,"installed/%s/%s",id,version);
 int root=mp_module_directory_at(store,relative_root);close(store);
 int sealed=root<0?-1:mp_module_seal_at(root,module.path,module.bytes,module.sha256);
 error=errno;if(root>=0)close(root);json_object_put(record);if(sealed<0)errno=error;return sealed;
}

static int export_module(const char *id,const char *version,const char *key,const char *channel)
{
 char *end=NULL;errno=0;long number=strtol(channel,&end,10);int kind=0;socklen_t length=sizeof kind;
 if(errno||!channel[0]||*end||number<3||number>INT32_MAX||
    getsockopt((int)number,SOL_SOCKET,SO_TYPE,&kind,&length)||kind!=SOCK_SEQPACKET)
  fail("Invalid private module reply channel");
 /* Parent has an independent monotonic deadline and continues Power/input.
  * These limits also bound an orphaned worker after its session disappears. */
 struct rlimit cpu={2,2};if(setrlimit(RLIMIT_CPU,&cpu))fail("Module CPU limit");
 alarm(3);
 int sealed=module_from_history(id,version,key);
 struct mp_module_job_reply reply={MP_MODULE_JOB_MAGIC,1,sealed<0?errno:0,0};
 struct iovec iov={&reply,sizeof reply};
 char control[CMSG_SPACE(sizeof(int))]={0};
 struct msghdr message={.msg_iov=&iov,.msg_iovlen=1};
 if(sealed>=0){message.msg_control=control;message.msg_controllen=sizeof control;struct cmsghdr *c=CMSG_FIRSTHDR(&message);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(sizeof(int));memcpy(CMSG_DATA(c),&sealed,sizeof sealed);}
 ssize_t sent=sendmsg((int)number,&message,MSG_NOSIGNAL|MSG_DONTWAIT);
 if(sealed>=0)close(sealed);close((int)number);return sent==(ssize_t)sizeof reply?0:1;
}
/* Cache slots (todo 1.7): A/B EROFS images built on the Mac (production/build-cache-slot.sh). */
static void write_slot_file(const char *name,char slot)
{
 char temp[4096];path(temp,"%s.new",name);
 int fd=open(temp,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0644);if(fd<0)fail("Write %s",name);
 char text[2]={slot,'\n'};full_write(fd,text,2);if(fsync(fd)||close(fd)||rename(temp,name))fail("Write %s",name);
}
/* Boot background: a trial slot that did not mount was replaced by the slot it updated (cache-slot.c).
 * Restore that selector; a trial slot that mounted becomes the committed one. Writes open a short window. */
static void reconcile_cache_slot(void)
{
 (void)mp_cache_slot_mount();
 char state[64]={0};int fd=open(MP_CACHE_SLOT_STATE,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
 if(fd<0)return;
 ssize_t n=read(fd,state,sizeof state-1);close(fd);if(n<=0)return;
 char failed=0,used=0;
 if(sscanf(state,"fallback %c %c",&failed,&used)==2&&(used=='a'||used=='b')){
  writable_store();write_slot_file(MP_CACHE_SLOT_SELECTOR,used);(void)unlink(MP_CACHE_SLOT_TRIAL);
  fprintf(stderr,"MinPocket: cache slot %c failed to mount; returned to slot %c\n",failed,used);
 }else if(sscanf(state,"ok %c",&used)==1&&mp_cache_slot_trial()&&used==mp_cache_slot_active()){
  writable_store();(void)unlink(MP_CACHE_SLOT_TRIAL);
 }
}
static void slot_hash(int fd,uint64_t bytes,char out[65])
{
 static unsigned char buffer[1<<20];mbedtls_sha256_context hash;mbedtls_sha256_init(&hash);if(mbedtls_sha256_starts(&hash,0))fail("SHA-256 init");
 for(uint64_t done=0;done<bytes;){size_t want=bytes-done<sizeof buffer?(size_t)(bytes-done):sizeof buffer;ssize_t got=pread(fd,buffer,want,(off_t)done);if(got<=0)fail("Read cache slot data");if(mbedtls_sha256_update(&hash,buffer,(size_t)got))fail("SHA-256 update");done+=(uint64_t)got;}
 unsigned char digest[32];if(mbedtls_sha256_finish(&hash,digest))fail("SHA-256 finish");mbedtls_sha256_free(&hash);for(unsigned i=0;i<32;i++)snprintf(out+2*i,3,"%02x",digest[i]);
}
static int device_mounted(const char *device)
{
 FILE *f=fopen("/proc/self/mounts","r");if(!f)return 1;char line[1024];size_t n=strlen(device);int found=0;
 while(fgets(line,sizeof line,f))if(!strncmp(line,device,n)&&line[n]==' '){found=1;break;}
 fclose(f);return found;
}
/* Write a verified image into the inactive slot and select it on trial. Returns the slot written. */
static char install_slot(const char *image_path,const char *expected)
{
 char active=mp_cache_slot_active();
 int image=open(image_path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);struct stat st;
 if(image<0||fstat(image,&st)||!S_ISREG(st.st_mode)||st.st_size<4096||st.st_size%4096||st.st_size>256*1024*1024)fail("Invalid cache slot image");
 uint32_t magic=0;if(pread(image,&magic,4,1024)!=4||magic!=(uint32_t)MP_CACHE_SLOT_EROFS_MAGIC)fail("The image is not an EROFS cache slot");
 char want[65];slot_hash(image,(uint64_t)st.st_size,want);if(expected&&strcmp(want,expected))fail("Cache slot image checksum mismatch");
 char target=active=='a'?'b':'a',device[80];
 if(mp_cache_slot_device(target,device,sizeof device))fail("No cache_%c partition",target);
 if(device_mounted(device))fail("cache_%c is in use",target);
 writable_store();
 int out=open(device,O_WRONLY|O_CLOEXEC);if(out<0)fail("Open cache_%c: %s",target,strerror(errno));
 static unsigned char buffer[1<<20];
 for(off_t at=0;at<st.st_size;){ssize_t got=pread(image,buffer,sizeof buffer,at);if(got<=0)fail("Read cache slot image");full_write(out,buffer,(size_t)got);at+=got;}
 if(fsync(out))fail("Write cache_%c: %s",target,strerror(errno));(void)ioctl(out,BLKFLSBUF,0);close(out);close(image);
 int check=open(device,O_RDONLY|O_CLOEXEC);if(check<0)fail("Read back cache_%c",target);char got[65];slot_hash(check,(uint64_t)st.st_size,got);close(check);
 if(strcmp(got,want))fail("cache_%c read-back mismatch",target);
 write_slot_file(MP_CACHE_SLOT_TRIAL,active);write_slot_file(MP_CACHE_SLOT_SELECTOR,target);
 printf("cache_%c verified %s. Restart to use it; a failed mount returns to cache_%c.\n",target,want,active);
 return target;
}
/* On-device slot builder (todo 1.7): the slot is a cache derived from what is installed. Each
 * component is listed in slot.json with its version and registry hash; a slot whose list differs from
 * the installed set is out of date. Today: the shared graphics runtime. */
#define SLOT_BUILD_FILE MP_DATA_ROOT "/System/Cache/cache-slot.build"
#define SLOT_STAGE "/run/minpocket-slot-stage"
/* Installed apps whose whole package tree is cached (boot-to-game path). */
static void slot_components(char *out,size_t size,char *release,size_t release_size,char *root,size_t root_size)
{
 char p[4096];path(p,STORE "/registry/runtime-minpocket-graphics.json");
 if(access(p,F_OK))fail("No graphics runtime is installed");
 json_object *r=read_json(p);
 snprintf(release,release_size,"%s",string(r,"version",1));snprintf(root,root_size,"%s",string(r,"root",1));
 int used=snprintf(out,size,"[{\"id\": \"minpocket-graphics\", \"version\": \"%s\", \"sha256\": \"%s\"}",release,string(r,"sha256",1));
 json_object_put(r);
 char slot_app[96];for(unsigned i=0;!mp_app_policy_nth("cache-slot",i,slot_app,sizeof slot_app);i++){
  path(p,STORE "/registry/app-%s.json",slot_app);if(access(p,F_OK))continue;
  json_object *a=read_json(p);
  used+=snprintf(out+used,size-(size_t)used,", {\"id\": \"%s\", \"version\": \"%s\", \"sha256\": \"%s\"}",slot_app,string(a,"version",1),string(a,"sha256",1));
  json_object_put(a);if(used<0||(size_t)used>=size)fail("Cache slot component list limit");
 }
 if((size_t)used+2>size)fail("Cache slot component list limit");
 strcat(out,"]");
}
static int slot_current(const char *components)
{
 if(mp_cache_slot_mount())return 0;
 char text[4096]={0};int fd=open(MP_CACHE_SLOT_ROOT "/slot.json",O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return 0;
 ssize_t n=read(fd,text,sizeof text-1);close(fd);
 return n>0&&strstr(text,components)!=NULL;
}
static void build_slot(void)
{
 char components[1024],release[128],root[4096];slot_components(components,sizeof components,release,sizeof release,root,sizeof root);
 if(!token(release,64))fail("Invalid graphics release");
 directory(MP_DATA_ROOT "/System/Cache",0770);(void)unlink(SLOT_BUILD_FILE);
 pid_t child=fork();if(child<0)fail("Start cache slot build");
 if(!child){
  /* Private namespace: bind installed component directories into a tmpfs tree (no copies). */
  if(unshare(CLONE_NEWNS)||mount(NULL,"/",NULL,MS_REC|MS_PRIVATE,NULL))_exit(70);
  if((mkdir(SLOT_STAGE,0755)&&errno!=EEXIST)||mount("tmpfs",SLOT_STAGE,"tmpfs",MS_NOSUID|MS_NODEV,"mode=0755,size=1m"))_exit(71);
  char dir[4096],source[4096];
  const char *parts[]={"bin","lib"};
  for(unsigned i=0;i<2;i++){
   snprintf(dir,sizeof dir,SLOT_STAGE "/graphics/%s/%s",release,parts[i]);
   for(char *at=dir+strlen(SLOT_STAGE)+1;(at=strchr(at,'/'));at++){*at=0;(void)mkdir(dir,0755);*at='/';}
   if(mkdir(dir,0755)&&errno!=EEXIST)_exit(72);
   snprintf(source,sizeof source,"%s/%s",root,parts[i]);
   if(mount(source,dir,NULL,MS_BIND,NULL))_exit(73);
  }
  char slot_app[96];for(unsigned i=0;!mp_app_policy_nth("cache-slot",i,slot_app,sizeof slot_app);i++){
   char record_path[4096];snprintf(record_path,sizeof record_path,STORE "/registry/app-%s.json",slot_app);if(access(record_path,F_OK))continue;
   json_object *a=read_json(record_path);const char *version=string(a,"version",1);
   if(!version_string(version))_exit(77);
   snprintf(dir,sizeof dir,SLOT_STAGE "/apps/%s/%s",slot_app,version);
   for(char *at=dir+strlen(SLOT_STAGE)+1;(at=strchr(at,'/'));at++){*at=0;(void)mkdir(dir,0755);*at='/';}
   if((mkdir(dir,0755)&&errno!=EEXIST)||mount(string(a,"root",1),dir,NULL,MS_BIND,NULL))_exit(78);
   json_object_put(a);
  }
  static unsigned char check[65536];uint32_t state=0x6d70636bu;
  for(size_t i=0;i<sizeof check;i++){state^=state<<13;state^=state>>17;state^=state<<5;check[i]=(unsigned char)state;}
  int fd=open(SLOT_STAGE "/check.bin",O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0444);if(fd<0)_exit(74);full_write(fd,check,sizeof check);close(fd);
  char manifest[2048];int length=snprintf(manifest,sizeof manifest,"{\"format\": 1, \"graphics\": \"%s\", \"check_crc32\": %u, \"components\": %s}\n",
   release,(unsigned)mp_crc32_ieee(check,sizeof check),components);
  fd=open(SLOT_STAGE "/slot.json",O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0444);if(fd<0||length<=0)_exit(75);full_write(fd,manifest,(size_t)length);close(fd);
  if(setpriority(PRIO_PROCESS,0,19))_exit(76);
  (void)syscall(SYS_ioprio_set,1,0,(3<<13)); /* IOPRIO_CLASS_IDLE */
  execl(MP_SYSTEM_MKFS_EROFS,"mkfs.erofs",
        "-zlz4hc,12","-C65536","--all-root","-T0","-U","6d696e70-6f63-6b65-7463-616368650001",
        /* glibc is only the shared runtime at /usr/lib/glibc (T023): never a slot copy, even from an older graphics release. */
        "--exclude-regex=^graphics/[^/]+/lib/(ld-linux-aarch64\\.so\\.1|libc\\.so\\.6|libm\\.so\\.6|libdl\\.so\\.2|libpthread\\.so\\.0|libstdc\\+\\+\\.so\\.6|libgcc_s\\.so\\.1)$",
        "--quiet",SLOT_BUILD_FILE,SLOT_STAGE,(char *)NULL);
  _exit(127);
 }
 int status=0;while(waitpid(child,&status,0)<0&&errno==EINTR){}
 if(!WIFEXITED(status)||WEXITSTATUS(status)){(void)unlink(SLOT_BUILD_FILE);fail("Cache slot build failed (%d)",WIFEXITED(status)?WEXITSTATUS(status):-1);}
 (void)install_slot(SLOT_BUILD_FILE,NULL);(void)unlink(SLOT_BUILD_FILE);
}
/* Start a detached appctl command at idle priority; it waits for the admin lock, so it runs after
 * the current command exits. */
static void spawn_detached(const char *command,const char *argument)
{
 pid_t child=fork();if(child)return;
 if(fork())_exit(0);
 (void)setsid();int null=open("/dev/null",O_RDWR|O_CLOEXEC);if(null>=0){(void)dup2(null,0);(void)dup2(null,1);}
 int log=open("/run/minpocket-cache-slot.log",O_WRONLY|O_CREAT|O_APPEND|O_NOFOLLOW|O_CLOEXEC,0644);if(log>=0){(void)dup2(log,1);(void)dup2(log,2);}
 if(syscall(SYS_close_range,3u,~0u,0)&&errno==ENOSYS)for(int fd=3;fd<1024;fd++)close(fd);
 (void)setpriority(PRIO_PROCESS,0,19);
 execl(MP_SYSTEM_APPCTL,"appctl",command,argument,(char *)NULL);
 _exit(127);
}
static void spawn_slot_refresh(void){spawn_detached("cache-slot","refresh");}
/* Boot work that need not delay platform readiness (measured 2026-12-01: the apps seal costs 26–45 ms
 * of SD flush and the slot check 7–12 ms on every resume boot). Runs once the boot mount has exited:
 * reconcile the cache slot selector, seal `apps` read-only, then refresh the slot if out of date. */
static void spawn_boot_background(void)
{
 spawn_detached("boot-background",NULL);
}
static void cache_slot_command(int argc,char **argv)
{
 char active=mp_cache_slot_active(),trial=mp_cache_slot_trial(),state[64]={0};
 int fd=open(MP_CACHE_SLOT_STATE,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd>=0){if(read(fd,state,sizeof state-1)<0)state[0]=0;close(fd);char *nl=strchr(state,'\n');if(nl)*nl=0;}
 if(argc==3&&!strcmp(argv[2],"status")){
  char components[1024]="",release[128],root[4096];int current=0;
  if(!access(STORE "/registry/runtime-minpocket-graphics.json",F_OK)){slot_components(components,sizeof components,release,sizeof release,root,sizeof root);current=slot_current(components);}
  printf("{\"active\":\"%c\",\"trial\":\"%s\",\"boot\":\"%s\",\"current\":%s}\n",active,trial?(char[]){trial,0}:"",state,current?"true":"false");return;
 }
 if(argc==3&&!strcmp(argv[2],"rollback")){
  char to=trial?trial:active=='a'?'b':'a';writable_store();write_slot_file(MP_CACHE_SLOT_SELECTOR,to);(void)unlink(MP_CACHE_SLOT_TRIAL);
  printf("Cache slot %c selected. Restart to use it.\n",to);return;
 }
 if(argc==3&&(!strcmp(argv[2],"build")||!strcmp(argv[2],"refresh"))){
  if(!strcmp(argv[2],"refresh")){
   char components[1024],release[128],root[4096];slot_components(components,sizeof components,release,sizeof release,root,sizeof root);
   /* A pending trial already holds a newer build; it is judged at the next restart. */
   if(trial||slot_current(components)){puts("Cache slot is current.");return;}
  }
  build_slot();return;
 }
 if(argc!=5||strcmp(argv[2],"install")||strlen(argv[4])!=64)fail("Usage: appctl cache-slot status|build|refresh|rollback|install IMAGE SHA256");
 (void)install_slot(argv[3],argv[4]);
}
#define OS_RUNTIME_STAMP STORE "/registry/os-runtimes.stamp"
static json_object *runtime_pin(json_object *record)
{
 json_object *pin=json_object_new_object();const char *fields[]={"id","version","root","sha256"};
 for(unsigned i=0;i<4;i++)json_object_object_add(pin,fields[i],json_object_new_string(string(record,fields[i],1)));
 return pin;
}
static int names_compare(const void *a,const void *b){return strcmp(*(char *const *)a,*(char *const *)b);}
/* Register the OS runtimes with root /usr, move every registry pin of them (apps, rollbacks, histories, store
 * runtimes) to /usr and remove their old store copies. A stamp of the descriptors' digests keeps every later
 * boot of the same system image free of writes. */
static void os_runtimes_register(void)
{
 DIR *dir=opendir(MP_SYSTEM_RUNTIMES);if(!dir)fail("System image lacks its runtime descriptors");
 char *names[32];unsigned count=0;struct dirent *e;
 while((e=readdir(dir))){size_t n=strlen(e->d_name);if(n>5&&!strcmp(e->d_name+n-5,".json")){if(count==32)fail("Too many OS runtimes");names[count++]=strndup(e->d_name,n-5);}}
 closedir(dir);qsort(names,count,sizeof *names,names_compare);
 json_object *records=json_object_new_object();char stamp[4096]="";size_t used=0;
 for(unsigned i=0;i<count;i++){
  const char *id=names[i];if(!token(id,40))fail("Invalid OS runtime name");
  char file[4096],body[65536];path(file,MP_SYSTEM_RUNTIMES "/%s.json",id);
  int fd=open(file,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);ssize_t bytes=fd<0?-1:read(fd,body,sizeof body);if(fd>=0)close(fd);
  if(bytes<=0||(size_t)bytes==sizeof body)fail("Read OS runtime %s",id);
  unsigned char digest[32];char hex[65];if(mbedtls_sha256((const unsigned char *)body,(size_t)bytes,digest,0))fail("OS runtime digest");
  for(unsigned j=0;j<32;j++)snprintf(hex+2*j,3,"%02x",digest[j]);
  json_object *m=read_json(file);keys(m,"|format||id||abi||release||requires||commands||libraries|");
  if(strcmp(string(m,"id",1),id)||json_object_get_int(field(m,"abi",json_type_int,1))!=1||!token(string(m,"release",1),64))fail("Invalid OS runtime %s",id);
  json_object *record=json_object_new_object();json_object_object_add(record,"id",json_object_new_string(id));
  json_object_object_add(record,"version",json_object_new_string(string(m,"release",1)));json_object_object_add(record,"root",json_object_new_string(MP_SYSTEM_ROOT));
  json_object_object_add(record,"sha256",json_object_new_string(hex));json_object_object_add(record,"manifest",m);json_object_object_add(record,"system",json_object_new_boolean(1));
  json_object_object_add(records,id,record);
  int n=snprintf(stamp+used,sizeof stamp-used,"%s %s\n",id,hex);if(n<0||(size_t)n>=sizeof stamp-used)fail("OS runtime stamp");used+=(size_t)n;
 }
 char previous[4096]={0};int fd=open(OS_RUNTIME_STAMP,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
 if(fd>=0){ssize_t n=read(fd,previous,sizeof previous-1);close(fd);if(n>0&&!strcmp(previous,stamp)){json_object_put(records);for(unsigned i=0;i<count;i++)free(names[i]);return;}}
 json_object_object_foreach(records,id,record){
  json_object *lock=json_object_new_object(),*requires=field(field(record,"manifest",json_type_object,1),"requires",json_type_object,1),*dependency=NULL;
  json_object_object_foreach(requires,dep,abi){(void)abi;if(!strcmp(dep,"base"))continue;if(!json_object_object_get_ex(records,dep,&dependency))fail("OS runtime %s requires %s",id,dep);json_object_object_add(lock,dep,runtime_pin(dependency));}
  json_object_object_add(record,"requires",lock);
  char registry[4096];path(registry,STORE "/registry/runtime-%s.json",id);atomic_json(registry,record);
 }
 DIR *registry=opendir(STORE "/registry");if(!registry)fail("Open installed registry");
 while((e=readdir(registry))){
  size_t n=strlen(e->d_name);if(n<6||strcmp(e->d_name+n-5,".json"))continue;
  char file[4096];path(file,STORE "/registry/%s",e->d_name);int own=0,stale=0;
  for(unsigned i=0;i<count;i++){char name[256];snprintf(name,sizeof name,"runtime-%s.json",names[i]);own|=!strcmp(e->d_name,name);snprintf(name,sizeof name,"history-runtime-%s-",names[i]);stale|=!strncmp(e->d_name,name,strlen(name));}
  if(own)continue;
  if(stale){if(unlink(file))fail("Remove superseded runtime record");continue;}
  json_object *r=read_json(file),*requires=field(r,"requires",json_type_object,0),*old=NULL;int changed=0;
  for(unsigned i=0;requires&&i<count;i++){
   json_object *record=NULL;json_object_object_get_ex(records,names[i],&record);
   if(!json_object_object_get_ex(requires,names[i],&old))continue;
   if(!strcmp(string(old,"root",1),MP_SYSTEM_ROOT)&&!strcmp(string(old,"sha256",1),string(record,"sha256",1)))continue;
   json_object_object_add(requires,names[i],runtime_pin(record));changed=1;
  }
  if(changed)atomic_json(file,r);
  json_object_put(r);
 }
 closedir(registry);
 for(unsigned i=0;i<count;i++){char store[4096];path(store,STORE "/runtimes/%s",names[i]);rm_tree(store);free(names[i]);}
 json_object_put(records);
 char temp[4096];path(temp,"%s.tmp-%ld",OS_RUNTIME_STAMP,(long)getpid());fd=open(temp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0644);
 if(fd<0)fail("OS runtime stamp");full_write(fd,stamp,used);if(fsync(fd)||close(fd)||rename(temp,OS_RUNTIME_STAMP))fail("Publish OS runtime stamp");sync_parent(OS_RUNTIME_STAMP);
}
static const char *const store_dirs[]={"installed","runtimes","registry","staging","catalog","user","logs"};
static void create_store_dirs(void)
{
 char name[4096];
 for(unsigned i=0;i<sizeof store_dirs/sizeof store_dirs[0];i++){path(name,STORE "/%s",store_dirs[i]);directory(name,!strcmp(store_dirs[i],"user")?0711:0755);}
}
/* The seed inputs from the /usr system image: system.json and every OS runtime descriptor, byte for byte.
 * Equal to registry/seed.stamp means this image was already seeded (no hashing, no extra library). */
#define SEED_STAMP STORE "/registry/seed.stamp"
static size_t append_file(char *out,size_t used,size_t size,const char *file)
{
 int fd=open(file,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)fail("Read %s",file);
 int n=snprintf(out+used,size-used,"%s\n",file);if(n<0||(size_t)n>=size-used)fail("Seed stamp limit");used+=(size_t)n;
 for(;;){ssize_t got=read(fd,out+used,size-used);if(got<0)fail("Read %s",file);if(!got)break;used+=(size_t)got;if(used==size)fail("Seed stamp limit");}
 close(fd);return used;
}
static size_t seed_signature(char *out,size_t size)
{
 size_t used=append_file(out,0,size,MP_SYSTEM_APPS "/system.json");
 DIR *dir=opendir(MP_SYSTEM_RUNTIMES);if(!dir)fail("System image lacks its runtime descriptors");
 char *names[32];unsigned count=0;struct dirent *e;
 while((e=readdir(dir)))if(e->d_name[0]!='.'){if(count==32)fail("Too many OS runtimes");names[count++]=strdup(e->d_name);}
 closedir(dir);qsort(names,count,sizeof *names,names_compare);
 for(unsigned i=0;i<count;i++){char file[4096];path(file,MP_SYSTEM_RUNTIMES "/%s",names[i]);used=append_file(out,used,size,file);free(names[i]);}
 return used;
}
static int seed_current(void)
{
 static char want[65536],have[65536];size_t n=seed_signature(want,sizeof want);
 int fd=open(SEED_STAMP,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return 0;
 ssize_t got=read(fd,have,sizeof have);close(fd);
 return got==(ssize_t)n&&!memcmp(want,have,n);
}
static void seed_stamp_write(void)
{
 static char want[65536];size_t n=seed_signature(want,sizeof want);
 char temp[4096];path(temp,"%s.tmp-%ld",SEED_STAMP,(long)getpid());int fd=open(temp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0644);
 if(fd<0)fail("Seed stamp");full_write(fd,want,n);if(fsync(fd)||close(fd)||rename(temp,SEED_STAMP))fail("Publish seed stamp");sync_parent(SEED_STAMP);
}
/* Boot writes are needed only after an OS update (new seed inputs), on a fresh card (missing folders or state),
 * or before the store policy first ran. */
static int boot_writes_needed(void)
{
 char name[4096];
 for(unsigned i=0;i<sizeof store_dirs/sizeof store_dirs[0];i++){path(name,STORE "/%s",store_dirs[i]);if(access(name,F_OK))return 1;}
 for(unsigned i=0;i<sizeof state_dirs/sizeof state_dirs[0];i++){
  path(name,STORE "/%s",state_dirs[i].name);if(access(name,F_OK))return 1;
  path(name,STATE_ROOT "/%s",state_dirs[i].name);if(access(name,F_OK))return 1;
 }
 return !store_policy_current()||!seed_current()||!access(PRUNE_PENDING,F_OK);
}
static void seed_system(void)
{
 os_runtimes_register();
 json_object *list=read_json(MP_SYSTEM_APPS "/system.json");json_object *items=field(list,"packages",json_type_array,1);if(json_object_array_length(items)>16)fail("Excessive system package list");
 for(size_t i=0;i<json_object_array_length(items);i++){
  json_object *item=json_object_array_get_idx(items,i);const char *id=string(item,"id",1),*version=string(item,"version",1),*file=string(item,"file",1),*hash=string(item,"sha256",1);int runtime=json_object_get_boolean(field(item,"runtime",json_type_boolean,1));if(!token(id,40)||!token(version,64)||!relative(file,0)||strchr(file,'/')||strlen(hash)!=64||strspn(hash,"0123456789abcdef")!=64)fail("Invalid system package metadata");
  char source[4096],registry[4096],history[4096];path(source,MP_SYSTEM_APPS "/%s",file);path(registry,STORE "/registry/%s%s.json",runtime?"runtime-":"app-",id);path(history,STORE "/registry/history-%s%s-%s.json",runtime?"runtime-":"app-",id,version);
  json_object *record=NULL;if(!access(registry,F_OK)){record=read_json(registry);if(json_object_get_boolean(field(record,"system",json_type_boolean,0))&&strverscmp(string(record,"version",1),version)>0){if(!runtime)publish_catalog(field(record,"manifest",json_type_object,1));json_object_put(record);continue;}if(!strcmp(string(record,"sha256",1),hash)){if(!runtime)publish_catalog(field(record,"manifest",json_type_object,1));json_object_put(record);continue;}json_object_put(record);}
  if(!access(history,F_OK)){record=read_json(history);if(strcmp(string(record,"sha256",1),hash))fail("System release identity mismatch");atomic_json(registry,record);if(!runtime)publish_catalog(field(record,"manifest",json_type_object,1));json_object_put(record);}
  else{system_bundle=1;install(source,runtime);system_bundle=0;record=read_json(registry);if(strcmp(string(record,"sha256",1),hash))fail("System archive identity mismatch");json_object_put(record);}
 }
 json_object_put(list);
 /* Republish prior .app installations into the new internal catalog. */
 DIR *dir=opendir(STORE "/registry");if(!dir)fail("Open installed registry");struct dirent *e;while((e=readdir(dir))){size_t n=strlen(e->d_name);if(n<10||strncmp(e->d_name,"app-",4)||strcmp(e->d_name+n-5,".json"))continue;char file[4096];path(file,STORE "/registry/%s",e->d_name);json_object *record=read_json(file),*m=field(record,"manifest",json_type_object,1);publish_catalog(m);const char *id=string(m,"id",1);if(!token(id,40))fail("Invalid stored app identity");path(file,STORE "/catalog/%s.pak",id);rm_tree(file);json_object_put(record);}closedir(dir);
}
#include "appctl-inspect.inc"
int main(int argc,char **argv)
{
 mp_startup_trace("appctl_entry");
 platform_json_init();
 umask(0022);
 atexit(cleanup_staging);
 if(geteuid()!=0)fail("Administrative entry requires root");if(argc<2)fail("Usage: appctl mount|install FILE|runtime FILE|install-system FILE|inspect FILE|pending|install-checked FILE SHA256|rollback ID|status|validate app|runtime FILE|cache-slot ...");
 /* The /run ownership WAL is independent of mounted application storage.
  * Every activation/admin event can recover an earlier interrupted producer;
  * an internal child-exit command also runs without the storage admin lock. */
 unsigned image_recovered=0,image_busy=0;
 int image_recovery=mp_image_recover(&image_recovered,&image_busy),image_error=errno;
 if(image_recovery)fprintf(stderr,"MinPocket: Runtime image recovery incomplete (%s).\n",strerror(image_error));
 if(!strcmp(argv[1],"recover-images")&&argc==2) {
  printf("{\"recovered\":%u,\"busy\":%u,\"error\":%d}\n",image_recovered,image_busy,image_recovery?image_error:0);
  return image_recovery?1:image_busy?75:0;
 }
 if(!strcmp(argv[1],"validate")&&argc==4){char temp[]="/tmp/minpocket-validate-XXXXXX";if(!mkdtemp(temp))fail("Validation temporary directory");path(cleanup_path,"%s",temp);char archive_name[4096],unpack[4096];path(archive_name,"%s/archive.zip",temp);copy_file(argv[3],archive_name);zip_extract(archive_name,NULL,0);path(unpack,"%s/root",temp);directory(unpack,0755);zip_extract(archive_name,unpack,1);if(strcmp(argv[2],"app")&&strcmp(argv[2],"runtime"))fail("Expected app or runtime");json_object *m=manifest_validate(unpack,!strcmp(argv[2],"runtime"));json_object_put(m);puts("Validated archive and manifest");return 0;}
 if(!strcmp(argv[1],"export-module")&&argc==6)return export_module(argv[2],argv[3],argv[4],argv[5]);
 lock_admin();
 if(!strcmp(argv[1],"mount")&&argc==2){activate_storage();mp_startup_trace("app_storage_ready");
 /* apps stays read-only unless this boot must seed or create something (after an OS update, a fresh card). */
 if(boot_writes_needed()){mp_startup_trace("seed_begin");store_remount(0);create_store_dirs();seed_system();if(!store_policy_current()){store_policy_migrate();store_prune();}else if(!access(PRUNE_PENDING,F_OK))store_prune();
  activate_state(MP_SYSTEM_BUSYBOX);seed_stamp_write();seal_store_boot();mp_startup_trace("seed_end");}
 else activate_state(MP_SYSTEM_BUSYBOX);
 /* Shared glibc (T023): mounted at /usr/lib/glibc before platform readiness, so no glibc app can start without it. */
 if(!mp_glibc_mount())mp_startup_trace("glibc_mounted");
 mp_startup_trace("tmp_begin");activate_tmp(MP_SYSTEM_BUSYBOX);mp_startup_trace("tmp_end");spawn_boot_background();mp_startup_trace("boot_background_spawned");
 json_object *r=read_json("/run/minpocket-app-platform.json");json_object_object_add(r,"ready",json_object_new_boolean(1));json_object_object_add(r,"phase",json_object_new_string("applications"));json_object_object_add(r,"ready_ms",json_object_new_uint64(now_ms()));atomic_json("/run/minpocket-app-platform.json",r);json_object_put(r);mp_startup_trace("platform_mount_return");return 0;}
 store_ready();
 if(!strcmp(argv[1],"install")||!strcmp(argv[1],"install-checked")||!strcmp(argv[1],"runtime")||!strcmp(argv[1],"install-system")||!strcmp(argv[1],"rollback")||!strcmp(argv[1],"trial-confirm")||!strcmp(argv[1],"trial-fail"))writable_store();
 if(!strcmp(argv[1],"cache-slot")&&argc>=3){cache_slot_command(argc,argv);return 0;}
 if(!strcmp(argv[1],"boot-background")&&argc==2){
  /* apps is read-only from boot: reconcile opens a write window only when a slot trial ends. */
  reconcile_cache_slot();seal_store_boot();
  char *refresh[]={argv[0],"cache-slot","refresh",NULL};cache_slot_command(3,refresh);return 0;
 }
 if(!strcmp(argv[1],"install")&&argc==3)install(argv[2],0);
 else if(!strcmp(argv[1],"runtime")&&argc==3){install(argv[2],1);spawn_slot_refresh();}
 else if(!strcmp(argv[1],"install-system")&&argc==3){system_bundle=1;install(argv[2],0);system_bundle=0;spawn_slot_refresh();}
 else if(!strcmp(argv[1],"install-checked")&&argc==4){install_checked(argv[2],argv[3]);spawn_slot_refresh();}
 else if(!strcmp(argv[1],"inspect")&&argc==3){const char *base=strrchr(argv[2],'/');inspect_block(stdout,argv[2],base?base+1:argv[2]);}
 else if(!strcmp(argv[1],"pending")&&argc==2)pending_report();
 else if(!strcmp(argv[1],"rollback")&&argc==3)rollback(argv[2]);
 else if(!strcmp(argv[1],"trial-confirm")&&argc==3)trial_confirm(argv[2]);
 else if(!strcmp(argv[1],"trial-fail")&&argc==3)trial_fail(argv[2]);
 else if(!strcmp(argv[1],"status")&&argc==2){struct stat st={0};const struct mp_storage_part *apps=mp_storage_v3_find("apps");st.st_size=(off_t)(apps->size*512);struct statvfs fs;if(statvfs(STORE,&fs))fail("Filesystem stat");printf("{\"ready\":true,\"image_bytes\":%llu,\"free_bytes\":%llu}\n",(unsigned long long)st.st_size,(unsigned long long)fs.f_bavail*fs.f_frsize);}
 else fail("Unknown command");return 0;
}
