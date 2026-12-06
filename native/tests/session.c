/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#ifndef MP_CHECKPOINT_DIRECTORY
#define MP_CHECKPOINT_DIRECTORY "/tmp/minpocket-checkpoint-session-test"
#endif
#define MP_INSTALL_REVIEW_FILE "/tmp/minpocket-session-test-install-review"
#define MP_INSTALL_RESULT_FILE "/tmp/minpocket-session-test-install-result"
#define MP_PENDING_APPS_FILE "/tmp/minpocket-session-test-pending-apps"
#define MP_AUTOMATION_FILE "/tmp/minpocket-session-test-automation"
#define MP_AUTOMATION_TEST_START automation_fixture_start
struct mp_session;static int automation_fixture_start(struct mp_session *,const char *);
#include <sys/vfs.h>
#include <string.h>
#include "../apps/package.h"
struct mp_packages;
static int session_catalog_fixture,session_catalog_calls,session_catalog_fail;
static int session_fixture_packages_scan(struct mp_packages *,const char *);
static int session_storage_fixture;
static int session_fixture_statfs(const char *path,struct statfs *out)
{
 if(session_storage_fixture&&!strcmp(path,"/var/lib/minpocket/applications")){memset(out,0,sizeof *out);out->f_type=0xef53;return 0;}
 return statfs(path,out);
}
#define statfs(path,out) session_fixture_statfs(path,out)
#define mp_packages_scan session_fixture_packages_scan
#include <assert.h>
#include <signal.h>
#include <unistd.h>
#include <spawn.h>
#include <stdio.h>
static int bootstrap_fixture_spawn,bootstrap_fixture_spawn_count,bootstrap_fixture_spawn_error;
static int image_fixture_spawn,image_fixture_spawn_count;
static int install_fixture_spawn,install_fixture_spawned;static char install_fixture_argv[4][1024];
static int session_fixture_spawn(pid_t *pid,const char *path,const posix_spawn_file_actions_t *actions,
 const posix_spawnattr_t *attributes,char *const argv[],char *const env[])
{
 if(install_fixture_spawn&&!strcmp(path,"/sbin/minpocket-appctl")&&argv[1]&&
    (!strcmp(argv[1],"inspect")||!strcmp(argv[1],"install-checked")||!strcmp(argv[1],"pending"))){
  int end=0;for(unsigned i=0;i<4;i++){if(!argv[i])end=1;snprintf(install_fixture_argv[i],sizeof install_fixture_argv[i],"%s",end?"":argv[i]);}
  install_fixture_spawned++;*pid=2147483000+install_fixture_spawned;return 0;
 }
 if(image_fixture_spawn&&!strcmp(path,"/sbin/minpocket-appctl")) {
  assert(!strcmp(argv[1],"recover-images"));
  *pid=2147482800+(++image_fixture_spawn_count);return 0;
 }
 if(bootstrap_fixture_spawn&&!strcmp(path,"/sbin/minpocket-appctl")){
  assert(!strcmp(argv[1],"mount"));bootstrap_fixture_spawn_count++;
  if(bootstrap_fixture_spawn_error)return bootstrap_fixture_spawn_error;
  *pid=2147482990;return 0;
 }
 return posix_spawn(pid,path,actions,attributes,argv,env);
}
#define posix_spawn session_fixture_spawn
static pid_t resident_shutdown_fixture_pid;
static unsigned resident_shutdown_fixture_terms;
static int session_fixture_kill(pid_t pid,int signal)
{
 if(resident_shutdown_fixture_pid&&pid==-resident_shutdown_fixture_pid){assert(signal==SIGTERM);resident_shutdown_fixture_terms++;return 0;}
 return kill(pid,signal);
}
#define kill(pid,signal) session_fixture_kill(pid,signal)
#include <errno.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <stdarg.h>
static int managed_fixture_mkdir_active,managed_fixture_cgroup_attempts;
static unsigned managed_fixture_device_attempts;
static int managed_fixture_mkdir(const char *path,mode_t mode)
{
 static const char prefix[]="/sys/fs/cgroup/minpocket/app";
 if(managed_fixture_mkdir_active&&!strncmp(path,prefix,sizeof prefix-1)){
  managed_fixture_cgroup_attempts++;errno=EACCES;return -1;
 }
 return mkdir(path,mode);
}
static int managed_fixture_lstat(const char *path,struct stat *out)
{
 if(managed_fixture_mkdir_active&&!strcmp(path,"/var/lib/minpocket/applications/logs/system.log")){
  errno=ENOENT;return -1;
 }
 if(managed_fixture_mkdir_active&&(!strncmp(path,"/dev/dri/",9)||
    !strcmp(path,"/dev/mali0")||!strncmp(path,"/dev/snd/",9)||
    !strncmp(path,"/dev/dma_heap/",14))){
  managed_fixture_device_attempts++;errno=ENOENT;return -1;
 }
 return lstat(path,out);
}
extern int __real_open(const char *path,int flags,...);
int __wrap_open(const char *path,int flags,...)
{
 mode_t mode=0;
 if(flags&O_CREAT){va_list ap;va_start(ap,flags);mode=(mode_t)va_arg(ap,int);va_end(ap);}
 if(managed_fixture_mkdir_active&&!strcmp(path,"/var/lib/minpocket/applications/logs/system.log")){
  errno=ENOENT;return -1;
 }
 return __real_open(path,flags,mode);
}
#define mkdir(path,mode) managed_fixture_mkdir(path,mode)
#define lstat(path,out) managed_fixture_lstat(path,out)
#include "../session/session.c"
#undef mkdir
#undef lstat
#undef posix_spawn
#undef kill
#undef statfs
#undef mp_packages_scan
#include "../session/audio-policy.h"
#include "../session/audio-timing.h"
#include <assert.h>
static int session_fixture_packages_scan(struct mp_packages *packages,const char *root)
{
 if(!session_catalog_fixture)return mp_packages_scan(packages,root);
 assert(!strcmp(root,MP_NATIVE_CATALOG));session_catalog_calls++;
 if(session_catalog_fail){session_catalog_fail=0;errno=ENOENT;return -1;}
 packages->generation++;return 0;
}
static void catalog_event(void *context,const char *topic,int value)
{(void)value;if(!strcmp(topic,"system.storage.ready"))(*(unsigned *)context)++;}
static void catalog_ready_test(void)
{
 session_catalog_fixture=1;session_catalog_calls=0;
 /* The barrier adds one real setup retry; intercept it before file actions
  * can create a log in the Linux test host namespace. */
 bootstrap_fixture_spawn=1;bootstrap_fixture_spawn_error=EIO;
 unsigned storage_events=0;
 struct mp_session *m=calloc(1,sizeof *m);assert(m);m->count=1;m->apps[0].descriptor.id="home";
 m->packages.notify=-1;m->packages_ready=1;m->boot_checked=1;m->initial_events=1;m->platform_pid=12345;
 m->services=mp_services_open((struct mp_service_host){.context=&storage_events,.event=catalog_event},"/tmp");assert(m->services);
 m->scan_at=10;
 late_apps(m,100);
 assert(session_catalog_calls==1&&m->packages.generation==1);
 assert(mp_session_child(m,12345,0)&&!m->platform_pid&&!m->packages.generation);
 m->next_discovery=0;
 int before=session_catalog_calls;late_apps(m,102);
 assert(session_catalog_calls==before+1&&m->packages.generation==1&&!m->scan_at&&storage_events==1&&!m->initial_events);
 late_apps(m,103);assert(session_catalog_calls==before+1&&storage_events==1);
 /* Coalesced installation notification still requires a later fresh scan. */
 m->scan_at=104;late_apps(m,104);assert(session_catalog_calls==before+2&&m->packages.generation==2&&!m->scan_at);
 /* Failed platform startup cannot publish a stale generation. A failed scan
  * preserves the existing bounded retry path and does not replay readiness. */
 m->platform_pid=12346;m->next_discovery=999999;m->packages.generation=3;
 assert(mp_session_child(m,12346,1<<8)&&!m->packages.generation);
 m->next_discovery=0;
 session_catalog_fail=1;before=session_catalog_calls;late_apps(m,105);
 assert(session_catalog_calls==before+1&&!m->packages.generation&&storage_events==1);
 late_apps(m,1106);assert(session_catalog_calls==before+2&&m->packages.generation==1&&storage_events==1);
 mp_services_close(m->services);free(m);session_catalog_fixture=0;
 bootstrap_fixture_spawn=0;bootstrap_fixture_spawn_error=0;
}
static void startup_safety_test(void)
{
 struct mp_session *m=calloc(1,sizeof *m);assert(m);
 m->count=1;m->apps[0].descriptor.id="home";m->server=m->audio_fd=m->watchdog_fd=-1;m->packages.notify=-1;
 for(unsigned i=0;i<4;i++)m->admin[i]=-1;
 m->audio_restarts=3;m->next_report=m->next_beat=m->next_discovery=UINT64_MAX;
 /* Real empty service host: publishing before bootstrap/catalog completion
  * would lose an activation event. Preserve and coalesce it until readiness. */
 m->services=mp_services_open((struct mp_service_host){0},"/tmp");assert(m->services);
 m->platform_pid=123;m->packages.generation=1;mp_session_emit(m,"system.storage.ready",1);
 assert(!strcmp(m->pending_events[0].name,"system.storage.ready")&&m->pending_events[0].value==1);
 m->platform_pid=0;m->packages.generation=0;mp_session_emit(m,"system.storage.ready",2);
 assert(m->pending_events[0].value==2);mp_services_close(m->services);m->services=NULL;
 assert(mp_session_storage_idle(m));m->platform_pid=1;assert(!mp_session_storage_idle(m));m->platform_pid=0;
 m->storage_pid=1;assert(!mp_session_storage_idle(m));m->storage_pid=0;
 m->module_job.pid=1;assert(!mp_session_storage_idle(m)&&!mp_session_can_restart(m));m->module_job.pid=0;
 m->image_recovery.pid=1;assert(!mp_session_storage_idle(m)&&!mp_session_can_restart(m));m->image_recovery.pid=0;
 m->image_recovery.waiting=1;assert(!mp_session_storage_idle(m)&&!mp_session_can_restart(m));m->image_recovery.waiting=0;
 m->count=2;m->apps[1].pid=1;assert(!mp_session_storage_idle(m));m->apps[1].pid=0;m->count=1;
 mp_session_expect_boot_resume(m,1);assert(m->boot_deadline>mp_session_now_ms());m->boot_deadline=100;
 (void)mp_session_tick(m,99);assert(!m->boot_checked&&mp_session_boot_resuming(m));
 (void)mp_session_tick(m,100);assert(m->boot_checked&&m->boot_disarm&&m->boot_error==ETIMEDOUT&&!mp_session_boot_resuming(m));
 unsigned notices=m->notifications.count;(void)mp_session_tick(m,101);assert(m->notifications.count==notices);
 free(m);
}
static void image_recovery_dispatch_test(void)
{
 struct mp_session *m=calloc(1,sizeof *m);assert(m);m->count=1;m->apps[0].descriptor.id="home";
 image_fixture_spawn=1;image_fixture_spawn_count=0;
 char report[8192];assert(status(m,report,sizeof report)>0&&strstr(report,"\"image_recovery\":{\"pid\":0,\"waiting\":false,\"queued\":false,\"timed_out\":false}"));
 image_recovery_request(m);pid_t first=m->image_recovery.pid;assert(first>0&&image_fixture_spawn_count==1);
 /* A real orphan-child death coalesces while the recovery helper is active. */
 assert(!mp_session_child(m,2147482700,0)&&m->image_recovery.again&&image_fixture_spawn_count==1);
 assert(mp_session_child(m,first,0)&&m->image_recovery.pid!=first&&image_fixture_spawn_count==2);
 pid_t second=m->image_recovery.pid;assert(mp_session_child(m,second,75<<8)&&!m->image_recovery.pid&&m->image_recovery.waiting);
 assert(status(m,report,sizeof report)>0&&strstr(report,"\"image_recovery\":{\"pid\":0,\"waiting\":true"));
 assert(!mp_session_storage_idle(m)&&!mp_session_can_restart(m));
 assert(!mp_session_child(m,2147482701,0)&&m->image_recovery.pid>0&&!m->image_recovery.waiting&&image_fixture_spawn_count==3);
 assert(mp_session_child(m,m->image_recovery.pid,0)&&mp_session_storage_idle(m)&&mp_session_can_restart(m));
 image_fixture_spawn=0;free(m);
}

