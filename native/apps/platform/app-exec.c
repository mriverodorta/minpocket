/* SPDX-License-Identifier: GPL-2.0-only */
/* minpocket-app-exec (2026-12-01, docs/superpowers/plans/2026-12-01-app-runner-design.md): the app launcher.
 * The session spawns it for every installed app. It joins the app's cgroup, prepares the app exactly as
 * `appctl run` did (registry, paths, XDG directories, session descriptors, cache-slot namespace, runtime
 * images, privilege drop), starts the app's log writer and then becomes the app with execve (same PID), like
 * snap-confine. Nothing stays resident behind the app. It links json-c only; mbedcrypto loads on demand
 * (resume digests). appctl remains the package manager. */
#define _GNU_SOURCE
#include "../../session/protocol.h"
#include "../../session/direct-volume.h"
#include "../../session/direct-present.h"
#include "../../library-paths.h"
#include "../../system-image.h"
#include "../../app-policy.h"
#include "../../startup-trace.h"
#include "../../sdk/include/minpocket-startup-cache.h"
#include "../../session/startup-boot.h"
#include "../../cache-slot.h"
#include "../../library-source.h"
#include "../../rom-cache.h"
#include "app-worker.h"
#include "module-file.h"
#include "runtime-image-declaration.h"
#include "runtime-image-producer.h"
#include "platform-common.h"
#include "platform-libs.h"
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <unistd.h>

#define APP_LOG_WRITER "/usr/libexec/minpocket-applog"
#include "app-sampler.inc"

/* Early failures reach the session as an app error packet on the session channel (fd 3). */
static int failure(int stage)
{
 struct mp_packet p={.magic=MP_SESSION_MAGIC,.version=MP_SESSION_VERSION,.type=MP_APP_ERROR,.a=errno,.b=stage};
 ssize_t ignored=send(3,&p,MP_PACKET_HEADER,MSG_NOSIGNAL);(void)ignored;return 126;
}
/* Owner decision 2026-12-01: one tiny log writer per app. stdout/stderr (the log file) are redirected into a
 * pipe that minpocket-applog drains into the log, bounded at 1 MiB. It is double-forked (not a child of the
 * app), leaves the app cgroup (the session kills that cgroup when the app exits; the writer still drains the
 * pipe) and exits at end of output. It runs as the app user. */
static void start_log_writer(void)
{
 int stream[2];if(pipe2(stream,O_CLOEXEC))fail("Log pipe");
 pid_t middle=fork();if(middle<0)fail("Log writer fork");
 if(!middle){
  if(fork())_exit(0);
  (void)setsid();
  struct sigaction ignore={.sa_handler=SIG_IGN};sigaction(SIGTERM,&ignore,NULL);sigaction(SIGINT,&ignore,NULL);sigaction(SIGHUP,&ignore,NULL);
  int procs=open("/sys/fs/cgroup/cgroup.procs",O_WRONLY|O_CLOEXEC);if(procs>=0){if(write(procs,"0",1)<0){}close(procs);}
  if(dup2(stream[0],0)<0)_exit(126);
  if(syscall(SYS_close_range,3u,~0u,0)&&errno==ENOSYS)for(int fd=3;fd<1024;fd++)close(fd);
  if(setgroups(0,NULL)||setgid(APP_UID)||setuid(APP_UID)||prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0))_exit(126);
  execl(APP_LOG_WRITER,"minpocket-applog",(char *)NULL);_exit(127);
 }
 int status;while(waitpid(middle,&status,0)<0)if(errno!=EINTR)fail("Log writer start");
 if(dup2(stream[1],1)<0||dup2(stream[1],2)<0)fail("Log pipe");close(stream[0]);close(stream[1]);
}
static void append_env(char **env,unsigned *count,const char *key,const char *value)
{if(asprintf(&env[(*count)++],"%s=%s",key,value)<0)fail("Environment allocation");}