static void resident_policy_test(void)
{
 struct mp_session *m=calloc(1,sizeof *m);assert(m);m->count=3;
 m->apps[1].descriptor.emulator=1;m->apps[2].descriptor.emulator=1;
 m->apps[1].pid=1;m->apps[1].resident=1;m->apps[1].state=MP_APP_BACKGROUND;
 assert(emulator_available(m,2));m->apps[1].resident_active=1;assert(!emulator_available(m,2));
 m->apps[1].resident_active=0;
 int control[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,control));m->apps[1].control_fd=control[0];
 struct mp_packet ready={.type=MP_APP_RESIDENT_READY,.b=5};assert(!send_message(control[1],&ready,MP_PACKET_HEADER));
 resident_poll(m,1,100);assert(m->apps[1].resident_ready&&m->apps[1].resident_cores==5&&m->apps[1].ready);
 int descriptors[3];for(unsigned j=0;j<3;j++){descriptors[j]=memfd_create("resident-test",MFD_CLOEXEC);assert(descriptors[j]>=0);}
 struct mp_packet request={.type=MP_APP_RESIDENT_ACTIVATE,.c=3};memcpy(request.text,"abc",4);
 assert(!resident_send_fds(control[0],&request,offsetof(struct mp_packet,text)+4,descriptors));
 char ancillary[CMSG_SPACE(sizeof descriptors)];struct iovec iov={&ready,sizeof ready};struct msghdr message={.msg_iov=&iov,.msg_iovlen=1,.msg_control=ancillary,.msg_controllen=sizeof ancillary};
 assert(recvmsg(control[1],&message,MSG_CMSG_CLOEXEC)==(ssize_t)(offsetof(struct mp_packet,text)+4));
 struct cmsghdr *c=CMSG_FIRSTHDR(&message);assert(c&&c->cmsg_type==SCM_RIGHTS&&c->cmsg_len==CMSG_LEN(sizeof descriptors));
 int received[3];memcpy(received,CMSG_DATA(c),sizeof received);
 for(unsigned j=0;j<3;j++){assert(fcntl(received[j],F_GETFD)&FD_CLOEXEC);close(received[j]);close(descriptors[j]);}
 close(control[0]);close(control[1]);free(m);
}

/* The gameplay FINISHED reply must retire a shutdown-only resident host.
 * No test signal reaches another process. Reaping remains the storage gate. */
static void resident_shutdown_test(void)
{
 for(unsigned mode=0;mode<5;mode++){
  struct mp_session *m=calloc(1,sizeof *m);assert(m);m->count=2;m->audio_fd=-1;
  m->services=mp_services_open((struct mp_service_host){0},"/tmp");assert(m->services);
  struct app *a=&m->apps[1];a->descriptor.id="org.minpocket.test.resident";a->descriptor.emulator=1;
  a->pid=2147483000;a->fd=-1;a->resident=1;a->resident_active=1;a->resident_serial=3;a->state=MP_APP_BACKGROUND;
  int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));a->control_fd=pair[0];
  m->power_action=mode<2?0:mode==2?MP_POWER_SLEEP:MP_POWER_SHUTDOWN;
  a->manual_stop=mode==1||mode==2||mode==4;m->checkpoint_committed=1;
  resident_shutdown_fixture_pid=a->pid;resident_shutdown_fixture_terms=0;
  resident_poll(m,1,100);assert(a->resident_active&&!resident_shutdown_fixture_terms);
  struct mp_packet done={.type=MP_APP_RESIDENT_FINISHED,.serial=3,.a=0};assert(!send_message(pair[1],&done,MP_PACKET_HEADER));
  resident_poll(m,1,101);assert(!a->resident_active&&!mp_session_storage_idle(m));
#if MP_RESIDENT_SHUTDOWN_STOP
  if(mode==4){
   assert(resident_shutdown_fixture_terms==1&&a->state==MP_APP_STOPPING&&a->stop_deadline);
   assert(m->checkpoint_committed&&!m->checkpoint_error);
   assert(mp_session_child(m,a->pid,0)&&mp_session_storage_idle(m));
   assert(m->checkpoint_committed&&!m->checkpoint_error);
  }else
#endif
  {assert(!resident_shutdown_fixture_terms&&a->state==MP_APP_BACKGROUND&&a->ready);close(pair[0]);}
  close(pair[1]);resident_shutdown_fixture_pid=0;mp_services_close(m->services);free(m);
 }
}

/* Stopping a game in a warm host (sessionctl stop, switcher X) must not signal the host's process group: the game
 * gets QUIT and, through the host, SIGTERM; it saves and finishes; the host stays warm and is not left stopping. */
static void resident_stop_game_test(void)
{
 struct mp_session *m=calloc(1,sizeof *m);assert(m);m->count=2;m->audio_fd=-1;
 m->services=mp_services_open((struct mp_service_host){0},"/tmp");assert(m->services);
 struct app *a=&m->apps[1];a->descriptor.id="org.minpocket.test.resident";a->descriptor.emulator=1;
 a->pid=2147482900;a->resident=1;a->resident_active=1;a->resident_serial=5;a->state=MP_APP_BACKGROUND;
 int game[2],control[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,game));assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,control));
 a->fd=game[0];a->control_fd=control[0];
 resident_shutdown_fixture_pid=a->pid;resident_shutdown_fixture_terms=0;
 a->manual_stop=1;terminate(m,1,0);
 assert(!resident_shutdown_fixture_terms&&a->state==MP_APP_STOPPING&&a->stop_deadline&&a->resident_active);
 struct mp_packet p;assert(recv(game[1],&p,sizeof p,MSG_DONTWAIT)>=(ssize_t)MP_PACKET_HEADER&&p.type==MP_APP_QUIT);
 assert(recv(control[1],&p,sizeof p,MSG_DONTWAIT)>=(ssize_t)MP_PACKET_HEADER&&p.type==MP_APP_RESIDENT_CANCEL);
 struct mp_packet done={.type=MP_APP_RESIDENT_FINISHED,.serial=5,.a=0};assert(!send_message(control[1],&done,MP_PACKET_HEADER));
 resident_poll(m,1,mp_session_now_ms());
 assert(!a->resident_active&&a->state==MP_APP_BACKGROUND&&a->ready&&!a->stop_requested&&!a->stop_deadline);
 assert(!resident_shutdown_fixture_terms&&a->pid);
 close(game[1]);close(control[0]);close(control[1]);resident_shutdown_fixture_pid=0;mp_services_close(m->services);free(m);
}

/* T106: a game suspended behind Home (or another app) is not the checkpoint target. Shutdown quits it normally
 * first (QUIT + RESIDENT_CANCEL, the T103 path, so it writes its automatic save state) and waits for it; its end is
 * not a checkpoint failure. */
static int suspended_fixture_closes;
static void suspended_fixture_close(void *context){(void)context;++suspended_fixture_closes;}
static void suspended_game_shutdown_test(void)
{
 struct mp_session *m=calloc(1,sizeof *m);assert(m);m->count=2;m->audio_fd=-1;
 m->services=mp_services_open((struct mp_service_host){0},"/tmp");assert(m->services);
 m->direct_av.close=suspended_fixture_close;
 struct app *a=&m->apps[1];a->descriptor.id="org.minpocket.test.resident";a->descriptor.emulator=1;
 a->pid=2147482800;a->resident=1;a->resident_active=1;a->resident_serial=7;a->state=MP_APP_SUSPENDED;a->ready=1;a->power_watch=1;
 int game[2],control[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,game));assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,control));
 a->fd=game[0];a->control_fd=control[0];m->direct_slot=1;m->foreground=0;
 resident_shutdown_fixture_pid=a->pid;resident_shutdown_fixture_terms=0;
 mp_session_power_begin(m,MP_POWER_SHUTDOWN,1000);
 assert(a->state==MP_APP_STOPPING&&a->power_quit&&(m->power_waiting&2u)&&!m->checkpoint_error);
 struct mp_packet p;assert(recv(game[1],&p,sizeof p,MSG_DONTWAIT)>=(ssize_t)MP_PACKET_HEADER&&p.type==MP_APP_QUIT);
 assert(recv(game[1],&p,sizeof p,MSG_DONTWAIT)<0); /* no POWER_PREPARE: it quits instead of checkpointing */
 assert(recv(control[1],&p,sizeof p,MSG_DONTWAIT)>=(ssize_t)MP_PACKET_HEADER&&p.type==MP_APP_RESIDENT_CANCEL);
 assert(!mp_session_power_ready(m,1001));
 struct mp_packet done={.type=MP_APP_RESIDENT_FINISHED,.serial=7,.a=0};assert(!send_message(control[1],&done,MP_PACKET_HEADER));
 resident_poll(m,1,1002);
 assert(!a->power_quit&&!(m->power_waiting&2u)&&mp_session_power_ready(m,1002)&&!mp_session_power_error(m,1002));
 assert(suspended_fixture_closes==1&&!m->direct_slot);
 mp_session_power_end(m,0);
 close(game[1]);close(control[0]);close(control[1]);resident_shutdown_fixture_pid=0;mp_services_close(m->services);free(m);
}

/* Reaping can precede reading the queued READY refusal. A reserved startup
 * failure must preserve a pending foreground request without retrying the
 * unavailable background service. This fixture sends no process signals. */
static void resident_refusal_reap_test(void)
{
 for(unsigned mode=0;mode<11;mode++){
  struct mp_session *m=calloc(1,sizeof *m);assert(m);m->count=2;m->audio_fd=-1;
  char directory[]="/tmp/minpocket-resident-refusal-XXXXXX";assert(mkdtemp(directory));
  m->services=mp_services_open((struct mp_service_host){0},directory);assert(m->services);
  struct app *a=&m->apps[1];a->descriptor.id="org.minpocket.test.resident";a->descriptor.emulator=1;
  a->pid=2147482700;a->fd=-1;a->resident=mode!=8;a->resident_active=mode!=4;
  a->resident_ready=mode==6;a->resident_disabled=mode==7;a->manual_stop=mode==5;
  a->installed=1;a->package.restart=1;a->package.background=1;a->state=MP_APP_BACKGROUND;
  int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_NONBLOCK|SOCK_CLOEXEC,0,pair));a->control_fd=pair[0];
  if(mode==1){struct mp_packet refusal={.type=MP_APP_RESIDENT_READY,.a=ENOTSUP};assert(!send_message(pair[1],&refusal,MP_PACKET_HEADER));}
  int code=mode==2?127:mode==3?125:mode==7?137:mode==9?0:126;
  int raw=mode==10?SIGSEGV:code<<8;
  image_fixture_spawn=1;managed_fixture_mkdir_active=1;
  assert(mp_session_child(m,a->pid,raw));
  managed_fixture_mkdir_active=0;image_fixture_spawn=0;
  int refused=mode==0||mode==1||mode==2||mode==4||mode==5||mode==7;
  assert(a->resident_disabled==refused);
  assert(a->resident_retry==(refused&&mode!=4&&mode!=5));
  assert((a->restart_at!=0)==((refused&&mode!=4&&mode!=5)||(!refused&&code!=0)));
  assert(!a->pid&&a->state==MP_APP_CLOSED&&a->fd==-1&&a->control_fd==-1);
  int expected_exit=mode==10?128+SIGSEGV:code;
  if(a->exit_status!=expected_exit)fprintf(stderr,"resident refusal mode=%u actual_exit=%d expected_exit=%d\n",mode,a->exit_status,expected_exit);
  assert(a->exit_status==expected_exit);
  if(a->resident)assert(fcntl(pair[0],F_GETFD)<0&&errno==EBADF);else close(pair[0]);
  close(pair[1]);mp_services_close(m->services);free(m);assert(!rmdir(directory));
 }
}

static unsigned fixture_stick(void *context, int active, int32_t *axes)
{
 if(!active)return 0;
 axes[ABS_X]=*(const int *)context;
 return 1u << ABS_X;
}
static struct mp_packet reply(int fd)
{
 struct mp_packet p={0};
 assert(recv(fd,&p,sizeof p,MSG_DONTWAIT)>=(ssize_t)MP_PACKET_HEADER);
 assert(p.magic==MP_SESSION_MAGIC);
 return p;
}