static int installed_image_root(json_object *record,json_object *manifest,const char *id)
{
 const char *version=string(manifest,"version",1);char expected[4096],relative_root[256];
 if(!version_string(version)){errno=EINVAL;return -1;}
 path(expected,STORE "/installed/%s/%s",id,version);
 if(strcmp(string(record,"id",1),id)||strcmp(string(record,"version",1),version)||
    strcmp(string(manifest,"id",1),id)||strcmp(string(record,"root",1),expected)){errno=ESTALE;return -1;}
 int store=open(STORE,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(store<0)return -1;
 snprintf(relative_root,sizeof relative_root,"installed/%s/%s",id,version);
 int root=mp_module_directory_at(store,relative_root),error=errno;close(store);
 if(root<0)errno=error;return root;
}
static int slot_bind_app(const char *id,const char *version,const char *sha,const char *root)
{
 char text[4096]={0},want[512],cached[4096];
 int fd=open(MP_CACHE_SLOT_ROOT "/slot.json",O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return 0;
 ssize_t n=read(fd,text,sizeof text-1);close(fd);if(n<=0)return 0;
 snprintf(want,sizeof want,"{\"id\": \"%s\", \"version\": \"%s\", \"sha256\": \"%s\"}",id,version,sha);
 if(!strstr(text,want))return 0;
 path(cached,MP_CACHE_SLOT_ROOT "/apps/%s/%s",id,version);
 struct stat st;if(stat(cached,&st)||!S_ISDIR(st.st_mode))return 0;
 /* Slave: mounts made later on the host (SD2, games read-write) still reach the app. */
 if(unshare(CLONE_NEWNS)||mount(NULL,"/",NULL,MS_REC|MS_SLAVE,NULL)){fprintf(stderr,"MinPocket: cache slot namespace: %s\n",strerror(errno));return 0;}
 if(mount(cached,root,NULL,MS_BIND,NULL)){fprintf(stderr,"MinPocket: cache slot bind: %s\n",strerror(errno));return 0;}
 return 1;
}
static int worker_attached;
static void run_app(const char *id,const char *rom,const char *resume,const char *pinned_version)
{
 mp_startup_trace("app_run_begin");
 int trace_resume=resume&&*resume;
 if(resume&&(strlen(resume)<32||strlen(resume)>64||strspn(resume,"0123456789abcdef")!=strlen(resume)))fail("Invalid resume token");
 if(rom&&!rom[0])rom=NULL;
 store_ready();if(!token(id,40)|| (pinned_version&&!version_string(pinned_version)))fail("Invalid app ID/version");char p[4096];
 if(pinned_version)path(p,STORE "/registry/history-app-%s-%s.json",id,pinned_version);
 else path(p,STORE "/registry/app-%s.json",id);
 int authority_store=open(STORE,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
 int authority_registry=authority_store<0?-1:mp_module_directory_at(authority_store,"registry");
 if(authority_store>=0)close(authority_store);
 if(authority_registry<0)fail("Invalid installed registry authority");
 int authority_fd=openat(authority_registry,strrchr(p,'/')+1,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);close(authority_registry);
 json_object *record=read_json_fd(authority_fd,p,1),*m=field(record,"manifest",json_type_object,1),*entry=field(m,"entry",json_type_object,1),*deps=field(record,"requires",json_type_object,1);const char *root=string(record,"root",1);
 if(pinned_version){char expected[4096];path(expected,STORE "/installed/%s/%s",id,pinned_version);if(strcmp(string(record,"id",1),id)||strcmp(string(record,"version",1),pinned_version)||strcmp(string(m,"id",1),id)||strcmp(string(m,"version",1),pinned_version)||strcmp(root,expected))fail("Installed application generation mismatch");}
 char executable[4096],cwd[4096],library_path[16384]="",command_path[16384]="";regular_inside(root,string(entry,"path",1),0,executable);const char *relative_cwd=string(entry,"cwd",0);regular_inside(root,relative_cwd?relative_cwd:".",1,cwd);
 json_object_object_foreach(deps,key,value){(void)key;const char *r=string(value,"root",1);if(strlen(library_path)+strlen(r)+6>=sizeof library_path||strlen(command_path)+strlen(r)+6>=sizeof command_path)fail("Runtime path limit");strcat(library_path,r);strcat(library_path,"/lib:");strcat(command_path,r);strcat(command_path,"/bin:");}
 if(strlen(library_path)+strlen(root)+64>=sizeof library_path)fail("Library path limit");strcat(library_path,root);strcat(library_path,"/lib:/usr/lib:/lib");strcat(command_path,"/usr/bin:/bin");
 char *args[136]={0};unsigned count=0;const char *interpreter=string(entry,"interpreter",0);char program[4096];
 if(interpreter){char *spec=strdup(interpreter),*colon=strchr(spec,':');if(!colon)fail("Invalid interpreter");*colon++=0;json_object *r=field(deps,spec,json_type_object,1);char manifest[4096];runtime_manifest(manifest,spec,string(r,"root",1));json_object *rm=read_json(manifest);json_object *commands=field(rm,"commands",json_type_object,1);regular_inside(string(r,"root",1),string(commands,colon,1),0,program);args[count++]=colon;args[count++]=executable;}else{path(program,"%s",executable);args[count++]=executable;}
 json_object *arguments=field(entry,"args",json_type_array,0);if(arguments)for(size_t i=0;i<json_object_array_length(arguments);i++)args[count++]=(char *)json_object_get_string(json_object_array_get_idx(arguments,i));args[count]=NULL;
 char home[4096],config[4096],data[4096],cache[4096],state[4096],user[4096];path(user,STORE "/user/%s",id);directory(user,0711);if(chown(user,0,0)||chmod(user,0711))fail("Protect app directory container");
 char *destinations[]={home,config,data,cache,state};const char *names[]={"home","config","data","cache","state"};for(unsigned i=0;i<5;i++){path(destinations[i],"%s/%s",user,names[i]);directory(destinations[i],0700);if(chown(destinations[i],APP_UID,APP_UID))fail("Application ownership");}
 char log[4096];path(log,STORE "/logs/%s.log",id);int output=open(log,O_WRONLY|O_CREAT|O_APPEND|O_NOFOLLOW|O_CLOEXEC,0600);if(output<0)fail("Open app log");struct stat ls;if(fstat(output,&ls))fail("Log stat");if(ls.st_size>1024*1024&&ftruncate(output,0))fail("Rotate app log");int input=open("/dev/null",O_RDONLY|O_CLOEXEC);if(input<0||dup2(input,0)<0||dup2(output,1)<0||dup2(output,2)<0)fail("Application standard descriptors");
 /* Manifest worker (fd 5): started with the app's privileges, after the privilege drop below. */
 const char *worker=string(m,"worker",0);
 mp_startup_trace("app_run_paths_ready");
 const char *kind = string(m, "kind", 1);
 int emulator = !strcmp(kind, "emulator");
 json_object *resident_integration=field(m,"integration",json_type_object,0);
 int resident_start=rom&&!strcmp(rom,"@resident")&&resident_integration&&json_object_get_boolean(field(resident_integration,"resident",json_type_boolean,0));
 if(resident_start)rom=NULL;
 char core_path[4096],rom_path[1024];const char *image_profile="default";
 if(rom){
  const char *core=mp_library_default_core(rom);
  image_profile=core;
  if(!emulator||!mp_app_policy_allows("game-launch",id)||!core)fail("Unsupported game launch");
  /* eMMC todo 7.1/7.3: a valid ROM cache copy (rom-cache.h) is bound over the game's paths in a private mount
   * namespace, so the game runs from the device with or without the games card; otherwise a game from the card
   * is requested for the cache (copied later while Home is idle). */
  if(!mp_library_is_sd2(rom)){
   struct mp_rom_cache_entry cached;int card=mp_library_games_present(MP_GAMES_ROOT);
   if(mp_rom_cache_lookup(MP_DATA_ROOT,rom,card,&cached)){
    /* With the card present a failed bind is harmless: the card files are identical (size + mtime checked). */
    if(unshare(CLONE_NEWNS)||mount(NULL,"/",NULL,MS_REC|MS_SLAVE,NULL)||mp_rom_cache_bind(MP_DATA_ROOT,&cached,card)){
     if(!card)fail("Insert the games card to play this game");
     fprintf(stderr,"MinPocket: ROM cache bind: %s\n",strerror(errno));
    }else mp_startup_trace("app_rom_cache_bound");
   }else if(!card)fail("Insert the games card to play this game");
   if(card)(void)mp_rom_cache_request(MP_DATA_ROOT,rom);
  }
  int fd=mp_library_open_rom(MP_DATA_ROOT,MP_SD2_ROOT,rom);
  if(fd<0)fail("Game file is unavailable");
  close(fd);
  char relative_core[96];snprintf(relative_core,sizeof relative_core,"cores/%s_libretro.so",core);
  regular_inside(root,relative_core,0,core_path);
  int length=mp_library_is_sd2(rom)?
      snprintf(rom_path,sizeof rom_path,"%s/%s",MP_SD2_ROOT,rom+sizeof MP_SD2_ROM_PREFIX-1):
      snprintf(rom_path,sizeof rom_path,"%s/%s",MP_DATA_ROOT,rom);
  if(length<0||(size_t)length>=sizeof rom_path)fail("Game path limit");
  args[count++]="-L";args[count++]=core_path;args[count++]=rom_path;args[count]=NULL;
 }

 json_object *integration=field(m,"integration",json_type_object,0);
 const char *display=integration?string(integration,"display",0):NULL;
 int sdl=display&&!strcmp(display,"sdl2-v1");
 int sdk=integrated(m),graphical=display&&(!strcmp(display,"minpocket-v1")||sdl);
 if(sdk){int type=0;socklen_t length=sizeof type;if(getsockopt(3,SOL_SOCKET,SO_TYPE,&type,&length)||type!=SOCK_SEQPACKET)fail("SDK app requires the session channel");if(graphical){struct stat st;if(fstat(4,&st)||st.st_size!=2*960*720*4)fail("GUI requires the session surface");}}
 if (emulator) {
  directory(MP_SAVE_ROOT,0770);
  directory(MP_STATE_ROOT,0770);
 }
 char *env[40]={0};unsigned n=0;append_env(env,&n,"PATH",command_path);append_env(env,&n,"LD_LIBRARY_PATH",library_path);append_env(env,&n,"HOME",home);append_env(env,&n,"LANG","C.UTF-8");append_env(env,&n,"MP_APP_ID",id);append_env(env,&n,"MP_APP_VERSION",string(m,"version",1));append_env(env,&n,"MP_APP_ROOT",root);append_env(env,&n,"MP_DATA_ROOT",MP_DATA_ROOT);append_env(env,&n,"MP_SYSTEM_ROOT",MP_DATA_ROOT MP_DATA_SYSTEM);append_env(env,&n,"TMPDIR","/tmp");append_env(env,&n,"XDG_CONFIG_HOME",config);append_env(env,&n,"XDG_DATA_HOME",data);append_env(env,&n,"XDG_CACHE_HOME",cache);append_env(env,&n,"XDG_STATE_HOME",state);
 if (emulator) {
  append_env(env,&n,"MP_SAVE_ROOT",MP_SAVE_ROOT);
  append_env(env,&n,"MP_STATE_ROOT",MP_STATE_ROOT);
 }
 if(sdk)append_env(env,&n,"MP_SESSION_PROTOCOL","1");
 /* The sdl2 runtime on LD_LIBRARY_PATH carries SDL2 with the MinPocket video and audio drivers. */
 if(sdl){append_env(env,&n,"SDL_VIDEODRIVER","minpocket");append_env(env,&n,"SDL_AUDIODRIVER","minpocket");}
 if(resume)append_env(env,&n,"MP_APP_RESUME_TOKEN",resume);
 if(resident_start)append_env(env,&n,"MP_APP_RESIDENT","1");
 json_object *python=NULL,*sdk_runtime=NULL,*lua=NULL,*lua_binding=NULL;
 json_object_object_get_ex(deps,"minpocket-lua",&lua_binding);
 if(json_object_object_get_ex(deps,"python3.12",&python))append_env(env,&n,"PYTHONHOME",string(python,"root",1));
 if(json_object_object_get_ex(deps,"minpocket-sdk",&sdk_runtime)){const char *sdk_root=string(sdk_runtime,"root",1);char modules[4096];if(!strcmp(sdk_root,MP_SYSTEM_ROOT))path(modules,"%s",MP_SYSTEM_PYTHON);else path(modules,"%s/python",sdk_root);append_env(env,&n,"PYTHONPATH",modules);}
 if(json_object_object_get_ex(deps,"lua5.4",&lua)){char modules[8192];path(modules,"%s/share/lua/5.4/?.lua;%s/share/lua/5.4/?/init.lua",string(lua,"root",1),string(lua,"root",1));append_env(env,&n,"LUA_PATH_5_4",modules);path(modules,"%s/lib/lua/5.4/?.so;%s/lib/lua/5.4/?.so",lua_binding?string(lua_binding,"root",1):string(lua,"root",1),string(lua,"root",1));append_env(env,&n,"LUA_CPATH_5_4",modules);}
 /* GStreamer (SDK media): plugins and scanner from the pinned runtime, the plugin registry in the app's cache. */
 json_object *gstreamer;
 if(json_object_object_get_ex(deps,"gstreamer",&gstreamer)){const char *g=string(gstreamer,"root",1);char value[4096];append_env(env,&n,"MP_GSTREAMER_ROOT",g);path(value,"%s/plugins",g);append_env(env,&n,"GST_PLUGIN_SYSTEM_PATH",value);path(value,"%s/libexec/gst-plugin-scanner",g);append_env(env,&n,"GST_PLUGIN_SCANNER",value);path(value,"%s/gstreamer-1.0-registry.bin",cache);append_env(env,&n,"GST_REGISTRY",value);}
 int direct=integration&&emulator&&mp_app_policy_allows("direct-av",id)&&
            json_object_get_boolean(field(integration,"direct_av",json_type_boolean,0));
 int direct_volume=0;
 if(direct&&!resident_start){
  struct stat drm;
  if(fstat(MP_DIRECT_DRM_FD,&drm)||!S_ISCHR(drm.st_mode)||major(drm.st_rdev)!=226)
   fail("Direct AV requires the session DRM device");
  append_env(env,&n,"MP_DIRECT_DRM_FD","6");
  struct stat panel;
  int seals=fcntl(MP_DIRECT_VOLUME_FD,F_GET_SEALS);
  const int size_seals=F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL;
  if(seals>=0&&(seals&size_seals)==size_seals&&!fstat(MP_DIRECT_VOLUME_FD,&panel)&&
     S_ISREG(panel.st_mode)&&(panel.st_size==(off_t)sizeof(struct mp_direct_volume)||
     panel.st_size==(off_t)MP_DIRECT_AV_SIZE)){
   direct_volume=1;
   append_env(env,&n,"MP_DIRECT_VOLUME_FD","7");
  }
  if(!access("/run/minpocket-retroarch-profile",F_OK))
   append_env(env,&n,"MP_RETROARCH_LOG","1");
 }
 mp_startup_trace("app_run_exec_ready");
 struct mp_image_bundle image_bundle;mp_image_bundle_init(&image_bundle);
 json_object *image_declaration=NULL;
 if(!resident_start&&image_profile&&json_object_object_get_ex(m,"runtime_images",&image_declaration)) {
  int image_root=installed_image_root(record,m,id);
  if(image_root>=0) {
   mp_startup_trace("runtime_image_prepare_begin");
   if(mp_image_prepare(image_root,m,image_profile,&image_bundle)&&errno!=ENOENT)
    fprintf(stderr,"MinPocket: Optional runtime image unavailable; using startup fallback (%s).\n",strerror(errno));
   close(image_root);
   mp_startup_trace("runtime_image_prepare_end");
  }
 }
 int image_ready=-1;
 if(trace_resume&&sdk&&field(m,"startup_cache",json_type_object,0)){
  /* The log and input already have their standard-descriptor copies. */
  if(input>2)close(input);
  if(output>2)close(output);
  image_ready=image_bundle.count&&!mp_image_bundle_install(&image_bundle);
  if(!image_ready){
   mp_startup_trace("startup_capsule_fallback_begin");
   (void)mp_startup_boot_load_for(id,string(m,"version",1));
   mp_startup_trace("startup_capsule_fallback_end");
  }
 }
 /* Cache slot: serve this exact package (id, version, registry hash) from the read-only EROFS copy
  * at the same path, in a namespace of its own. Any mismatch runs the installed files. */
 if(slot_bind_app(id,string(m,"version",1),string(record,"sha256",1),root)&&trace_resume)mp_startup_trace("app_cache_slot_bound");
 start_log_writer();
 /* Supplementary groups: RetroArch's direct display/audio group; the hardware media group for apps that require
  * gstreamer (SDK media API). */
 gid_t groups[2];size_t group_count=0;
 if(direct)groups[group_count++]=MP_DIRECT_AV_GROUP;
 if(json_object_object_get_ex(deps,"gstreamer",NULL))groups[group_count++]=MP_MEDIA_GROUP;
 if(trace_resume)mp_startup_trace("app_privileges_begin");
 if(chdir(cwd)||setgroups(group_count,group_count?groups:NULL)||setgid(APP_UID)||setuid(APP_UID)||prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0))fail("Drop application privileges");umask(0007);
 /* T109: a worker with an active background job outlives its app. The session then passes the app's end of
  * that worker's channel back at fd 5 instead of a new worker being started. */
 if(worker&&!worker_attached){pid_t worker_pid;int job;if(mp_app_worker_start(root,worker,&worker_pid,&job))fail("App worker unavailable");
  if(mp_app_worker_handoff(worker_pid,job))fprintf(stderr,"MinPocket: worker job channel unavailable (%s)\n",strerror(errno));}
 if(trace_resume)mp_startup_trace("app_privileges_end");
 struct rlimit core={0,0};if(setrlimit(RLIMIT_CORE,&core))fail("Disable app core files");
 if(direct)close(5);
 if(resident_start){close(MP_DIRECT_DRM_FD);close(MP_DIRECT_VOLUME_FD);direct=0;}
 unsigned first=direct_volume?MP_DIRECT_VOLUME_FD+1:direct?MP_DIRECT_DRM_FD+1:worker?6u:sdk?5u:3u;
 if(image_ready<0)image_ready=image_bundle.count&&!mp_image_bundle_install(&image_bundle);
 if(image_ready)append_env(env,&n,"MP_APP_IMAGE_FD","17");
 struct mp_startup_header startup;
 json_object *startup_manifest=field(m,"startup_cache",json_type_object,0);
 if(trace_resume)mp_startup_trace("startup_metadata_check_begin");
 int startup_valid=!image_ready&&resume&&sdk&&startup_manifest&&!mp_startup_cache_inspect(MP_STARTUP_METADATA_FD,&startup)&&
    !strcmp(startup.app,id)&&!strcmp(startup.release,string(m,"version",1));
 if(trace_resume)mp_startup_trace("startup_metadata_check_end");
 if(startup_valid){
  /* Cache files live on writable Data. Bind every sealed executable to the
   * SHA-256 digests in the authoritative root-owned installed manifest. */
  json_object *hashes=field(startup_manifest,"files",json_type_object,1);
  if((unsigned)json_object_object_length(hashes)!=startup.count)startup_valid=0;
  for(unsigned i=0;startup_valid&&i<startup.count;i++){
   int fd=MP_STARTUP_FIRST_FD+(int)i,seals=fcntl(fd,F_GET_SEALS);struct stat st;
   const int required=F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL;
   if(seals<0||(seals&required)!=required||fstat(fd,&st)||!S_ISREG(st.st_mode)||(uint64_t)st.st_size!=startup.files[i].raw_bytes){startup_valid=0;break;}
   mp_startup_trace_file("startup_digest_map_begin",i,startup.files[i].name,(unsigned long long)st.st_size);
   void *data=mmap(NULL,(size_t)st.st_size,PROT_READ,MAP_PRIVATE,fd,0);if(data==MAP_FAILED){startup_valid=0;break;}
   mp_startup_trace_file("startup_digest_hash_begin",i,startup.files[i].name,(unsigned long long)st.st_size);
   unsigned char digest[32]={0};int error=mbedtls_sha256(data,(size_t)st.st_size,digest,0);
   mp_startup_trace_file("startup_digest_hash_end",i,startup.files[i].name,(unsigned long long)st.st_size);
   munmap(data,(size_t)st.st_size);
   mp_startup_trace_file("startup_digest_unmap_end",i,startup.files[i].name,(unsigned long long)st.st_size);
   char encoded[65];for(unsigned j=0;j<32;j++)snprintf(encoded+2*j,3,"%02x",digest[j]);
   const char *expected=string(hashes,startup.files[i].name,0);
   if(error||!expected||strcmp(encoded,expected))startup_valid=0;
  }
 }
 if(startup_valid){
  for(unsigned fd=first;fd<MP_STARTUP_METADATA_FD;fd++)close((int)fd);
  append_env(env,&n,"MP_APP_STARTUP_FD","8");first=MP_STARTUP_FIRST_FD+startup.count;
 }
 if(image_ready){for(unsigned fd=first;fd<MP_RUNTIME_IMAGE_METADATA_FD;fd++)close((int)fd);
  for(unsigned i=image_bundle.count;i<MP_RUNTIME_IMAGE_ROOTS;i++)close(MP_RUNTIME_IMAGE_FIRST_ROOT_FD+(int)i);
  first=MP_RUNTIME_IMAGE_FIRST_ROOT_FD+image_bundle.count;}
 if(trace_resume)mp_startup_trace("app_descriptor_cleanup_begin");
 if(syscall(SYS_close_range,first,~0u,0)&&errno==ENOSYS)for(int i=(int)first;i<1024;i++)close(i);
 if(trace_resume)mp_startup_trace("app_descriptor_cleanup_end");
 /* The app replaces this process (same PID): the session sees its real exit status and its signals reach it
  * directly. Output goes to minpocket-applog (start_log_writer). */
 if(trace_resume)mp_startup_trace("app_child_exec_begin");
#if MP_STARTUP_DIAGNOSTICS
 /* Diagnostic builds: with the marker on Data, run the resumed app under a strace placed by hand in the root-only
  * `apps` folder .diagnostics (Data is noexec). Otherwise sample it through /proc (low overhead). */
 if(trace_resume&&!access("/media/Data/System/Diagnostics/strace-resume",F_OK)&&!access(STORE "/.diagnostics/strace",X_OK)){
  /* strace passes the path as argv[0]: trace the interpreter's own applet link (/usr/bin/sh) so busybox keeps it. */
  char traced_program[4096];snprintf(traced_program,sizeof traced_program,"%s",program);
  if(args[0]&&!strchr(args[0],'/')){char *slash=strrchr(traced_program,'/');if(slash){snprintf(slash+1,sizeof traced_program-(size_t)(slash+1-traced_program),"%s",args[0]);if(access(traced_program,X_OK))snprintf(traced_program,sizeof traced_program,"%s",program);}}
  char *traced[160]={STORE "/.diagnostics/strace","-f","-ttt","-T","-s","96","-o","/tmp/minpocket-app.strace",traced_program};unsigned t=9;
  for(unsigned i=1;args[i]&&t<159;i++)traced[t++]=args[i];traced[t]=NULL;
  execve(traced[0],traced,env);
 }
 if(trace_resume)start_app_sampler();
#endif
 execve(program,args,env);
 fail("Execute app: %s",strerror(errno));
}

/* argv: SLOT managed:app[@VERSION] ID [ROM|@resident|""] [RESUME] (session/session.c). */
int main(int argc,char **argv)
{
 mp_startup_trace("runner_entry");
 {int type=0;socklen_t size=sizeof type;worker_attached=fcntl(5,F_GETFD)>=0&&!getsockopt(5,SOL_SOCKET,SO_TYPE,&type,&size)&&type==SOCK_SEQPACKET;}
 if(argc!=4&&argc!=5&&argc!=6)return 2;
 char *end;long slot=strtol(argv[1],&end,10);if(*end||slot<1||slot>7)return 2;
 char cgroup[128];snprintf(cgroup,sizeof cgroup,"/sys/fs/cgroup/minpocket/app%ld/cgroup.procs",slot);
 int fd=open(cgroup,O_WRONLY|O_CLOEXEC);if(fd<0)return failure(1);
 char pid[32];int n=snprintf(pid,sizeof pid,"%ld",(long)getpid());
 if(write(fd,pid,(size_t)n)!=n){int error=errno;close(fd);errno=error;return failure(2);}close(fd);
 const char *version=NULL;
 if(!strncmp(argv[2],"managed:app@",12)&&argv[2][12])version=argv[2]+12;
 else if(strcmp(argv[2],"managed:app")){errno=EINVAL;return failure(14);}
 umask(0022);
 platform_json_init();
 if(geteuid()!=0)fail("App launcher requires root");
 /* Recover an interrupted runtime-image producer before preparing images (as appctl did per launch). */
 unsigned recovered=0,busy=0;
 if(mp_image_recover(&recovered,&busy))fprintf(stderr,"MinPocket: Runtime image recovery incomplete (%s).\n",strerror(errno));
 run_app(argv[3],argc>=5?argv[4]:NULL,argc==6?argv[5]:NULL,version);
 return 1;
}