static void request(struct mp_session *m,unsigned slot,int action,int argument,const char *value)
{
 size_t length=value?strlen(value):0,at=offsetof(struct mp_packet,text);
 struct mp_packet p={.serial=42,.a=action,.b=argument,.c=(int)length};
 if(length)memcpy((char *)&p+at,value,length);
 system_request(m,slot,&p,at+length<MP_PACKET_HEADER?MP_PACKET_HEADER:at+length,100);
}

static void system_services_test(void)
{
 struct mp_session *m=calloc(1,sizeof *m);
 int first[2],second[2];
 assert(m&&!socketpair(AF_UNIX,SOCK_SEQPACKET,0,first)&&!socketpair(AF_UNIX,SOCK_SEQPACKET,0,second));
 m->count=3;m->foreground=1;
 m->apps[1].fd=first[0];m->apps[1].pid=101;m->apps[1].ready=1;
 m->apps[2].fd=second[0];m->apps[2].pid=102;m->apps[2].ready=1;
 request(m,1,MP_SYSTEM_CLIPBOARD_SET,0,"Copied name");
 assert(reply(first[1]).a==0);
 request(m,2,MP_SYSTEM_CLIPBOARD_GET,0,NULL);
 assert(reply(second[1]).a==EACCES);
 m->foreground=2;
 request(m,2,MP_SYSTEM_CLIPBOARD_GET,0,NULL);
 struct mp_packet clipboard=reply(second[1]);
 assert(clipboard.serial==42&&clipboard.c==11&&!memcmp(clipboard.text,"Copied name",11));
 request(m,1,MP_SYSTEM_CLIPBOARD_SET,0,"background");
 assert(reply(first[1]).a==EACCES);
 request(m,2,MP_SYSTEM_STORAGE_UNMOUNT,0,"../../");
 assert(reply(second[1]).a==EINVAL);
 request(m,1,MP_SYSTEM_STORAGE_EJECT,0,NULL);
 assert(reply(first[1]).a==EACCES);
 request(m,1,MP_SYSTEM_STORAGE_LIST,0,NULL);
 assert(reply(first[1]).c>=11);
 request(m,1,MP_SYSTEM_NETWORK_STATUS,0,NULL);
 assert(reply(first[1]).text[0]==MP_NETWORK_OFFLINE);
 request(m,1,MP_SYSTEM_NETWORK_PROBE,443,"bad-address");
 assert(reply(first[1]).a==EINVAL);

 int listener=socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC,0);
 assert(listener>=0);
 struct sockaddr_in local={.sin_family=AF_INET,.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
 assert(!bind(listener,(struct sockaddr *)&local,sizeof local)&&!listen(listener,1));
 socklen_t length=sizeof local;
 assert(!getsockname(listener,(struct sockaddr *)&local,&length));
 request(m,1,MP_SYSTEM_NETWORK_PROBE,ntohs(local.sin_port),"127.0.0.1");
 if(m->apps[1].network_deadline){
  struct pollfd signal={m->apps[1].network_fd,POLLOUT,0};
  assert(poll(&signal,1,1000)==1);
  system_tick(m,1100);
 }
 assert(reply(first[1]).a==0);
 close(listener);

 request(m,1,MP_SYSTEM_POWER_WATCH,1,NULL);
 assert(!reply(first[1]).a);
 mp_session_power_begin(m,MP_POWER_SLEEP,1000);
 struct mp_packet notice=reply(first[1]);
 assert(notice.type==MP_APP_POWER_PREPARE&&notice.a==MP_POWER_SLEEP&&notice.b==2000);
 assert(!mp_session_power_ready(m,2999)&&mp_session_power_ready(m,3000));
 request(m,1,MP_SYSTEM_POWER_ACK,(int)notice.serial,NULL);
 assert(!reply(first[1]).a&&mp_session_power_ready(m,1001));
 mp_session_power_end(m,1);
 assert(reply(first[1]).type==MP_APP_POWER_RESUMED);

 char vault[]="/tmp/minpocket-vault-test.XXXXXX";
 assert(mkdtemp(vault));
 struct app *a=&m->apps[1],*b=&m->apps[2];
 char value[MP_SYSTEM_DATA_MAX];
 size_t written=0;
 assert(secret_io(vault,a,MP_SYSTEM_SECRET_SET,"token\0a",7,value,&written)==EACCES);
 a->installed=b->installed=1;
 strcpy(a->package.id,"test.first");strcpy(b->package.id,"test.second");
 assert(secret_io(vault,a,MP_SYSTEM_SECRET_SET,"../a\0x",6,value,&written)==EINVAL);
 assert(!secret_io(vault,a,MP_SYSTEM_SECRET_SET,"token\0a",7,value,&written));
 assert(!secret_io(vault,a,MP_SYSTEM_SECRET_GET,"token",6,value,&written));
 assert(written==1&&value[0]=='a');
 assert(secret_io(vault,b,MP_SYSTEM_SECRET_GET,"token",6,value,&written)==ENOENT);
 assert(!secret_io(vault,a,MP_SYSTEM_SECRET_DELETE,"token",6,value,&written));
 char directory[128];
 snprintf(directory,sizeof directory,"%s/test.first",vault);assert(!rmdir(directory));
 snprintf(directory,sizeof directory,"%s/test.second",vault);assert(!rmdir(directory));
 assert(!rmdir(vault));
 close(first[0]);close(first[1]);close(second[0]);close(second[1]);free(m);
}

static void app_tile_art_test(void)
{
 static uint32_t pixels[960*720];
 const struct mp_font_surface surface={pixels,960,720,1,960};
 uint32_t icon[]={0x123456};
 uint32_t banner[]={0x111111,0x234567,0x345678,0x222222};
 struct mp_package p={
  .color=0x293755,
  .icon_art={.pixels=icon,.width=1,.height=1,.attempted=1},
  .banner_art={.pixels=banner,.width=4,.height=1,.attempted=1},
 };
 tile(&surface,&p,"Test",60,210,0,1,0,240,144);
 assert(pixels[210*960+60]==banner[1]&&pixels[353*960+299]==banner[1]);
 static uint32_t unfocused[960*720];
 memcpy(unfocused,pixels,sizeof pixels);
 memset(pixels,0,sizeof pixels);
 tile(&surface,&p,"Test",60,210,1,1,0,240,144);
 unsigned caption_pixels=0;
 for(unsigned y=0;y<720;y++)for(unsigned x=0;x<960;x++){
  unsigned i=y*960+x;
  int inside=x>=60&&x<300&&y>=210&&y<354;
  if(inside&&(x<63||x>=297||y<213||y>=351)){
   assert(pixels[i]==mp_theme_default.colors.boundary);
  }else if(y>=372&&unfocused[i]==mp_theme_default.colors.muted){
   assert(pixels[i]==mp_theme_default.colors.status_text);
   caption_pixels++;
  }else{
   assert(pixels[i]==unfocused[i]);
  }
 }
 assert(caption_pixels);

 tile(&surface,&p,"Test",60,210,0,0,0,240,144);
 assert(pixels[210*960+60]==p.color&&pixels[210*960+180]==icon[0]);
 p.banner_art=(struct mp_app_art){0};
 tile(&surface,&p,"Test",60,210,0,1,0,240,144);
 assert(pixels[210*960+180]==icon[0]);
}

static const char *text_accepted(void *context,const char *const *values,unsigned count)
{int *accepted=context;assert(count==1&&!strcmp(values[0],"Fixture"));(*accepted)++;return NULL;}
static void root_keyboard_test(void)
{
 struct mp_session *m=calloc(1,sizeof *m);assert(m);m->audio_fd=-1;int accepted=0;
 struct mp_keyboard_field field={"Network name","Fixture",MP_KEYBOARD_TEXT,0};
 assert(!mp_session_text_active(m)&&!m->root_keyboard);assert(!mp_session_text_entry(m,&field,1,"Network","Connect",text_accepted,&accepted));assert(mp_session_text_active(m));
 struct input_event event={.type=EV_KEY,.code=BTN_MODE,.value=1};assert(mp_session_input(m,&event)&&!m->mode_held&&!m->switcher);
 event.code=BTN_START;event.value=2;assert(mp_session_input(m,&event)&&!accepted&&mp_session_text_active(m));
 event.value=1;assert(mp_session_input(m,&event)&&accepted==1&&!mp_session_text_active(m));event.value=0;assert(!mp_session_input(m,&event));
 m->foreground=1;assert(mp_session_text_entry(m,&field,1,"Network","Connect",text_accepted,&accepted)<0);m->foreground=0;
 mp_keyboard_destroy(m->root_keyboard);free(m);
}

static void sound_feedback_test(void)
{
 struct mp_session *m=calloc(1,sizeof *m);int audio[2],app[2];assert(m&&!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_NONBLOCK,0,audio)&&!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_NONBLOCK,0,app));m->audio_fd=audio[0];m->count=2;m->nav_sound=m->notification_sound=1;m->notification_tone=MP_NOTIFICATION_SOUND_DEFAULT;m->notification_volume=100;
 for(int id=0;id<MP_NAV_SOUND_COUNT;id++){m->nav_tone=id;audio_settings(m);struct mp_packet config=reply(audio[1]);assert(config.type==MP_AUDIO_SETTINGS&&config.serial==(unsigned)id&&config.b==1);}
 for(int level=0;level<=100;level+=25){m->nav_volume=level;audio_settings(m);struct mp_packet config=reply(audio[1]);struct mp_interface_mix mix;memcpy(&mix,config.text,sizeof mix);assert(config.type==MP_AUDIO_SETTINGS&&config.c==1&&mix.version==2&&mix.navigation_volume==level&&mix.notification_tone==9&&mix.notification_volume==100);}
 for(int id=0;id<10;id++){m->notification_tone=id;m->notification_volume=id*10;audio_settings(m);struct mp_packet config=reply(audio[1]);struct mp_interface_mix mix;memcpy(&mix,config.text,sizeof mix);assert(mix.version==2&&mix.notification_tone==id&&mix.notification_volume==id*10&&mix.navigation_volume==100);}
 /* Preview dispatch never saves candidates or posts a notification. */
 for(unsigned effect=MP_SOUND_NAV;effect<=MP_SOUND_NOTICE;effect++)for(int id=0;id<10;id++){
  int nav=m->nav_tone,notice=m->notification_tone;mp_session_sound_preview(m,effect,id);struct mp_packet packet=reply(audio[1]);
  assert(packet.type==MP_AUDIO_PREVIEW&&packet.a==(int)effect&&packet.b==id&&m->nav_tone==nav&&m->notification_tone==notice&&!mp_session_notifications_visible(m));
 }
 struct mp_packet absent;
 mp_session_sound_preview(m,MP_SOUND_NAV,10);mp_session_sound_preview(m,MP_SOUND_NOTICE,-1);mp_session_sound_preview(m,MP_SOUND_ALERT,0);assert(recv(audio[1],&absent,sizeof absent,0)<0);
 for(unsigned guard=0;guard<7;guard++){
  m->foreground=guard==0;m->input_captured=guard==1;m->switcher=guard==2;m->mode_held=guard==3;m->power_action=guard==4;m->audio_policy=guard==5?MP_AUDIO_MUTED:MP_AUDIO_EXCLUSIVE;m->nav_sound=guard!=6;
  mp_session_sound_preview(m,MP_SOUND_NAV,0);assert(recv(audio[1],&absent,sizeof absent,0)<0);
 }
 m->foreground=m->input_captured=m->switcher=m->mode_held=m->power_action=0;m->audio_policy=MP_AUDIO_EXCLUSIVE;m->nav_sound=1;
 m->notification_sound=0;mp_session_sound_preview(m,MP_SOUND_NOTICE,0);assert(recv(audio[1],&absent,sizeof absent,0)<0);m->notification_sound=1;
 struct input_event preview_y={.type=EV_KEY,.code=BTN_WEST,.value=1};assert(!mp_session_input_with_feedback(m,&preview_y,0));assert(recv(audio[1],&absent,sizeof absent,0)<0);
 preview_y.value=0;assert(!mp_session_input_with_feedback(m,&preview_y,0));
 struct input_event e={.type=EV_KEY,.code=KEY_RIGHT,.value=1};assert(!mp_session_input(m,&e));struct mp_packet p=reply(audio[1]);assert(p.type==MP_AUDIO_EFFECT&&p.a==MP_SOUND_NAV);
 for(unsigned repeat=0;repeat<3;repeat++){mp_session_navigation_repeat(m);p=reply(audio[1]);assert(p.type==MP_AUDIO_EFFECT&&p.a==MP_SOUND_NAV);}
 m->foreground=1;mp_session_navigation_repeat(m);assert(recv(audio[1],&p,sizeof p,0)<0);m->foreground=0;
 m->input_captured=1;mp_session_navigation_repeat(m);assert(recv(audio[1],&p,sizeof p,0)<0);m->input_captured=0;
 m->switcher=1;mp_session_navigation_repeat(m);assert(recv(audio[1],&p,sizeof p,0)<0);m->switcher=0;
 m->mode_held=1;mp_session_navigation_repeat(m);assert(recv(audio[1],&p,sizeof p,0)<0);m->mode_held=0;
 m->power_action=1;mp_session_navigation_repeat(m);assert(recv(audio[1],&p,sizeof p,0)<0);m->power_action=0;
 m->audio_policy=MP_AUDIO_MUTED;mp_session_navigation_repeat(m);assert(recv(audio[1],&p,sizeof p,0)<0);m->audio_policy=MP_AUDIO_EXCLUSIVE;
 m->nav_sound=0;mp_session_navigation_repeat(m);assert(recv(audio[1],&p,sizeof p,0)<0);m->nav_sound=1;
 m->foreground=1;m->apps[1].descriptor.emulator=1;m->apps[1].fd=app[0];assert(mp_session_input(m,&e));p=reply(app[1]);assert(p.type==MP_APP_INPUT&&p.b==KEY_RIGHT);assert(recv(audio[1],&p,sizeof p,0)<0);
 m->direct_slot=1;mp_session_notify(m,MP_NOTIFICATION_INFO,"Direct game notification");assert(recv(audio[1],&p,sizeof p,0)<0);
 m->foreground=0;mp_session_notify(m,MP_NOTIFICATION_INFO,"Visible system notification");p=reply(audio[1]);assert(p.type==MP_AUDIO_EFFECT&&p.a==MP_SOUND_NOTICE);mp_session_notify(m,MP_NOTIFICATION_INFO,"Visible system notification");assert(recv(audio[1],&p,sizeof p,0)<0);
 m->audio_policy=MP_AUDIO_MUTED;assert(!mp_session_input(m,&e));assert(recv(audio[1],&p,sizeof p,0)<0);m->audio_policy=MP_AUDIO_EXCLUSIVE;m->nav_sound=0;assert(!mp_session_input(m,&e));assert(recv(audio[1],&p,sizeof p,0)<0);
 m->audio_state.version=1;m->audio_pid=1;m->audio_seen_ms=mp_session_now_ms();struct mp_audio_state state;assert(!mp_session_audio_state(m,&state));m->audio_pid=0;assert(mp_session_audio_state(m,&state));
 close(audio[0]);close(audio[1]);close(app[0]);close(app[1]);free(m);
}
#include "managed-start.inc"
#include "checkpoint-session.inc"
#include "install-flow-session.inc"
#include "automation-session.inc"
/* SDK 1.14.0 damage-aware presents: frames with damage are copied rectangle by rectangle into a buffer that holds an
 * older frame of the same app (row copies for portrait frames); anything unknown makes the caller paint everything. */
static struct mp_packet frame_packet(int buffer,unsigned flags,const struct mp_frame_rect *rects,int count)
{
 struct mp_packet p={.type=MP_APP_FRAME,.a=buffer,.b=(int32_t)flags,.c=count};
 if(count>0)memcpy(p.text,rects,(size_t)count*sizeof *rects);
 return p;
}
static void present_test_frame(struct app *a,int buffer,unsigned flags,const struct mp_frame_rect *rects,int count,uint32_t seed)
{
 uint32_t *px=a->surface->pixels[buffer];
 for(size_t i=0;i<MP_APP_PIXELS;i++)px[i]=seed^(uint32_t)(i*2654435761u);
 a->frame=buffer;++a->frames;
 struct mp_packet p=frame_packet(buffer,flags,rects,count);
 record_damage(a,&p);
}
static int expected_matches(const uint32_t *scan,size_t pitch,const struct app *a,int x0,int y0,int x1,int y1)
{
 /* scan is the MP1 portrait scanout (720 wide, 960 rows): frame pixel (x, y) at [(959 - x) * pitch + y]. */
 const uint32_t *px=a->surface->pixels[a->frame];
 for(int y=y0;y<y1;y++)for(int x=x0;x<x1;x++){
  uint32_t want=a->portrait?px[(size_t)(MP_APP_WIDTH-1-x)*MP_APP_HEIGHT+(size_t)y]:px[(size_t)y*MP_APP_WIDTH+(size_t)x];
  if(scan[(size_t)(MP_APP_WIDTH-1-x)*pitch+(size_t)y]!=want)return 0;
 }
 return 1;
}
static void damage_present_test(void)
{
 static struct mp_session m;memset(&m,0,sizeof m);
 m.count=2;m.foreground=1;
 struct app *a=&m.apps[1];a->ready=1;a->display=1;a->surface=calloc(1,sizeof *a->surface);assert(a->surface);
 const size_t pitch=MP_APP_HEIGHT+16; /* a scanout pitch wider than the row */
 uint32_t *scan=calloc(pitch*MP_APP_WIDTH,sizeof *scan);assert(scan);
 struct mp_font_surface surface={.pixels=scan+(MP_APP_WIDTH-1)*pitch,.width=MP_APP_WIDTH,.height=MP_APP_HEIGHT,
                                 .x_stride=-(ptrdiff_t)pitch,.y_stride=1};
 struct mp_ui_rect changed;
 /* Frame 1: portrait, no damage (whole). The full paint copies rows; nothing is known before it. */
 present_test_frame(a,0,MP_FRAME_PORTRAIT,NULL,0,0x11111111u);
 assert(a->portrait&&a->damage[1].full);
 mp_session_paint(&m,&surface);
 assert(expected_matches(scan,pitch,a,0,0,MP_APP_WIDTH,MP_APP_HEIGHT));
 unsigned slot=0,mark=mp_session_frame_mark(&m,&slot);assert(slot==1&&mark==1);
 assert(mp_session_paint_since(&m,&surface,1,mark,&changed)==1&&changed.width==0); /* nothing new */
 /* Frames 2 and 3 with damage: a buffer still at frame 1 gets both rectangles from frame 3 and nothing else. */
 const struct mp_frame_rect row={232,300,704,56},value={760,308,160,40};
 present_test_frame(a,1,MP_FRAME_PORTRAIT|MP_FRAME_DAMAGE,&row,1,0x22222222u);
 present_test_frame(a,0,MP_FRAME_PORTRAIT|MP_FRAME_DAMAGE,&value,1,0x33333333u);
 uint32_t *before=malloc(pitch*MP_APP_WIDTH*sizeof *before);assert(before);memcpy(before,scan,pitch*MP_APP_WIDTH*sizeof *before);
 assert(mp_session_paint_since(&m,&surface,1,mark,&changed)==1);
 assert(changed.x==232&&changed.y==300&&changed.width==704&&changed.height==56);
 assert(expected_matches(scan,pitch,a,232,300,936,356)&&expected_matches(scan,pitch,a,760,308,920,348));
 for(size_t i=0;i<pitch*MP_APP_WIDTH;i++){
  int x=MP_APP_WIDTH-1-(int)(i/pitch),y=(int)(i%pitch);
  int inside=(x>=232&&x<936&&y>=300&&y<356)||(x>=760&&x<920&&y>=308&&y<348);
  assert(inside||scan[i]==before[i]);
 }
 /* Rectangles are clipped to the frame; a frame that changes orientation, or has no damage, is whole. */
 mark=mp_session_frame_mark(&m,NULL);
 const struct mp_frame_rect edge={-10,700,40,100};
 present_test_frame(a,1,MP_FRAME_PORTRAIT|MP_FRAME_DAMAGE,&edge,1,0x44444444u);
 const struct app_damage *d=&a->damage[a->frames%4];
 assert(d->frame==4&&!d->full&&d->count==1&&d->rects[0].x==0&&d->rects[0].width==30&&d->rects[0].height==20);
 assert(mp_session_paint_since(&m,&surface,1,mark,&changed)==1&&expected_matches(scan,pitch,a,0,700,30,720));
 mark=mp_session_frame_mark(&m,NULL);
 present_test_frame(a,0,MP_FRAME_DAMAGE,&row,1,0x55555555u); /* landscape now */
 assert(!a->portrait&&a->damage[a->frames%4].full&&!mp_session_paint_since(&m,&surface,1,mark,&changed));
 mp_session_paint(&m,&surface);assert(expected_matches(scan,pitch,a,0,0,MP_APP_WIDTH,MP_APP_HEIGHT));
 /* Landscape damage is rotated per pixel. */
 mark=mp_session_frame_mark(&m,NULL);
 present_test_frame(a,1,MP_FRAME_DAMAGE,&value,1,0x66666666u);
 assert(mp_session_paint_since(&m,&surface,1,mark,&changed)==1&&expected_matches(scan,pitch,a,760,308,920,348));
 /* Too old (more frames than the history), another slot, an emulator: unknown. */
 mark=mp_session_frame_mark(&m,NULL);
 for(int i=0;i<5;i++)present_test_frame(a,i&1,MP_FRAME_DAMAGE,&value,1,(uint32_t)i);
 assert(!mp_session_paint_since(&m,&surface,1,mark,&changed));
 mark=mp_session_frame_mark(&m,NULL);
 assert(!mp_session_paint_since(&m,&surface,2,mark,&changed));
 a->descriptor.emulator=1;present_test_frame(a,0,MP_FRAME_PORTRAIT|MP_FRAME_DAMAGE,&value,1,7);
 assert(!a->portrait&&a->damage[a->frames%4].full);
 /* A too-long damage list is a whole frame. */
 a->descriptor.emulator=0;
 struct mp_packet bad=frame_packet(1,MP_FRAME_DAMAGE,&value,1);bad.c=MP_FRAME_MAX_RECTS+1;
 ++a->frames;record_damage(a,&bad);assert(a->damage[a->frames%4].full);
 free(before);free(scan);free(a->surface);
}
int main(void)
{
 if(getenv("MP_RESIDENT_REFUSAL_ONLY")){resident_refusal_reap_test();return 0;}
 damage_present_test();
 managed_start_test();
 catalog_ready_test();
 startup_safety_test();
 image_recovery_dispatch_test();
 checkpoint_session_test();
 resident_policy_test();
 resident_shutdown_test();
 resident_stop_game_test();
 suspended_game_shutdown_test();
 resident_refusal_reap_test();
 root_keyboard_test();
 sound_feedback_test();
 app_tile_art_test();
 system_services_test();
 install_flow_test();
 automation_flow_test();
 assert(!data_mounted());
 /* A running app keeps its copied manifest. Reopening reads the installed update. */
 struct mp_session *fresh=calloc(1,sizeof *fresh);assert(fresh);fresh->count=1;fresh->apps[0].descriptor.id="home";fresh->packages.count=1;
 struct mp_package *installed=&fresh->packages.items[0];strcpy(installed->id,"test.updated");strcpy(installed->name,"Old name");strcpy(installed->directory,"/var/lib/minpocket/applications/catalog/test.updated.entry");strcpy(installed->entry,"managed:app");
 strcpy(installed->version,"1.0.0");
 unsigned updated=ensure_app(fresh,"test.updated");assert(updated==1&&!strcmp(fresh->apps[1].descriptor.title,"Old name")&&!strcmp(fresh->apps[1].descriptor.executable,"managed:app@1.0.0"));fresh->apps[1].pid=123;
 strcpy(installed->name,"New name");strcpy(installed->version,"2.0.0");installed->permissions=MP_PERMISSION_EVENTS;
 assert(ensure_app(fresh,"test.updated")==1&&!strcmp(fresh->apps[1].descriptor.title,"Old name")&&!strcmp(fresh->apps[1].descriptor.executable,"managed:app@1.0.0")&&!strcmp(fresh->apps[1].package.version,"1.0.0"));fresh->apps[1].pid=0;
 assert(ensure_app(fresh,"test.updated")==1&&!strcmp(fresh->apps[1].descriptor.title,"New name")&&!strcmp(fresh->apps[1].descriptor.executable,"managed:app@2.0.0")&&fresh->apps[1].package.permissions==MP_PERMISSION_EVENTS);
 fresh->packages.count=0;assert(ensure_app(fresh,"test.updated")==MP_SESSION_MAX);free(fresh);
 /* Idle reports, active playback, retries and PCM close each keep their own
  * deadline. Input readiness wakes poll independently of these timeouts. */
 assert(mp_audio_poll_timeout(100,1100,0,0,0,0)==1000);
 assert(mp_audio_poll_timeout(1100,1100,0,0,0,0)==0);
 assert(mp_audio_poll_timeout(100,1100,1,0,0,0)==5);
 assert(mp_audio_poll_timeout(100,1100,1,700,0,0)==600);
 assert(mp_audio_poll_timeout(100,500,1,700,0,0)==400);
 assert(mp_audio_poll_timeout(1000,2000,0,0,1,100)==101);
 assert(mp_audio_poll_timeout(1101,2000,0,0,1,100)==0);
 assert(mp_audio_poll_timeout(0,UINT64_MAX,0,0,0,0)==INT_MAX);
 char directory[]="/tmp/minpocket-permissions-XXXXXX";assert(mkdtemp(directory));
 char node[256],alias[256],file[256];
 snprintf(node,sizeof node,"%s/device",directory);
 snprintf(alias,sizeof alias,"%s/alias",directory);
 snprintf(file,sizeof file,"%s/ordinary",directory);
 assert(!mknod(node,S_IFCHR|0666,makedev(1,3)));assert(!chmod(node,0666));
 assert(secure_device(node)==1);assert(secure_device(node)==0);
 struct stat node_stat;assert(!lstat(node,&node_stat));assert((node_stat.st_mode&07777)==0600);
 assert(!chmod(node,0660));assert(secure_device(node)==1);
 assert(!symlink(node,alias));assert(!chmod(node,0666));assert(secure_device(alias)==0);
 assert(!lstat(node,&node_stat));assert((node_stat.st_mode&07777)==0666);
 assert(secure_device(node)==1);
 assert(!chmod(directory,0755));assert(secure_device(directory)==0);
 int ordinary=open(file,O_CREAT|O_WRONLY,0644);assert(ordinary>=0);close(ordinary);
 assert(secure_device(file)==0);
 assert(!unlink(node));assert(secure_device(node)==-1);
 /* A newly created late device must be secured even at the same pathname. */
 assert(!mknod(node,S_IFCHR|0666,makedev(1,3)));assert(!chmod(node,0666));
 assert(secure_device(node)==1);
 /* Media nodes: root:MP_MEDIA_GROUP 0660, once; aliases and ordinary files untouched. */
 if(geteuid()==0){
  assert(!chmod(node,0600));assert(media_device(node)==1);assert(media_device(node)==0);
  assert(!lstat(node,&node_stat));assert(node_stat.st_uid==0&&node_stat.st_gid==MP_MEDIA_GROUP&&(node_stat.st_mode&07777)==0660);
  assert(!chmod(node,0666));assert(media_device(node)==1);assert(!lstat(node,&node_stat));assert((node_stat.st_mode&07777)==0660);
  assert(!unlink(alias));assert(!symlink(node,alias));assert(!chmod(node,0600));assert(media_device(alias)==0);
  assert(!lstat(node,&node_stat));assert((node_stat.st_mode&07777)==0600);
 }
 assert(media_device(file)==0);
 unlink(alias);unlink(node);unlink(file);rmdir(directory);
 struct mp_session m={0};m.count=3;
 for(unsigned i=0;i<4;i++)m.admin[i]=-1;
 m.apps[0].descriptor=(struct mp_app_descriptor){"home","Home","/unused",0,0};
 m.apps[1].descriptor=(struct mp_app_descriptor){"game1","Game one","/unused",1,0};
 m.apps[2].descriptor=(struct mp_app_descriptor){"game2","Game two","/unused",1,0};
 m.apps[1].pid=123;m.apps[1].state=MP_APP_FOREGROUND;
 assert(!emulator_available(&m,2));
 m.apps[1].state=MP_APP_BACKGROUND;assert(!emulator_available(&m,2));
 m.apps[1].state=MP_APP_SUSPENDED;assert(emulator_available(&m,2));
 m.apps[1].pid=0;
 int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_NONBLOCK,0,pair));
 m.foreground=1;m.apps[1].fd=pair[0];m.apps[1].state=MP_APP_FOREGROUND;
 struct input_event event={.type=EV_KEY,.code=BTN_EAST,.value=1};
 assert(mp_session_input(&m,&event));struct mp_packet p;
 assert(recv(pair[1],&p,sizeof p,0)==(ssize_t)MP_PACKET_HEADER);
 assert(p.type==MP_APP_INPUT&&p.b==BTN_EAST&&p.c==1);
 /* Menu confirmation policy must never remap focused game/app events. */
 mp_ui_controls_configure((mp_ui_control_policy){1,1000,150});
 for(unsigned code=BTN_SOUTH;code<=BTN_EAST;code++){
  event.code=(unsigned short)code;
  assert(mp_session_input(&m,&event));
  assert(recv(pair[1],&p,sizeof p,0)==(ssize_t)MP_PACKET_HEADER);
  assert(p.type==MP_APP_INPUT&&p.b==(int)code&&p.c==1);
 }
 mp_ui_controls_configure((mp_ui_control_policy){0,400,80});
 m.apps[1].pid=123;m.apps[1].ready=1;m.apps[1].display=1;
 m.apps[2].pid=456;m.apps[2].ready=1;m.apps[2].display=0;
 event.code=BTN_MODE;assert(mp_session_input(&m,&event));assert(!m.switcher);
 event.value=0;assert(mp_session_input(&m,&event));assert(!m.switcher);
 event.value=1;assert(mp_session_input(&m,&event));assert(m.switcher);
 event.value=0;assert(mp_session_input(&m,&event));assert(m.switcher);
 event.code=KEY_DOWN;event.value=1;assert(mp_session_input(&m,&event));assert(m.selected==0);
 unsigned slots[MP_SESSION_MAX];assert(switchable(&m,slots)==2&&slots[1]==1);
 /* MinPocket (Home, slot 0) has no pid of its own: Switch must focus it, not try to reopen it as a closed app
  * with a job (found during the T106 owner test, 2026-12-04). */
 assert(m.selected==0);event.code=BTN_EAST;event.value=1;assert(mp_session_input(&m,&event));
 assert(!m.switcher&&m.foreground==0);event.value=0;assert(!mp_session_input(&m,&event)); /* Home reads its own input */
 m.foreground=1;m.apps[1].state=MP_APP_FOREGROUND;m.switcher=1;m.selected=0;
 mode_input(&m,1,10000);mode_input(&m,0,10020);assert(m.switcher);
 mode_input(&m,1,10100);mode_input(&m,0,10120);assert(!m.switcher);
 mode_input(&m,1,11000);mode_input(&m,0,11400);mode_input(&m,1,11420);assert(!m.switcher);mode_input(&m,0,11440);
 mode_input(&m,1,12000);mode_input(&m,0,12010);mode_input(&m,1,12500);assert(!m.switcher);mode_input(&m,0,12510);
 while(recv(pair[1],&p,sizeof p,0)>0)assert(p.type!=MP_APP_INPUT||p.b!=BTN_MODE);
 /* M + R1 requests one screenshot; neither the R1 press nor its release reaches the app, even when M is released
  * first. The label is the running game's ROM name. R1 alone still goes to the app. */
 {
  char label[64];assert(m.foreground&&!mp_session_screenshot_request(&m,label,sizeof label));
  snprintf(m.apps[m.foreground].game_rom,sizeof m.apps[m.foreground].game_rom,"/media/Data/Roms/gba/Metroid: Fusion.gba");
  mode_input(&m,1,14000);
  event=(struct input_event){.type=EV_KEY,.code=BTN_TR,.value=1};assert(mp_session_input(&m,&event));
  mode_input(&m,0,14050);assert(!m.switcher&&!m.mode_first);
  event.value=0;assert(mp_session_input(&m,&event));
  while(recv(pair[1],&p,sizeof p,0)>0)assert(p.type!=MP_APP_INPUT||p.b!=BTN_TR);
  assert(mp_session_screenshot_request(&m,label,sizeof label)&&!strcmp(label,"Metroid_ Fusion"));
  assert(!mp_session_screenshot_request(&m,label,sizeof label));
  m.apps[m.foreground].game_rom[0]=0;
  event.value=1;assert(mp_session_input(&m,&event));
  assert(recv(pair[1],&p,sizeof p,0)==(ssize_t)MP_PACKET_HEADER&&p.type==MP_APP_INPUT&&p.b==BTN_TR&&p.c==1);
  event.value=0;assert(mp_session_input(&m,&event));
  assert(recv(pair[1],&p,sizeof p,0)==(ssize_t)MP_PACKET_HEADER&&p.b==BTN_TR&&p.c==0);
  assert(!mp_session_screenshot_request(&m,label,sizeof label));
 }
 struct mp_session launcher={0};
 uint64_t pressed=0;
 mode_input(&launcher,1,13000);
 assert(mp_session_launcher_mode(&launcher,&pressed)&&pressed==13000);
 event=(struct input_event){.type=EV_KEY,.code=BTN_EAST,.value=1};
 assert(!mp_session_input(&launcher,&event));
 mode_input(&launcher,0,13020);
 assert(!mp_session_launcher_mode(&launcher,NULL));
 mode_input(&launcher,1,13100);
 assert(!launcher.switcher&&mp_session_launcher_mode(&launcher,NULL));
 mode_input(&launcher,0,13120);
 mode_input(&launcher,1,13140);
 assert(launcher.switcher&&!mp_session_launcher_mode(&launcher,NULL));
 launcher.foreground=1;
 launcher.switcher=0;
 assert(!mp_session_launcher_mode(&launcher,NULL));
 mp_session_capture_input(&m,1);
 assert(m.foreground==1&&!m.switcher);
 while(recv(pair[1],&p,sizeof p,0)>0)assert(p.type==MP_APP_INPUT&&p.c==0);
 event=(struct input_event){.type=EV_KEY,.code=BTN_NORTH,.value=1};
 assert(mp_session_input(&m,&event));
 assert(recv(pair[1],&p,sizeof p,0)==-1&&errno==EAGAIN);
 mp_session_capture_input(&m,0);
 assert(m.foreground==1);
 m.apps[2].pid=0;m.apps[1].pid=0;m.packages.notify=-1;
 event=(struct input_event){.type=EV_ABS,.code=ABS_X,.value=321};
 assert(mp_session_input(&m,&event));assert(recv(pair[1],&p,sizeof p,0)==(ssize_t)MP_PACKET_HEADER&&p.c==321);
 int center=743;
 m.joystick_focus=fixture_stick;m.joystick_context=&center;
 m.stick_profile=mp_stick_defaults();m.stick_profile.axis[0].center=center;
 m.stick_profile.axis[0].deadzone=6;m.stick_enabled=1;
 mp_session_sync_joystick(&m);
 assert(recv(pair[1],&p,sizeof p,0)==(ssize_t)MP_PACKET_HEADER&&p.c==720);
 assert(recv(pair[1],&p,sizeof p,0)==-1&&errno==EAGAIN);
 event.value=center+2;
 assert(mp_session_input(&m,&event));assert(recv(pair[1],&p,sizeof p,0)==(ssize_t)MP_PACKET_HEADER&&p.c==720);
 assert(m.axes[ABS_X]==event.value);
 m.stick_raw=1;
 mp_session_sync_joystick(&m);
 assert(recv(pair[1],&p,sizeof p,0)==(ssize_t)MP_PACKET_HEADER&&p.c==center);
 assert(mp_session_input(&m,&event));assert(recv(pair[1],&p,sizeof p,0)==(ssize_t)MP_PACKET_HEADER&&p.c==event.value);

 m.server=-1;m.audio_fd=-1;m.watchdog_fd=-1;m.audio_pid=1;
 m.next_beat=m.next_report=UINT64_MAX;m.dirty=0;
 m.apps[1].pid=2147483647;m.apps[1].state=MP_APP_FOREGROUND;m.apps[1].heartbeat=1001;
 assert(!mp_session_tick(&m,1000));
 assert(m.apps[1].state==MP_APP_FOREGROUND);
 m.foreground=0;m.apps[1].state=MP_APP_BACKGROUND;
 p=(struct mp_packet){.magic=MP_SESSION_MAGIC,.version=MP_SESSION_VERSION,.type=MP_APP_NOTIFY,
                       .a=MP_NOTIFICATION_INFO,.b=6};
 memcpy(p.text,"Copied",7);
 /* An invalid declared length must not display a toast or disconnect the app. */
 p.b=7;
 assert(send(pair[1],&p,MP_PACKET_HEADER,0)==(ssize_t)MP_PACKET_HEADER);
 assert(!mp_session_tick(&m,1001) && !mp_session_notifications_visible(&m));
 p.b=6;
 assert(send(pair[1],&p,MP_PACKET_HEADER,0)==(ssize_t)MP_PACKET_HEADER);
 assert(mp_session_tick(&m,1002) && mp_session_notifications_visible(&m));
 assert(!strcmp(m.notifications.entries[0].message,"Copied"));
 assert(m.notifications.entries[0].source==1 && !m.foreground);
 assert(mp_session_notifications_wait(&m,1002)==2000);
 assert(mp_session_tick(&m,3002) && !mp_session_notifications_visible(&m));
 m.apps[1].pid=0;
 close(pair[0]);close(pair[1]);
 assert(mp_audio_allowed(1,1,0,MP_AUDIO_EXCLUSIVE));
 assert(!mp_audio_allowed(2,1,1u<<2,MP_AUDIO_EXCLUSIVE));
 assert(mp_audio_allowed(2,1,1u<<2,MP_AUDIO_MIX));
 assert(!mp_audio_allowed(3,1,1u<<2,MP_AUDIO_MIX));
 assert(!mp_audio_allowed(1,1,~0u,MP_AUDIO_MUTED));
 assert(mp_audio_clip(60000)==32767&&mp_audio_clip(-60000)==-32768&&mp_audio_clip(12)==12);
 char tray[32];m.apps[1].pid=1;m.apps[1].percent=35;m.apps[1].state=MP_APP_BACKGROUND;
 assert(mp_session_tray(&m,tray,sizeof tray)&&!strcmp(tray,"35%"));
 m.apps[1].state=MP_APP_SUSPENDED;assert(!mp_session_tray(&m,tray,sizeof tray));
 m.apps[1].state=MP_APP_BACKGROUND;m.apps[1].percent=MP_TRAY_INDETERMINATE;
 assert(mp_session_tray(&m,tray,sizeof tray)&&!tray[0]);
 m.apps[2].pid=2;m.apps[2].state=MP_APP_BACKGROUND;m.apps[2].percent=20;
 assert(mp_session_tray(&m,tray,sizeof tray)&&!strcmp(tray,"2"));
 mp_session_render_health(&m,0);assert(!m.render_healthy);
 mp_session_render_health(&m,1);assert(m.render_healthy);
 assert(mp_session_register(&m,NULL)==-1);
 /* Child reports expose process exit codes, not encoded waitpid status. */
 struct mp_session *exited=calloc(1,sizeof *exited);assert(exited);exited->count=2;exited->apps[0].descriptor.id="home";exited->apps[1].descriptor.id="org.example.closed";exited->apps[1].pid=2147483647;exited->apps[1].fd=-1;exited->audio_fd=-1;
 assert(mp_session_child(exited,2147483647,137<<8)==1&&exited->apps[1].exit_status==137);free(exited);
 puts("Sessions: global-key interception, focused input, analog routing, single-emulator policy, suspension, tray and audio policies passed.");
 return 0;
}
