/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "../developer.h"
#include "../sdk/include/minpocket-document.h"
#include "../sdk/include/minpocket-controls.h"
#include "session.h"
#include "checkpoint-store.h"
#include "startup-boot.h"
#include "bootstrap-state.h"
#include "managed-start.h"
#include "install-flow.h"
#include "automation.h"
#include "module-job.h"
#include "../startup-trace.h"
#include "../shutdown-trace.h"
#include "image-recovery-job.h"
#include "image-recovery-adoption.h"
#include "../sdk/include/minpocket-checkpoint.h"
#include "../game-prepare.h"
#include "clock.h"
#include "notifications.h"
#include "../ui.h"
#include "../theme.h"
#include "../system-settings.h"
#include "../apps/package.h"
#include "../apps/services.h"
#include "../status-bar.h"
#include "../brand.h"
#include "../indicators/activity.h"
#include "../button-prompts.h"
#include "../sdk/ui/task-switcher.h"
#include "../task-view.h"
#include "../stick-calibration.h"
#include <time.h>
#include <dirent.h>
#include <arpa/inet.h>
#include "../library-paths.h"
#include "../system-image.h"
#include "../app-policy.h"
#include "../storage-layout.h"
#include "../graphics/driver.h"
/* Root links the driver module; component tests of the session do not. */
#pragma weak mp_graphics_driver_tick
#include "direct-volume.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <limits.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <sys/wait.h>
#include <sys/sysmacros.h>
#include <sys/un.h>
#include <unistd.h>
#ifdef __aarch64__
#include <arm_neon.h>
#endif
extern char **environ;
/* Experimental readiness gate. Keep the qualified scan policy by default
 * until matched device startup, update and recovery checks pass. */
struct app {
 struct mp_app_descriptor descriptor;
 pid_t pid;int fd,memfd,state,percent,ready,frame,frame_pending,exit_status,tray_icon,launch_error,launch_errno,io_applied;
 uint32_t serial;unsigned inputs,frames,presented,presented_frame;uint64_t heartbeat,stop_deadline,freeze_after;
 struct mp_app_surface *surface;
 struct mp_package package;char executable[640];int installed,display,tray_text,manual_stop,trial,trial_done,stop_requested;uint64_t trial_started;unsigned restart_count;uint64_t restart_at,restart_window;
 char progress[64], game_rom[512],resume_token[65];
 int control_fd,resident,resident_active,resident_ready,resident_disabled,resident_retry;unsigned resident_cores;uint32_t resident_serial;uint64_t resident_deadline;
 int network_fd,power_watch,power_quit;uint32_t network_id;uint64_t network_deadline,log_after,secret_after;
 /* T109 background job: the app's worker (minpocket-worker.h). worker_fd is the app's end of the app <-> worker
  * channel, held so the worker survives the app while a job runs and goes back to the next app process at fd 5;
  * job_fd is the session's end of the job channel. Both are valid while worker_pid is set. close_ms: when X asked
  * the app to close (no automatic kill; SELECT+X force-closes after MP_SESSION_CLOSE_GRACE_MS). */
 pid_t worker_pid;int worker_fd,job_fd,job_active,job_percent,job_icon,job_stop_sent,close_late;char job_label[64];uint64_t close_ms,job_reap_at;
 /* SDK 1.14.0 damage-aware presents: portrait = the current frame is stored rotated 270 degrees (the scanout's
  * layout); damage[frames % N] = what frame number `frames` changed (full when unknown). */
 int portrait;
 struct app_damage { unsigned frame;int full,count;struct mp_frame_rect rects[MP_FRAME_MAX_RECTS]; } damage[4];
};
enum { MP_SESSION_CLOSE_GRACE_MS=30000, MP_APP_UID=2000 /* apps/platform APP_UID */ };
struct mp_module_job {
 pid_t pid,app_pid;unsigned slot;uint32_t request;
 int channel,client,pending;uint64_t deadline;
};
struct mp_session {
 struct mp_ui_scene *apps_scene;
 struct app apps[MP_SESSION_MAX];unsigned count,foreground,selected;
 int server,switcher,dirty,frame_dirty,cgroups,audio_fd,watchdog_fd,audio_policy;
 int admin[4],render_healthy;uint64_t admin_deadline[4],audio_seen_ms;
 pid_t audio_pid,watchdog_pid,platform_pid;unsigned recoveries,input_drops,protocol_errors;int platform_attempted;
 struct mp_image_recovery_job image_recovery;
 uint64_t next_report,next_beat,started_ms,second_ns;
 int volume,sound_output,nav_sound,nav_tone,nav_volume,notification_sound,notification_tone,notification_volume;struct mp_audio_state audio_state;
 struct mp_settings *settings;
 mp_keyboard *root_keyboard;
 uint64_t volume_changed;
 struct mp_session_direct_av direct_av;
 unsigned direct_slot,switcher_return,modal_return;

 uint32_t *portrait_frame;
 unsigned portrait_slot;
 unsigned audio_restarts;uint64_t audio_restart_at;
 int32_t axes[ABS_CNT];unsigned char keys[KEY_CNT];int input_captured;
 struct mp_stick_profile stick_profile;
 int stick_enabled,stick_raw;
 mp_session_joystick_focus joystick_focus;
 void *joystick_context;
 struct mp_packages packages;struct mp_services *services;uint64_t next_discovery,scan_at;int packages_ready,initial_events;struct {char name[64];int value;} pending_events[8];
 struct mp_bootstrap_state bootstrap;
 struct mp_managed_pending managed_pending;
 uint64_t mode_down,mode_release;int mode_held,mode_first,mode_pair,mode_used,screenshot_pending,screenshot_key;uint64_t triggered[MP_PACKAGE_MAX];
 struct mp_game_prepare *game_prepare;int game_prepare_attempted,game_prepare_mali;
 struct mp_notifications notifications;
 char clipboard[MP_SYSTEM_DATA_MAX];size_t clipboard_size;
 unsigned power_waiting,power_thawed;uint32_t power_token;uint64_t power_deadline;int power_action,network_link;int checkpoint_error,checkpoint_committed,power_emergency;
 int boot_checked,boot_slot,boot_error,boot_done,boot_expected,boot_disarm;
 int boot_input_fd,boot_input_valid;uint64_t boot_deadline,boot_hint_deadline;pid_t boot_hint_pid;struct mp_boot_checkpoint boot_checkpoint;
 struct timespec storage_stamp;int storage_seen;
 pid_t storage_pid,storage_app;unsigned storage_slot;uint32_t storage_id;int storage_operation;
 int games_writable;uint64_t games_retry; /* layout v2 games partition made writable by an app */
 struct mp_module_job module_job;
 struct mp_activity_indicator indicators[MP_SESSION_MAX];char indicator_ids[MP_SESSION_MAX][16];
 char switcher_status[MP_SESSION_MAX][64];
 struct mp_install_flow install; /* T046 pending cards, review dialog, app install requests */
 struct mp_automation_state automation; /* T046 service autostart and command schedules */
};
static int write_text(const char *path,const char *text)
{
 int fd=open(path,O_WRONLY|O_CLOEXEC);if(fd<0)return -1;
 size_t n=strlen(text);int rc=write(fd,text,n)==(ssize_t)n?0:-1;close(fd);return rc;
}
static int app_setting(unsigned slot,const char *name,const char *value)
{char path[192];snprintf(path,sizeof path,"/sys/fs/cgroup/minpocket/app%u/%s",slot,name);return write_text(path,value);}
static int send_message(int fd,struct mp_packet *p,size_t size)
{p->magic=MP_SESSION_MAGIC;p->version=MP_SESSION_VERSION;return send(fd,p,size,MSG_DONTWAIT|MSG_NOSIGNAL)==(ssize_t)size?0:-1;}
#ifndef MP_CHECKPOINT_DIRECTORY
#define MP_CHECKPOINT_DIRECTORY "/var/lib/minpocket/applications/resume"
#endif
static void checkpoint_boot_try(struct mp_session *);
static int checkpoint_power_ack(struct mp_session *,unsigned,const void *,size_t);
static void module_job_cancel(struct mp_session *,int);
static int bootstrap_resume_allowed(const struct mp_session *);
static int managed_storage_allowed(const struct mp_session *,const struct app *);
static int managed_start_queue(struct mp_session *,unsigned,const char *);
static void managed_start_cancel(struct mp_session *,const char *);
static void managed_start_poll(struct mp_session *);
static int install_request(struct mp_session *,unsigned,const struct mp_packet *,const char *,size_t);
/* The app a shutdown checkpoint belongs to: the foreground app, or the direct game a system modal paused. */
static unsigned power_target(const struct mp_session *m){return m->foreground?m->foreground:m->modal_return;}
#include "system-services.inc"
static int secure_device(const char *path)
{
 struct stat st;
 if(lstat(path,&st))return -1;
 /* Raw card access belongs to root. Apps use the mounted Data and SD2 volumes.
  * Do not follow aliases or change directory permissions. */
 if((!S_ISCHR(st.st_mode)&&!S_ISBLK(st.st_mode))||(st.st_mode&07777)==0600)return 0;
 return chmod(path,0600)?-1:1;
}
/* Media nodes belong to root and the media group (0660); apps that require gstreamer carry that group. Aliases and
 * non-device files are left alone. Returns 1 when it changed the node. */
static int media_device(const char *path)
{
 struct stat st;
 if(lstat(path,&st))return -1;
 if(!S_ISCHR(st.st_mode))return 0;
 if(st.st_uid==0&&st.st_gid==MP_MEDIA_GROUP&&(st.st_mode&07777)==0660)return 0;
 return chown(path,0,MP_MEDIA_GROUP)||chmod(path,0660)?-1:1;
}
static void secure_devices(int direct)
{
 const char *media[]={"/dev/video*","/dev/media*"};
 for(unsigned i=0;i<2;i++){glob_t files={0};if(!glob(media[i],0,NULL,&files))for(size_t j=0;j<files.gl_pathc;j++)(void)media_device(files.gl_pathv[j]);globfree(&files);}
 const char *patterns[]={"/dev/input/event*","/dev/input/js*","/dev/dri/card*","/dev/snd/*","/dev/mmcblk*"};
 for(unsigned i=0;i<sizeof patterns/sizeof patterns[0];i++){
  glob_t files={0};if(!glob(patterns[i],0,NULL,&files))for(size_t j=0;j<files.gl_pathc;j++){
   const char *path=files.gl_pathv[j];
   if(!direct||(strcmp(path,"/dev/snd/controlC0")&&strcmp(path,"/dev/snd/pcmC0D0p")))(void)secure_device(path);
  }globfree(&files);
 }
}
/* Retain root ownership and grant playback and rendering only to the
 * supplemental group assigned to RetroArch by the application runner. */
static int direct_devices(int enabled)
{
    int mali = access("/dev/mali0", F_OK) == 0;
    const char *paths[] = {
        mali ? "/dev/mali0" : "/dev/dri/renderD128",
        "/dev/snd/pcmC0D0p",
        "/dev/snd/controlC0",
        mali ? "/dev/dma_heap/system" : NULL,
    };
    for (unsigned i = 0; i < sizeof paths / sizeof paths[0]; ++i) {
        if (!paths[i])
            continue;
        struct stat st;
        if (lstat(paths[i], &st) || !S_ISCHR(st.st_mode) ||
            chown(paths[i], 0, enabled ? MP_DIRECT_AV_GROUP : 0) ||
            chmod(paths[i], enabled ? 0660 : 0600))
            return -1;
    }
    return 0;
}
void mp_session_enable_direct_av(struct mp_session *m,const struct mp_session_direct_av *av)
{if(m&&av)m->direct_av=*av;}
uint64_t mp_session_volume_change(const struct mp_session *m,int *volume)
{if(!m)return 0;*volume=m->volume;return m->volume_changed;}
static void audio_volume(struct mp_session *m)
{
 struct mp_packet p={.type=MP_AUDIO_VOLUME,.a=m->volume};
 send_message(m->audio_fd,&p,MP_PACKET_HEADER);
}
static void audio_settings(struct mp_session *m)
{struct mp_packet p={.type=MP_AUDIO_SETTINGS,.serial=(uint32_t)m->nav_tone,.a=m->sound_output,.b=m->nav_sound,.c=m->notification_sound};struct mp_interface_mix mix={2,m->nav_volume,m->notification_tone,m->notification_volume};memcpy(p.text,&mix,sizeof mix);send_message(m->audio_fd,&p,MP_PACKET_HEADER);}
static void sound_effect(struct mp_session *m,unsigned effect)
{if(!m||m->power_action||!mp_sound_effect_allowed(effect,m->nav_sound,m->notification_sound,m->direct_slot&&m->foreground==m->direct_slot,m->audio_policy==MP_AUDIO_MUTED))return;struct mp_packet p={.type=MP_AUDIO_EFFECT,.a=(int)effect};send_message(m->audio_fd,&p,MP_PACKET_HEADER);}
int mp_session_audio_state(const struct mp_session *m,struct mp_audio_state *out)
{if(!m||!out||!m->audio_pid||m->audio_state.version!=1||mp_session_now_ms()>m->audio_seen_ms+15000)return -1;*out=m->audio_state;return 0;}
void mp_session_settings(struct mp_session *m,struct mp_settings *settings)
{if(m)m->settings=settings;}
static void audio_policy(struct mp_session *m)
{
 struct mp_packet p={.type=MP_AUDIO_POLICY,.a=(int)m->foreground,.b=m->audio_policy,
                     .serial=m->direct_slot&&m->direct_slot==m->foreground};
 for(unsigned i=1;i<m->count;i++)if(m->apps[i].descriptor.background_audio&&m->apps[i].state==MP_APP_BACKGROUND)p.c|=1<<i;
 send_message(m->audio_fd,&p,MP_PACKET_HEADER);
}
static void resident_process_priority(unsigned slot,int foreground)
{
 char path[128];snprintf(path,sizeof path,"/sys/fs/cgroup/minpocket/app%u/cgroup.procs",slot);
 FILE *tasks=fopen(path,"r");if(!tasks)return;long task;
 while(fscanf(tasks,"%ld",&task)==1)if(task>1){
  setpriority(PRIO_PROCESS,(id_t)task,foreground?0:15);
  snprintf(path,sizeof path,"/proc/%ld/oom_score_adj",task);write_text(path,foreground?"-500":"500");
 }
 fclose(tasks);
}
static void resources(struct mp_session *m,unsigned i)
{
 struct app *a=&m->apps[i];if(!a->pid)return;
 int fg=i==m->foreground&&a->state!=MP_APP_SUSPENDED;
 app_setting(i,"cpu.weight",fg?"100":"10");
 app_setting(i,"cpu.max",fg?"max 100000":"20000 100000");
 app_setting(i,"memory.low",fg?"134217728":"0");
 setpriority(PRIO_PROCESS,(id_t)a->pid,fg?0:15);
 if(a->resident)resident_process_priority(i,fg);
 char oom_path[96];snprintf(oom_path,sizeof oom_path,"/proc/%ld/oom_score_adj",(long)a->pid);
 write_text(oom_path,fg?"-500":"500");
 struct stat st;if(!stat("/media/Data",&st)&&major(st.st_dev)){
  unsigned device_major=major(st.st_dev),device_minor=minor(st.st_dev);
  char path[160];snprintf(path,sizeof path,"/sys/dev/block/%u:%u/../dev",device_major,device_minor);
  FILE *parent=fopen(path,"r");if(parent){unsigned a,b;if(fscanf(parent,"%u:%u",&a,&b)==2){device_major=a;device_minor=b;}fclose(parent);}
  char limit[192];snprintf(limit,sizeof limit,"%u:%u rbps=%s wbps=%s",device_major,device_minor,fg?"max":"8388608",fg?"max":"4194304");
  a->io_applied=!app_setting(i,"io.max",limit);
 }
}
static int cgroups_start(void)
{
 mkdir("/sys/fs/cgroup",0755);
 if(mount("none","/sys/fs/cgroup","cgroup2",MS_NOSUID|MS_NOEXEC|MS_NODEV,NULL)&&errno!=EBUSY)return -1;
 if(write_text("/sys/fs/cgroup/cgroup.subtree_control","+cpu +memory +io +pids"))return -1;
 if(mkdir("/sys/fs/cgroup/minpocket",0755)&&errno!=EEXIST)return -1;
 if(write_text("/sys/fs/cgroup/minpocket/cgroup.subtree_control","+cpu +memory +io +pids"))return -1;
 if(write_text("/sys/fs/cgroup/minpocket/memory.max","805306368"))return -1;
 return 0;
}
static void release_input(struct mp_session *m,unsigned slot)
{
 if(!slot||!m->apps[slot].pid)return;
 struct mp_packet p={.type=MP_APP_INPUT,.a=EV_KEY,.c=0};
 for(unsigned i=0;i<KEY_CNT;i++)if(m->keys[i]){p.b=(int)i;send_message(m->apps[slot].fd,&p,MP_PACKET_HEADER);}
 p.a=EV_SYN;p.b=SYN_REPORT;send_message(m->apps[slot].fd,&p,MP_PACKET_HEADER);
}
static int stick_value(const struct mp_session *m, unsigned axis, int value)
{
 if (m->stick_enabled && !m->stick_raw && axis < MP_STICK_AXES)
  return mp_stick_correct(&m->stick_profile, axis, value);
 return value;
}
void mp_session_sync_joystick(struct mp_session *m)
{
 if (!m || !m->joystick_focus)
  return;
 unsigned slot = m->foreground;
 unsigned valid = m->joystick_focus(m->joystick_context, slot != 0, m->axes);
 if (!slot)
  return;
 for (unsigned i = 0; i < MP_STICK_AXES; ++i) {
  if (!(valid & (1u << i)))
   continue;
  struct mp_packet p = {.type=MP_APP_INPUT,.a=EV_ABS,.b=(int)i,.c=stick_value(m,i,m->axes[i])};
  send_message(m->apps[slot].fd,&p,MP_PACKET_HEADER);
 }
}
static int emulator_available(const struct mp_session *m,unsigned slot)
{
 if(!m->apps[slot].descriptor.emulator)return 1;
 for(unsigned i=1;i<m->count;i++)
  if(i!=slot&&m->apps[i].pid&&m->apps[i].descriptor.emulator&&(!m->apps[i].resident||m->apps[i].resident_active)&&(m->apps[i].state!=MP_APP_SUSPENDED||(m->power_thawed&(1u<<i))))return 0;
 return 1;
}
static int service_display_active(const struct app *a)
{
 return a->pid&&a->ready&&a->display&&a->state!=MP_APP_STOPPING&&a->percent!=MP_TRAY_HIDDEN;
}
static int focus(struct mp_session *m,unsigned slot)
{
 if(slot>=m->count)return -1;
 if(slot&&(!m->apps[slot].pid||!m->apps[slot].display||m->apps[slot].state==MP_APP_STOPPING))return -1;
 if(slot&&m->apps[slot].package.service_display&&!service_display_active(&m->apps[slot]))return -1;
 if(slot&&!emulator_available(m,slot))return -1;
 unsigned old=m->foreground;
 if(old==slot)return 0;
 if(m->direct_slot){
  if(old==m->direct_slot&&m->direct_av.focus(m->direct_av.context,0))return -1;
  if(slot==m->direct_slot&&m->direct_av.focus(m->direct_av.context,1))return -1;
 }
 release_input(m,old);
 if(old){struct app *a=&m->apps[old];if(a->state==MP_APP_FOREGROUND)a->state=MP_APP_BACKGROUND;
  struct mp_packet p={.type=MP_APP_FOCUS,.a=0};send_message(a->fd,&p,MP_PACKET_HEADER);
  if(old==m->direct_slot)a->freeze_after=mp_session_now_ms()+160;
  else if(a->descriptor.emulator||(a->installed&&!a->package.background)){app_setting(old,"cgroup.freeze","1");a->state=MP_APP_SUSPENDED;}
  if(a->frame_pending){p=(struct mp_packet){.type=MP_APP_ACK,.serial=a->serial};send_message(a->fd,&p,MP_PACKET_HEADER);a->frame_pending=0;}
 }
 m->foreground=slot;
 mp_session_emit(m,"system.app.focus",(int)slot);
 if(slot){struct app *a=&m->apps[slot];a->freeze_after=0;app_setting(slot,"cgroup.freeze","0");a->state=MP_APP_FOREGROUND;a->heartbeat=mp_session_now_ms();
  struct mp_packet p={.type=MP_APP_FOCUS,.a=1};if(a->ready)send_message(a->fd,&p,MP_PACKET_HEADER);
  m->stick_raw = !strcmp(a->descriptor.id, MP_INPUT_PLUS_ID);
  m->stick_enabled = !m->stick_raw && mp_stick_read(AT_FDCWD, MP_STICK_PROFILE, &m->stick_profile);
 }
 /* Held keys never become presses in the new app. Joystick state is explicit. */
 mp_session_sync_joystick(m);
 for(unsigned i=1;i<m->count;i++)resources(m,i);
 audio_policy(m);m->dirty=1;return 0;
}
static void app_trial(struct mp_session *m,unsigned slot,const char *verdict)
{
 struct app *a=&m->apps[slot];a->trial_done=1;
 char *args[]={"minpocket-appctl",(char *)verdict,(char *)a->descriptor.id,NULL};posix_spawn_file_actions_t actions;posix_spawn_file_actions_init(&actions);
 posix_spawn_file_actions_addopen(&actions,1,"/run/minpocket-app-platform.log",O_WRONLY|O_CREAT|O_APPEND,0600);posix_spawn_file_actions_adddup2(&actions,1,2);
 pid_t pid;if(posix_spawn(&pid,MP_PLATFORM_COMMAND,&actions,NULL,args,environ))journal(m,a->descriptor.id,"trial verdict could not be recorded");
 posix_spawn_file_actions_destroy(&actions);
 journal(m,a->descriptor.id,strcmp(verdict,"trial-confirm")?"update failed its trial; restoring the previous version":"update confirmed after its trial");
}
static void terminate(struct mp_session *m,unsigned slot,int immediate)
{
 struct app *a=&m->apps[slot];if(!slot||!a->pid)return;
 a->stop_requested=1;
 if(m->foreground==slot)focus(m,0);
 app_setting(slot,"cgroup.freeze","0");
 if(immediate){app_setting(slot,"cgroup.kill","1");kill(-a->pid,SIGKILL);}
 else if(a->resident&&a->resident_active&&a->control_fd>=0){
  /* A game in a warm host stops like a direct game: QUIT to the game and SIGTERM to the game only (the host
   * forwards RESIDENT_CANCEL). It quits normally and writes its automatic save state; the host reports FINISHED
   * and stays warm. Signalling the whole group would end the host at once, and its exit would cgroup.kill the
   * game in the middle of that save. */
  struct mp_packet p={.type=MP_APP_QUIT};send_message(a->fd,&p,MP_PACKET_HEADER);
  p=(struct mp_packet){.type=MP_APP_RESIDENT_CANCEL};send_message(a->control_fd,&p,MP_PACKET_HEADER);
  a->stop_deadline=mp_session_now_ms()+3000;
 }
 else{struct mp_packet p={.type=MP_APP_QUIT};send_message(a->fd,&p,MP_PACKET_HEADER);kill(-a->pid,SIGTERM);a->stop_deadline=mp_session_now_ms()+2000;}
 a->state=MP_APP_STOPPING;m->dirty=1;audio_policy(m);
}
/* T109: X in the task switcher. The app gets MP_APP_QUIT and time to finish (save, hand a job to its worker);
 * nothing kills it automatically. After MP_SESSION_CLOSE_GRACE_MS the switcher offers SELECT+X (force close).
 * A game in a warm host keeps its own stop path (terminate). */
static void request_close(struct mp_session *m,unsigned slot,uint64_t now)
{
 struct app *a=&m->apps[slot];if(!slot||!a->pid||a->state==MP_APP_STOPPING)return;
 a->manual_stop=1;
 if(a->resident&&a->resident_active){terminate(m,slot,0);return;}
 a->stop_requested=1;
 if(m->foreground==slot)focus(m,0);
 app_setting(slot,"cgroup.freeze","0");
 struct mp_packet p={.type=MP_APP_QUIT};send_message(a->fd,&p,MP_PACKET_HEADER);
 a->state=MP_APP_STOPPING;a->stop_deadline=0;a->close_ms=now?now:1;a->close_late=0;m->dirty=1;audio_policy(m);
}
static int job_setting(unsigned slot,const char *name,const char *value)
{char path[192];snprintf(path,sizeof path,"/sys/fs/cgroup/minpocket/job%u/%s",slot,name);return write_text(path,value);}
/* The worker must still be in this app's (or this slot's job) cgroup: a pid the app does not own is refused. */
static int worker_in(pid_t pid,const char *group,unsigned slot)
{
 char path[64],line[256],expected[64];snprintf(path,sizeof path,"/proc/%ld/cgroup",(long)pid);snprintf(expected,sizeof expected,"0::/minpocket/%s%u\n",group,slot);
 int fd=open(path,O_RDONLY|O_CLOEXEC);if(fd<0)return 0;ssize_t n=read(fd,line,sizeof line-1);close(fd);if(n<=0)return 0;line[n]=0;
 if(strcmp(line,expected))return 0;
 char status[2048];snprintf(path,sizeof path,"/proc/%ld/status",(long)pid);fd=open(path,O_RDONLY|O_CLOEXEC);if(fd<0)return 0;
 n=read(fd,status,sizeof status-1);close(fd);if(n<=0)return 0;status[n]=0;
 const char *uid=strstr(status,"\nUid:");unsigned real=0,effective=0;
 return uid&&sscanf(uid+5,"%u %u",&real,&effective)==2&&real==MP_APP_UID&&effective==MP_APP_UID;
}
static int worker_move(struct mp_session *m,unsigned slot,int to_job)
{
 struct app *a=&m->apps[slot];if(!a->worker_pid||!m->cgroups)return -1;
 if(!worker_in(a->worker_pid,to_job?"app":"job",slot)&&!worker_in(a->worker_pid,to_job?"job":"app",slot))return -1;
 char pid[24];snprintf(pid,sizeof pid,"%ld",(long)a->worker_pid);
 if(to_job){char path[128];snprintf(path,sizeof path,"/sys/fs/cgroup/minpocket/job%u",slot);
  if(mkdir(path,0755)&&errno!=EEXIST)return -1;
  if(job_setting(slot,"memory.max","201326592")||job_setting(slot,"pids.max","64"))return -1;
  a->job_reap_at=0;return job_setting(slot,"cgroup.procs",pid);}
 if(!a->pid||app_setting(slot,"cgroup.procs",pid))return -1;
 /* The job cgroup is empty once the worker is back with its app; remove it now rather than leave it behind. */
 char path[128];snprintf(path,sizeof path,"/sys/fs/cgroup/minpocket/job%u",slot);(void)rmdir(path);return 0;
}
/* Drops the session's hold: with no app process left the worker sees its channel close and exits. */
static void worker_release(struct mp_session *m,unsigned slot,uint64_t now)
{
 struct app *a=&m->apps[slot];if(!a->worker_pid)return;
 close(a->worker_fd);close(a->job_fd);a->worker_fd=a->job_fd=-1;a->worker_pid=0;
 if(a->job_active)m->dirty=1;
 a->job_active=0;a->job_stop_sent=0;a->job_label[0]=0;a->job_reap_at=now+10000;
}
static void worker_stop_job(struct mp_session *m,unsigned slot)
{
 struct app *a=&m->apps[slot];if(!a->worker_pid||!a->job_active||a->job_stop_sent)return;
 struct mp_packet p={.type=MP_WORKER_STOP};
 if(!send_message(a->job_fd,&p,MP_PACKET_HEADER)){a->job_stop_sent=1;journal(m,a->descriptor.id,"background job stop requested");}
 m->dirty=1;
}
static void worker_accept(struct mp_session *m,unsigned slot,const struct mp_packet *p,int *fds,unsigned count)
{
 struct app *a=&m->apps[slot];
 if(count!=2||a->ready||a->worker_pid||!a->installed||p->a<=0||!worker_in((pid_t)p->a,"app",slot))return;
 a->worker_pid=(pid_t)p->a;a->worker_fd=fds[0];a->job_fd=fds[1];fds[0]=fds[1]=-1;
 a->job_active=a->job_stop_sent=0;a->job_label[0]=0;
}
static void worker_poll(struct mp_session *m,unsigned slot,uint64_t now)
{
 struct app *a=&m->apps[slot];
 if(a->job_reap_at&&now>=a->job_reap_at&&!a->job_active){
  a->job_reap_at=0;job_setting(slot,"cgroup.kill","1");char path[128];snprintf(path,sizeof path,"/sys/fs/cgroup/minpocket/job%u",slot);(void)rmdir(path);
 }
 if(!a->worker_pid)return;
 for(unsigned j=0;j<8;j++){
  struct mp_packet p;ssize_t n=recv(a->job_fd,&p,sizeof p,MSG_DONTWAIT|MSG_TRUNC);
  if(n<0)break;
  if(!n){journal(m,a->descriptor.id,a->job_active?"worker exited during its background job":"worker exited");worker_release(m,slot,now);return;}
  if(n!=(ssize_t)MP_PACKET_HEADER||p.magic!=MP_SESSION_MAGIC||p.version!=MP_SESSION_VERSION||p.type!=MP_WORKER_JOB)continue;
  if(p.c){
   if(!a->job_active){
    a->job_active=1;a->job_stop_sent=0;
    journal(m,a->descriptor.id,worker_move(m,slot,1)?"background job started (job cgroup unavailable; it stops with the app)":"background job started");
   }
   a->job_percent=p.a==MP_TRAY_INDETERMINATE?MP_TRAY_INDETERMINATE:p.a<0?0:p.a>100?100:p.a;
   a->job_icon=p.b>=0&&p.b<=MP_TRAY_WARNING?p.b:MP_TRAY_TASK;
   memcpy(a->job_label,p.text,sizeof a->job_label);a->job_label[sizeof a->job_label-1]=0;m->dirty=1;
  }else if(a->job_active){
   a->job_active=0;a->job_stop_sent=0;m->dirty=1;
   journal(m,a->descriptor.id,"background job ended");
   if(a->pid&&!worker_move(m,slot,0))continue;
   worker_release(m,slot,now);return;
  }
 }
}
static void retire_stale_residents(struct mp_session *m);
#include "resident.inc"
static pid_t spawn_helper(const char *path,int channel)
{
 posix_spawn_file_actions_t actions;posix_spawn_file_actions_init(&actions);
 posix_spawn_file_actions_adddup2(&actions,channel,3);
 char *args[]={(char *)path,NULL};pid_t pid=0;
 int rc=posix_spawn(&pid,path,&actions,NULL,args,environ);posix_spawn_file_actions_destroy(&actions);
 return rc?-1:pid;
}
static int helper(struct mp_session *m,int watchdog)
{
 int pair[2];if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0,pair))return -1;
 const char *path=watchdog?"/sbin/minpocket-watchdog":"/sbin/minpocket-audio";
 int high=fcntl(pair[1],F_DUPFD_CLOEXEC,10);close(pair[1]);
 if(high<0){close(pair[0]);return -1;}
 pid_t pid=spawn_helper(path,high);close(high);
 if(pid<0){close(pair[0]);return -1;}
 if(watchdog){m->watchdog_fd=pair[0];m->watchdog_pid=pid;}
 else{m->audio_fd=pair[0];m->audio_pid=pid;m->audio_state.version=0;m->audio_seen_ms=mp_session_now_ms();audio_policy(m);audio_volume(m);audio_settings(m);}
 return 0;
}
static unsigned ensure_app(struct mp_session *,const char *);
static int start_app_with_rom(struct mp_session *m,unsigned slot,int foreground,const char *rom)
{
 if(m&&m->game_prepare)mp_game_prepare_select(m->game_prepare,NULL,NULL);
 if(!slot||slot>=m->count||!m->cgroups)return -1;
 struct app *a=&m->apps[slot];
 int trace_resume=a->resume_token[0]!=0;
 if(trace_resume)mp_startup_trace("resume_app_setup_begin");
 if(a->installed&&(!a->pid||(a->resident&&!a->resident_active&&foreground))){
  if(m->power_action)return -EBUSY;
  if(!managed_storage_allowed(m,a))return a->resume_token[0]?-EAGAIN:foreground?managed_start_queue(m,slot,rom):-EAGAIN;
 }
 if(a->pid){
  int result=a->resident&&!a->resident_active?(foreground?resident_activate(m,slot,rom):0):rom&&strcmp(a->game_rom,rom)?-EBUSY:foreground?focus(m,slot):0;
  if(!result&&foreground)managed_start_cancel(m,NULL);
  return result;
 }
 if(a->package.resident&&!a->resident_disabled&&!a->resume_token[0]&&foreground){int rc=start_app_with_rom(m,slot,0,NULL);return rc?rc:resident_activate(m,slot,rom);}
 int resident=a->package.resident&&!a->resident_disabled&&!foreground&&!a->resume_token[0];
 if(foreground&&a->package.service_display)return -1;
 if(!emulator_available(m,slot))return -1;
 char path[192];snprintf(path,sizeof path,"/sys/fs/cgroup/minpocket/app%u",slot);
 if(mkdir(path,0755)&&errno!=EEXIST)return -1;
 if(app_setting(slot,"memory.max",a->descriptor.emulator?"734003200":"201326592")||app_setting(slot,"pids.max","64")||app_setting(slot,"memory.oom.group","1"))return -1;
 app_setting(slot,"cgroup.freeze","0");
 int pair[2];if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0,pair))return -1;
 int memory=memfd_create("minpocket-app-surface",MFD_CLOEXEC|MFD_ALLOW_SEALING);
 if(memory<0){close(pair[0]);close(pair[1]);return -1;}
 if(ftruncate(memory,a->display?sizeof(struct mp_app_surface):4096)||fcntl(memory,F_ADD_SEALS,F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL)<0){close(memory);close(pair[0]);close(pair[1]);return -1;}
 struct mp_app_surface *surface=a->display?mmap(NULL,sizeof *surface,PROT_READ,MAP_SHARED,memory,0):NULL;
 if(surface==MAP_FAILED){close(memory);close(pair[0]);close(pair[1]);return -1;}
 if(trace_resume)mp_startup_trace("resume_app_ipc_ready");
 int direct_fd=-1,volume_fd=-1;
 if(a->package.direct_av&&!resident){
  if(trace_resume)mp_startup_trace("resume_device_permissions_begin");
  int devices_ready=foreground&&m->direct_av.open&&!m->direct_slot&&!direct_devices(1);
  if(trace_resume)mp_startup_trace("resume_device_permissions_end");
  if(devices_ready){
   if(trace_resume)mp_startup_trace("resume_display_handoff_begin");
   direct_fd=m->direct_av.open(m->direct_av.context,&volume_fd);
   if(trace_resume)mp_startup_trace("resume_display_handoff_end");
  }
  if(direct_fd<0){
   if(!m->direct_slot)direct_devices(0);
   if(surface)munmap(surface,sizeof *surface);
   close(pair[0]);close(pair[1]);close(memory);return -1;
  }
  m->direct_slot=slot;
 }
 int channel=fcntl(pair[1],F_DUPFD_CLOEXEC,10),buffer=fcntl(memory,F_DUPFD_CLOEXEC,10);
 posix_spawn_file_actions_t actions;posix_spawn_file_actions_init(&actions);
 posix_spawn_file_actions_adddup2(&actions,channel,3);posix_spawn_file_actions_adddup2(&actions,buffer,4);
 if(direct_fd>=0)posix_spawn_file_actions_adddup2(&actions,direct_fd,MP_DIRECT_DRM_FD);
 if(volume_fd>=0)posix_spawn_file_actions_adddup2(&actions,volume_fd,MP_DIRECT_VOLUME_FD);
 /* T109: a worker that outlived the app (background job) is handed to the new app process (app-exec skips
  * starting another one when fd 5 is a channel). */
 if(a->worker_pid&&a->worker_fd>=0)posix_spawn_file_actions_adddup2(&actions,a->worker_fd,5);
 posix_spawnattr_t attributes;posix_spawnattr_init(&attributes);posix_spawnattr_setflags(&attributes,POSIX_SPAWN_SETPGROUP);posix_spawnattr_setpgroup(&attributes,0);
 char index[16];snprintf(index,sizeof index,"%u",slot);
 char *args[]={"minpocket-app-exec",index,(char *)a->descriptor.executable,(char *)a->descriptor.id,resident?"@resident":(char *)(rom?rom:a->resume_token[0]?"":NULL),a->resume_token[0]?a->resume_token:NULL,NULL};
 if(trace_resume)mp_startup_trace("resume_spawn_begin");
 pid_t pid=0;int rc=channel<0||buffer<0?EINVAL:posix_spawn(&pid,MP_SYSTEM_APP_EXEC,&actions,&attributes,args,environ);
 if(trace_resume)mp_startup_trace("resume_spawn_return");
 posix_spawn_file_actions_destroy(&actions);posix_spawnattr_destroy(&attributes);
 if(channel>=0)close(channel);
 if(buffer>=0)close(buffer);
 close(pair[1]);close(memory);
 if(rc){
  if(direct_fd>=0){m->direct_av.close(m->direct_av.context);m->direct_slot=0;direct_devices(0);}
  if(surface)munmap(surface,sizeof *surface);
  close(pair[0]);return -1;
 }
 if(m->portrait_slot==slot)m->portrait_slot=0;
 snprintf(a->game_rom,sizeof a->game_rom,"%s",rom?rom:"");
 a->launch_error=a->launch_errno=0;
 a->pid=pid;a->fd=resident?-1:pair[0];a->control_fd=resident?pair[0]:-1;a->resident=resident;a->resident_active=0;a->resident_ready=0;if(resident)a->display=0;a->surface=surface;a->state=MP_APP_BACKGROUND;a->percent=-1;a->frame_pending=0;a->ready=0;
 a->heartbeat=mp_session_now_ms();a->manual_stop=0;a->close_ms=0;a->close_late=0;resources(m,slot);
 /* An updated app is on trial until it has run 60 s without crashing (appctl trial-confirm/trial-fail). */
 {char trial[192];snprintf(trial,sizeof trial,"/var/lib/minpocket/applications/registry/trial-%s.json",a->descriptor.id);
  a->trial=a->installed&&!access(trial,F_OK);a->trial_done=0;a->trial_started=a->heartbeat;a->stop_requested=0;}
 journal(m,a->descriptor.id,"app started");
 mp_session_emit(m,"system.app.started",(int)slot);
 if(foreground&&a->display){
  if(focus(m,slot)){terminate(m,slot,1);return -1;}
 }else audio_policy(m);
 if(foreground)managed_start_cancel(m,NULL);
 m->dirty=1;return 0;
}
static int start_app(struct mp_session *m,unsigned slot,int foreground)
{return start_app_with_rom(m,slot,foreground,NULL);}
static unsigned find_app(struct mp_session *m,const char *id)
{for(unsigned i=0;i<m->count;i++)if(!strcmp(m->apps[i].descriptor.id,id))return i;return MP_SESSION_MAX;}
static unsigned ensure_app(struct mp_session *m,const char *id)
{
 unsigned slot=find_app(m,id);if(slot<m->count&&m->apps[slot].pid)return slot;
 const struct mp_package *p=mp_packages_find(&m->packages,id);if(!p)return slot<m->count&&m->apps[slot].installed?MP_SESSION_MAX:slot;
 if(slot==MP_SESSION_MAX){for(unsigned i=1;i<m->count;i++)if(!m->apps[i].pid&&!m->apps[i].restart_at&&!m->apps[i].worker_pid&&!m->apps[i].job_reap_at){slot=i;break;}if(slot==MP_SESSION_MAX&&m->count<MP_SESSION_MAX)slot=m->count++;}
 if(slot==MP_SESSION_MAX)return slot;
 struct app *a=&m->apps[slot];int same=a->installed&&!strcmp(a->descriptor.id,id);int resident_disabled=same&&!strcmp(a->package.version,p->version)?a->resident_disabled:0;unsigned restarts=same?a->restart_count:0;uint64_t window=same?a->restart_window:0;
 /* A worker still running its background job stays with its app's slot (T109). */
 pid_t worker_pid=same?a->worker_pid:0;int worker_fd=a->worker_fd,job_fd=a->job_fd,job_active=a->job_active,job_percent=a->job_percent,job_icon=a->job_icon,job_stop_sent=a->job_stop_sent;char job_label[64];memcpy(job_label,a->job_label,sizeof job_label);uint64_t job_reap_at=a->job_reap_at;
 mp_package_clear_art(&a->package);memset(a,0,sizeof *a);
 a->job_reap_at=job_reap_at;if(worker_pid){a->worker_pid=worker_pid;a->worker_fd=worker_fd;a->job_fd=job_fd;a->job_active=job_active;a->job_percent=job_percent;a->job_icon=job_icon;a->job_stop_sent=job_stop_sent;memcpy(a->job_label,job_label,sizeof job_label);}a->restart_count=restarts;a->restart_window=window;a->resident_disabled=resident_disabled;a->package=*p;a->package.icon_art=(struct mp_app_art){0};a->package.banner_art=(struct mp_app_art){0};a->installed=1;a->display=!p->service||p->service_display;a->fd=-1;a->control_fd=-1;a->percent=-1;
 /* Pin this process and its later module requests to one catalog generation.
  * A newer installation may replace the active registry while it is running. */
 snprintf(a->executable,sizeof a->executable,"managed:app@%s",p->version);
 a->descriptor=(struct mp_app_descriptor){a->package.id,a->package.name,a->executable,(int)p->emulator,(int)p->background_audio};return slot;
}
#include "checkpoint-lifecycle.inc"
/* An update that replaced an app's version leaves its idle warm service (resident host, no game running) on the
 * old files, and launches from Home would go to it. Stop it so the next launch starts the new version. An app
 * in use keeps running; appctl keeps the version it uses until it exits. */
static void retire_stale_residents(struct mp_session *m)
{
 for(unsigned i=1;i<m->count;i++){
  struct app *a=&m->apps[i];
  if(!a->pid||!a->installed||!a->resident||a->resident_active||a->stop_requested)continue;
  const struct mp_package *p=mp_packages_find(&m->packages,a->descriptor.id);
  if(p&&!strcmp(p->version,a->package.version))continue;
  journal(m,a->descriptor.id,"stopping the warm service of the replaced version");
  terminate(m,i,0);
 }
}
static const char *service_owner(void *context,unsigned slot){struct mp_session *m=context;return slot<m->count?m->apps[slot].descriptor.id:NULL;}
static unsigned service_permissions(void *context,unsigned slot){struct mp_session *m=context;return slot<m->count&&m->apps[slot].installed?m->apps[slot].package.permissions:0;}
static int service_send(void *context,unsigned slot,struct mp_packet *p,int fd)
{
 struct mp_session *m=context;if(slot>=m->count||!m->apps[slot].pid)return -1;p->magic=MP_SESSION_MAGIC;p->version=MP_SESSION_VERSION;
 int channel=m->apps[slot].fd>=0?m->apps[slot].fd:m->apps[slot].control_fd;
 if(fd<0)return send_message(channel,p,MP_PACKET_HEADER);
 char control[CMSG_SPACE(sizeof(int))]={0};struct iovec iov={p,MP_PACKET_HEADER};struct msghdr message={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control,.msg_controllen=sizeof control};struct cmsghdr *c=CMSG_FIRSTHDR(&message);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(sizeof(int));memcpy(CMSG_DATA(c),&fd,sizeof fd);return sendmsg(channel,&message,MSG_DONTWAIT|MSG_NOSIGNAL)==MP_PACKET_HEADER?0:-1;
}
#include "module-job.inc"
#include "image-recovery-job.inc"
static int service_launch(void *context,const char *id)
{struct mp_session *m=context;if(m->boot_slot>0&&!strcmp(m->boot_checkpoint.app,id))return (int)m->boot_slot;unsigned known=find_app(m,id);if(known<m->count&&!m->apps[known].pid){struct app *a=&m->apps[known];uint64_t now=mp_session_now_ms();if(a->restart_at>now||(a->restart_count>=3&&now<a->restart_window+60000))return -1;}const struct mp_package *p=mp_packages_find(&m->packages,id);if(!p||!p->background)return -1;unsigned slot=ensure_app(m,id);return slot<m->count&&!start_app(m,slot,0)?(int)slot:-1;}
static void service_event(void *context,const char *topic,int value)
{struct mp_session *m=context;uint64_t now=mp_session_now_ms();for(unsigned i=0;i<m->packages.count;i++){struct mp_package *p=&m->packages.items[i];if(p->background&&!strcmp(p->on_event,topic)&&(!m->triggered[i]||now>=m->triggered[i]+1000)){m->triggered[i]=now;int slot=service_launch(m,p->id);if(slot>0){struct mp_packet event={.type=MP_APP_EVENT,.a=value};snprintf(event.text,sizeof event.text,"%s",topic);service_send(m,(unsigned)slot,&event,-1);}}}}
static int data_mounted(void)
{struct statfs fs;if(access(MP_DATA_LAYOUT_READY,F_OK)||statfs(MP_DATA_ROOT,&fs))return 0;
 /* Layout v2: ext4 `data` partition (storage-layout.h). */
 return (unsigned long)fs.f_type==MP_STORAGE_EXT4_MAGIC&&!access(MP_STORAGE_V3_MARKER,F_OK);}
#include "bootstrap-session.inc"
#include "managed-start.inc"
static int automation_decide(struct mp_session *,mp_ui_component_event);
#include "install-flow.inc"
#include "automation.inc"
static void late_apps(struct mp_session *m,uint64_t now)
{
 bootstrap_poll(m);
 int changed=mp_packages_changed(&m->packages);if(changed&&!m->scan_at)m->scan_at=now+200;changed=m->scan_at&&now>=m->scan_at;
 if(now>=m->next_discovery||changed){
  m->next_discovery=now+(m->boot_expected&&!m->boot_checked?20:1000);
  if(!m->packages_ready&&data_mounted()){

   if(!m->platform_attempted){mp_startup_trace("platform_spawn_begin");m->platform_attempted=1;
    (void)bootstrap_spawn(m);
    mp_startup_trace("platform_spawn_return");}
   m->packages_ready=1;m->initial_events=1;struct mp_service_host host={m,service_owner,service_permissions,service_send,service_launch,service_event,service_module};m->services=mp_services_open(host,"/media/Data");mp_services_load(m->services);changed=1;
  }
  if(m->packages_ready&&
     (changed||!m->packages.generation)
    ){m->scan_at=0;
   int trace_catalog=m->boot_expected&&!m->boot_checked;
   if(trace_catalog)mp_startup_trace("resume_catalog_scan_begin");
   int scan_result=mp_packages_scan(&m->packages,MP_NATIVE_CATALOG);
   bootstrap_catalog_result(m,scan_result);
   if(trace_catalog)mp_startup_trace("resume_catalog_scan_end");
   if(!scan_result){m->dirty=1;for(unsigned i=0;i<m->packages.count;i++)mp_services_configure(m->services,&m->packages.items[i]);mp_session_emit(m,"system.apps.changed",(int)m->packages.generation);checkpoint_boot_try(m);retire_stale_residents(m);}
  }
 }
 checkpoint_boot_try(m);
 managed_start_poll(m);
 if(m->initial_events&&!m->platform_pid&&m->packages.generation&&
    bootstrap_general_ready(m)&&
    (!m->boot_expected||!mp_session_boot_resuming(m))){
  m->initial_events=0;for(unsigned n=0;n<8;n++)if(m->pending_events[n].name[0])mp_services_publish(m->services,m->pending_events[n].name,m->pending_events[n].value);mp_session_emit(m,"system.storage.ready",1);
 }
 if(
    bootstrap_general_ready(m)&&
    (!m->boot_expected||!mp_session_boot_resuming(m)))mp_services_tick(m->services,now,time(NULL));
 automation_tick(m,time(NULL));
 if(bootstrap_general_ready(m))
 for(unsigned i=1;i<m->count;i++)if(m->apps[i].restart_at&&now>=m->apps[i].restart_at){m->apps[i].restart_at=0;char id[64],rom[512];int retry=m->apps[i].resident_retry;snprintf(rom,sizeof rom,"%s",m->apps[i].game_rom);snprintf(id,sizeof id,"%s",m->apps[i].descriptor.id);unsigned slot=ensure_app(m,id);if(slot<m->count){if(retry)start_app_with_rom(m,slot,1,*rom?rom:NULL);else start_app(m,slot,0);}}
}
static const char *state_name(int state)
{const char *names[]={"closed","background","foreground","suspended","stopping"};return state>=0&&state<=MP_APP_STOPPING?names[state]:"invalid";}
static size_t status(struct mp_session *m,char *buffer,size_t capacity)
{
 size_t n=(size_t)snprintf(buffer,capacity,"{\"version\":1,\"second_refresh_ns\":%llu,\"started_ms\":%llu,\"foreground\":\"%s\",\"switcher\":%s,\"root_keyboard_active\":%s,\"cgroups\":%s,\"render_healthy\":%s,\"audio_policy\":%d,\"audio_pid\":%ld,\"watchdog_pid\":%ld,\"recoveries\":%u,\"input_drops\":%u,\"protocol_errors\":%u,\"apps\":[",(unsigned long long)m->second_ns,(unsigned long long)m->started_ms,m->apps[m->foreground].descriptor.id,m->switcher?"true":"false",mp_session_text_active(m)?"true":"false",m->cgroups?"true":"false",m->render_healthy?"true":"false",m->audio_policy,(long)m->audio_pid,(long)m->watchdog_pid,m->recoveries,m->input_drops,m->protocol_errors);
 for(unsigned i=0;i<m->count&&n+256<capacity;i++){struct app *a=&m->apps[i];
  n+=(size_t)snprintf(buffer+n,capacity-n,"%s{\"id\":\"%s\",\"pid\":%ld,\"state\":\"%s\",\"emulator\":%s,\"progress\":%d,\"exit_status\":%d,\"launch_error\":%d,\"launch_errno\":%d,\"inputs\":%u,\"frames\":%u,\"presented\":%u,\"resident\":%s,\"resident_ready\":%s,\"resident_active\":%s,\"resident_cores\":%u}",i?",":"",a->descriptor.id,(long)a->pid,state_name(i?a->state:!m->foreground?MP_APP_FOREGROUND:MP_APP_BACKGROUND),a->descriptor.emulator?"true":"false",a->percent,a->exit_status,a->launch_error,a->launch_errno,a->inputs,a->frames,a->presented,a->resident?"true":"false",a->resident_ready?"true":"false",a->resident_active?"true":"false",a->resident_cores);
 }
 struct mp_game_prepare_stats preparation;mp_game_prepare_stats(m->game_prepare,&preparation);
 n+=(size_t)snprintf(buffer+n,capacity-n,"],\"installed_apps\":%u,\"service_drops\":%u,\"image_recovery\":{\"pid\":%ld,\"waiting\":%s,\"queued\":%s,\"timed_out\":%s},\"game_prepare\":{\"jobs\":%llu,\"canceled\":%llu,\"cache_hits\":%llu,\"core_bytes\":%llu,\"rom_bytes\":%llu,\"active\":%s}}",m->packages.count,mp_services_dropped(m->services),(long)m->image_recovery.pid,m->image_recovery.waiting?"true":"false",m->image_recovery.again?"true":"false",m->image_recovery.timed_out?"true":"false",(unsigned long long)preparation.jobs,(unsigned long long)preparation.canceled,(unsigned long long)preparation.cache_hits,(unsigned long long)preparation.core_bytes,(unsigned long long)preparation.rom_bytes,preparation.active?"true":"false");return n<capacity?n:capacity-1;
}
static unsigned switchable(const struct mp_session *m,unsigned slots[MP_SESSION_MAX]);
/* Open applications as SDK task-switcher content: Home first (brand mark), then each app with its package icon. */
/* T109 task manager: an app asked to close shows "Closing..." and, after the grace period, SELECT+X; a closed app
 * whose worker runs a background job shows the job and A reopens it; Y stops a job. */
static void switcher_view(struct mp_session *m,unsigned slots[MP_SESSION_MAX],mp_ui_task tasks[MP_SESSION_MAX],mp_ui_task_detail details[MP_SESSION_MAX],mp_ui_task_manager *manager)
{
 unsigned count=switchable(m,slots),selected=0;
 for(unsigned i=0;i<count;i++){
  struct app *a=&m->apps[slots[i]];if(slots[i]==m->selected)selected=i;
  int closing=slots[i]&&a->pid&&a->state==MP_APP_STOPPING;
  tasks[i]=(mp_ui_task){.title=a->descriptor.title,.closable=slots[i]!=0&&a->pid&&!closing};
  details[i]=(mp_ui_task_detail){0};char *status=m->switcher_status[slots[i]];status[0]=0;
  if(slots[i]){
   if(closing)snprintf(status,sizeof m->switcher_status[0],"%s",a->close_late?"Not responding":"Closing...");
   else if(a->job_active){
    const char *label=a->job_label[0]?a->job_label:"Background job";
    if(a->job_stop_sent)snprintf(status,sizeof m->switcher_status[0],"stopping...");
    else if(a->job_percent>=0)snprintf(status,sizeof m->switcher_status[0],"%d%%",a->job_percent);
    else snprintf(status,sizeof m->switcher_status[0],"%.40s",label);
   }
   details[i]=(mp_ui_task_detail){.status=status[0]?status:NULL,.accept=closing?"":!a->pid?"Open":NULL,
    .can_stop=a->job_active&&!a->job_stop_sent,.can_force=closing&&a->close_late};
  }
  if(!slots[i]){tasks[i].icon=mp_brand_switcher;tasks[i].icon_width=MP_BRAND_SWITCHER_WIDTH;tasks[i].icon_height=MP_BRAND_SWITCHER_HEIGHT;tasks[i].icon_format=MP_UI_ICON_RGBA;continue;}
  struct mp_package *p=a->installed?&a->package:(struct mp_package *)mp_packages_find(&m->packages,a->descriptor.id);
  const struct mp_app_art *art=p?mp_package_art(p,0):NULL;
  if(art){tasks[i].icon=art->argb?art->argb:art->pixels;tasks[i].icon_width=art->width;tasks[i].icon_height=art->height;tasks[i].icon_format=art->argb?MP_UI_ICON_ARGB:MP_UI_ICON_XRGB;}
 }
 *manager=(mp_ui_task_manager){.switcher={.title="Open applications",.tasks=tasks,.count=count,.selected=selected,
  .accept="Switch",.back="Back",.close="Close"},.details=details,.stop="Stop job",.force="Force close"};
}
static void toggle_switcher(struct mp_session *m)
{
 managed_start_cancel(m,NULL);
 if(m->switcher){
  m->switcher=0;
  if(m->switcher_return)focus(m,m->switcher_return);
  m->switcher_return=0;
 }else{
  m->selected=m->foreground;
  if(m->direct_slot&&m->foreground==m->direct_slot){
   if(focus(m,0))return;
   m->switcher_return=m->selected;
  }
  m->switcher=1;
 }
 m->dirty=1;
}
static void command(struct mp_session *m)
{
 for(unsigned turn=0;turn<4;turn++){
  int fd=accept4(m->server,NULL,NULL,SOCK_NONBLOCK|SOCK_CLOEXEC);if(fd<0)break;
  struct ucred peer;socklen_t len=sizeof peer;
  if(getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&peer,&len)||peer.uid){close(fd);continue;}
  unsigned slot;for(slot=0;slot<4;slot++)if(m->admin[slot]<0)break;
  if(slot==4){close(fd);continue;}
  m->admin[slot]=fd;m->admin_deadline[slot]=mp_session_now_ms()+2000;
 }
 for(unsigned turn=0;turn<4;turn++){
  int fd=m->admin[turn];if(fd<0)continue;
  char buffer[8192],verb[32]={0},id[64]={0};ssize_t n=recv(fd,buffer,255,MSG_DONTWAIT|MSG_TRUNC);
  if(n<0&&(errno==EAGAIN||errno==EWOULDBLOCK)&&mp_session_now_ms()<m->admin_deadline[turn])continue;
  m->admin[turn]=-1;
  if(n<=0||n>255){close(fd);continue;}buffer[n]=0;
  if(mp_developer_access()&&!strncmp(buffer,"game ",5)){
   buffer[strcspn(buffer,"\r\n")]=0;int game=mp_session_open_game(m,buffer+5);
   const char *reply=game?"ERR game launch":"OK";send(fd,reply,strlen(reply),MSG_NOSIGNAL);close(fd);continue;
  }
  if(sscanf(buffer,"%31s %63s",verb,id)<1){close(fd);continue;}
  {char rest[192]="",reply[4096];int used=0;if(sscanf(buffer,"%*31s %*63s %n",&used)>=0&&used>0){snprintf(rest,sizeof rest,"%s",buffer+used);rest[strcspn(rest,"\r\n")]=0;}
   int automated=automation_command(m,verb,id,rest,reply,sizeof reply);
   if(automated>=0){send(fd,reply,strlen(reply),MSG_DONTWAIT|MSG_NOSIGNAL);close(fd);m->dirty=1;continue;}}
  unsigned slot=find_app(m,id);if(!strcmp(verb,"start")||!strcmp(verb,"background"))slot=ensure_app(m,id);int rc=-1;
  if(!strcmp(verb,"list")){n=(ssize_t)status(m,buffer,sizeof buffer);rc=0;}
  else{
   if(!strcmp(verb,"checkpoint")&&mp_developer_access()){
    if(!strcmp(id,"prepare")&&!m->power_action){mp_session_power_begin(m,MP_POWER_SHUTDOWN,mp_session_now_ms());rc=0;}
    else if(!strcmp(id,"cancel")){mp_session_power_end(m,0);rc=0;}
    else if(!strcmp(id,"status")){n=snprintf(buffer,sizeof buffer,"{\"waiting\":%u,\"armed\":%d,\"error\":%d,\"resuming\":%d}",m->power_waiting,m->checkpoint_committed,mp_session_power_error(m,mp_session_now_ms()),mp_session_boot_resuming(m));send(fd,buffer,(size_t)n,MSG_NOSIGNAL);close(fd);continue;}
   }else if(!strcmp(verb,"inject")&&mp_developer_access()){
    unsigned type,code;int value;
    if(sscanf(id,"%u,%u,%d",&type,&code,&value)==3&&type<=EV_MAX&&code<KEY_CNT){
     struct input_event event={.type=(unsigned short)type,.code=(unsigned short)code,.value=value};
     (void)mp_session_input(m,&event);rc=0;
    }
   }else if(!strcmp(verb,"audio")){
    if(!strcmp(id,"exclusive"))m->audio_policy=MP_AUDIO_EXCLUSIVE,rc=0;
    if(!strcmp(id,"mix"))m->audio_policy=MP_AUDIO_MIX,rc=0;
    if(!strcmp(id,"mute"))m->audio_policy=MP_AUDIO_MUTED,rc=0;
    audio_policy(m);
    if(!rc)mp_settings_set(m->settings,MP_SETTING_AUDIO_POLICY,m->audio_policy);
   }else if(!strcmp(verb,"switcher")){toggle_switcher(m);rc=0;}
   else if(slot<m->count){
    if(!strcmp(verb,"start"))rc=start_app(m,slot,1);
    else if(!strcmp(verb,"background"))rc=start_app(m,slot,0);
    else if(!strcmp(verb,"standby")&&m->apps[slot].resident&&m->apps[slot].resident_active){app_setting(slot,"cgroup.freeze","0");struct mp_packet p={.type=MP_APP_RESIDENT_CANCEL};rc=send_message(m->apps[slot].control_fd,&p,MP_PACKET_HEADER);}
    else if(!strcmp(verb,"focus")){if(!slot||m->apps[slot].pid)rc=focus(m,slot);
     if(!rc)managed_start_cancel(m,NULL);
    }
    else if(!strcmp(verb,"stop")&&slot){
     managed_start_cancel(m,m->apps[slot].descriptor.id);
     m->apps[slot].manual_stop=1;terminate(m,slot,0);rc=0;}
    else if(!strcmp(verb,"suspend")&&slot&&m->apps[slot].pid){
     if(m->foreground==slot)focus(m,0);
     if(m->apps[slot].freeze_after)rc=0;
     else if(!app_setting(slot,"cgroup.freeze","1")){m->apps[slot].state=MP_APP_SUSPENDED;rc=0;audio_policy(m);}
    }else if(!strcmp(verb,"resume")&&slot&&m->apps[slot].pid){
     if(emulator_available(m,slot)&&!app_setting(slot,"cgroup.freeze","0")){m->apps[slot].state=MP_APP_BACKGROUND;m->apps[slot].heartbeat=mp_session_now_ms();rc=0;audio_policy(m);}
    }
   }
   n=snprintf(buffer,sizeof buffer,"%s",rc?"ERR session command rejected":"OK");
  }
  send(fd,buffer,(size_t)n,MSG_DONTWAIT|MSG_NOSIGNAL);close(fd);m->dirty=1;
 }
}
int mp_session_register(struct mp_session *m,const struct mp_app_descriptor *descriptor)
{
 if(!m||!descriptor||!descriptor->id||!descriptor->title||!descriptor->executable||m->count>=MP_SESSION_MAX)return -1;
 if(!*descriptor->id||strlen(descriptor->id)>48||strlen(descriptor->title)>48||descriptor->executable[0]!='/')return -1;
 for(const char *s=descriptor->id;*s;s++)if(!isalnum((unsigned char)*s)&&*s!='-')return -1;
 if(find_app(m,descriptor->id)<m->count)return -1;
 unsigned i=m->count++;m->apps[i].descriptor=*descriptor;m->apps[i].fd=-1;m->apps[i].control_fd=-1;m->apps[i].memfd=-1;m->apps[i].percent=-1;m->apps[i].display=1;return (int)i;
}
struct mp_session *mp_session_start(uint64_t second_refresh_ns,
                                    mp_session_joystick_focus joystick, void *context)
{
 if(!second_refresh_ns||mp_image_recovery_adoption())return NULL;
 struct mp_session *m=calloc(1,sizeof *m);if(!m)return NULL;
 bootstrap_initialize(m);
 install_init(m);
 m->server=m->audio_fd=m->watchdog_fd=-1;m->render_healthy=1;m->volume=100;m->nav_tone=MP_NAV_SOUND_DEFAULT;m->nav_volume=100;m->notification_tone=MP_NOTIFICATION_SOUND_DEFAULT;m->notification_volume=100;
 for(unsigned i=0;i<4;i++)m->admin[i]=-1;
 m->second_ns=second_refresh_ns;m->started_ms=mp_session_now_ms();
 m->joystick_focus = joystick;
 m->joystick_context = context;
 static const struct mp_app_descriptor home={"home","MinPocket","/sbin/minpocket-launcher",0,0};
 mp_session_register(m,&home);
 mp_packages_init(&m->packages);
 m->cgroups=!cgroups_start();secure_devices(m->direct_slot!=0);
 m->server=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_NONBLOCK|SOCK_CLOEXEC,0);
 struct sockaddr_un address={.sun_family=AF_UNIX};strcpy(address.sun_path,"/run/minpocket-session.sock");
 unlink(address.sun_path);
 mode_t mask=umask(0077);int rc=m->server<0?-1:bind(m->server,(struct sockaddr *)&address,sizeof address);umask(mask);
 if(rc||listen(m->server,8)){if(m->server>=0)close(m->server);m->server=-1;}
 helper(m,0);helper(m,1);write_text("/proc/sys/kernel/panic","5");
 /* Mount the /usr system image now (after the second refresh), without waiting for Data: the UI library and the
  * built-in themes become available as early as possible. Reaped as an unknown child. */
 {char *args[]={"minpocket-appctl","--mount-system",NULL};pid_t pid;if(posix_spawn(&pid,MP_PLATFORM_COMMAND,NULL,NULL,args,environ))journal(m,"system","system image mount could not start");}
 return m;
}
int mp_session_grab(struct mp_session *m,int fd)
{if(!m||fd<0)return -1;return ioctl(fd,EVIOCGRAB,1);}
int mp_session_can_restart(const struct mp_session *m)
{
 if(m->storage_pid||m->module_job.pid||m->image_recovery.pid||m->image_recovery.waiting||m->power_action)return 0;
 for(unsigned i=1;i<m->count;i++)
  if(m->apps[i].pid&&(!m->apps[i].resident||m->apps[i].resident_active))return 0;
 return 1;
}
int mp_session_pollfds(struct mp_session *m,struct pollfd *fds,int capacity)
{
 int n=0;if(!m)return 0;
 if(n<capacity&&m->module_job.pending)fds[n++]=(struct pollfd){m->module_job.channel,POLLIN,0};
 for(unsigned i=0;i<4&&n<capacity;i++)if(m->admin[i]>=0)fds[n++]=(struct pollfd){m->admin[i],POLLIN,0};
 if(n<capacity&&m->server>=0)fds[n++]=(struct pollfd){m->server,POLLIN,0};
 for(unsigned i=1;i<m->count&&n<capacity;i++){if(m->apps[i].fd>=0)fds[n++]=(struct pollfd){m->apps[i].fd,POLLIN,0};if(n<capacity&&m->apps[i].resident&&m->apps[i].control_fd>=0)fds[n++]=(struct pollfd){m->apps[i].control_fd,POLLIN,0};}
 if(n<capacity&&m->audio_fd>=0)fds[n++]=(struct pollfd){m->audio_fd,POLLIN,0};
 if(n<capacity&&m->packages.notify>=0)fds[n++]=(struct pollfd){m->packages.notify,POLLIN,0};
 if(n<capacity&&m->install.notify>=0&&m->install.watch>=0)fds[n++]=(struct pollfd){m->install.notify,POLLIN,0};
 int service=mp_services_fd(m->services);if(n<capacity&&service>=0)fds[n++]=(struct pollfd){service,POLLIN,0};
 return n;
}
int mp_session_child(struct mp_session *m,pid_t pid,int exit_status)
{
 if(m&&install_child(m,pid,exit_status))return 1;
 if(m&&m->image_recovery.pid>0&&pid==m->image_recovery.pid){image_recovery_reaped(m,exit_status);return 1;}
 /* This subreaper also adopts an interrupted producer's orphan worker. A recovery that
  * observed its lease busy must retry on that actual death event. Coalesce
  * deaths arriving while the recovery child runs, without timer rescans. */
 int image_event=m&&(m->image_recovery.pid>0||m->image_recovery.waiting);
 if(image_event)image_recovery_request(m);
 if(m&&m->module_job.pid>0&&pid==m->module_job.pid){m->module_job.pid=0;module_job_tick(m,mp_session_now_ms());if(m->module_job.pending)module_job_cancel(m,EIO);return 1;}
 if(m&&m->boot_hint_pid>0&&pid==m->boot_hint_pid){m->boot_hint_pid=0;if(!WIFEXITED(exit_status)||WEXITSTATUS(exit_status))journal(m,"resume","startup marker clear failed");return 1;}
 if(m&&m->storage_pid>0&&pid==m->storage_pid){
  m->storage_pid=0;
  int result=WIFEXITED(exit_status)?WEXITSTATUS(exit_status):EIO;
  if(m->storage_operation==MP_SYSTEM_STORAGE_GAMES_WRITABLE&&!result)m->games_writable=1;
  if(m->storage_operation==MP_SYSTEM_STORAGE_GAMES_READONLY){
   if(!result)m->games_writable=0;
   else if(m->games_writable)m->games_retry=mp_session_now_ms()+2000;
  }
  unsigned slot=m->storage_slot;
  if(slot<m->count&&m->apps[slot].pid==m->storage_app){
   struct mp_packet p={.serial=m->storage_id,.a=m->storage_operation};
   system_reply(m->apps[slot].fd,&p,result,NULL,0);
  }
  mp_session_emit(m,"system.storage.changed",1);
  return 1;
 }
 if(!m)return 0;
 mp_shutdown_trace("session_child_reaped",pid,exit_status);
 if(pid==m->platform_pid){mp_startup_trace("platform_child_reaped");m->platform_pid=0;m->packages.generation=0;
  bootstrap_child(m,exit_status);
  /* A completed child requires one fresh scan immediately. Do not wait for a
   * timer or trust a generation sampled before storage/catalog publication. */
  m->next_discovery=0;
  return 1;}
 if(pid==m->audio_pid){close(m->audio_fd);m->audio_fd=-1;m->audio_pid=0;m->audio_restart_at=mp_session_now_ms()+1000;return 1;}
 if(pid==m->watchdog_pid){close(m->watchdog_fd);m->watchdog_fd=-1;m->watchdog_pid=0;return 1;}
 for(unsigned i=1;i<m->count;i++)if(m->apps[i].pid==pid){
  if(m->module_job.pending&&m->module_job.slot==i)module_job_cancel(m,ECANCELED);
  struct app *a=&m->apps[i];exit_status=WIFEXITED(exit_status)?WEXITSTATUS(exit_status):WIFSIGNALED(exit_status)?128+WTERMSIG(exit_status):exit_status;if(m->foreground==i)focus(m,0);
  app_setting(i,"cgroup.kill","1");if(a->fd>=0)close(a->fd);if(a->resident&&a->control_fd>=0)close(a->control_fd);a->control_fd=-1;
  if(i==m->direct_slot){
   m->direct_av.close(m->direct_av.context);m->direct_slot=0;direct_devices(0);
   if(m->foreground==i)m->foreground=0;
  }
  if(a->surface)munmap(a->surface,sizeof *a->surface);
  if(a->network_deadline){close(a->network_fd);a->network_deadline=0;}
  if(m->power_action==MP_POWER_SHUTDOWN&&m->foreground==0&&(m->power_waiting&(1u<<i))&&a->descriptor.emulator&&!a->power_quit)m->checkpoint_error=EPIPE;
  a->power_quit=0;
  if(m->modal_return==i)m->modal_return=0;
  if(m->boot_slot==(int)i){if(!m->boot_done)mp_session_notify(m,MP_NOTIFICATION_ERROR,"The saved game could not resume. Returned to Home.");m->boot_slot=0;m->boot_done=0;a->resume_token[0]=0;}
  a->power_watch=0;a->log_after=a->secret_after=0;
  m->power_waiting&=~(1u<<i);m->power_thawed&=~(1u<<i);
  char ended[48];snprintf(ended,sizeof ended,"app exited status=%d",exit_status);journal(m,a->descriptor.id,ended);
  /* A crash during the trial (non-zero exit nobody requested) rolls the update back. A requested stop or a
   * normal exit leaves the trial pending; a resident start refusal is not a crash. (A closed channel also sets
   * MP_APP_STOPPING, so requested stops are tracked separately.) */
  if(a->trial&&!a->trial_done&&exit_status&&!a->stop_requested&&!a->manual_stop&&!m->power_action&&
     !(a->resident&&!a->resident_ready&&(exit_status==126||exit_status==127))){
   app_trial(m,i,"trial-fail");
   char message[160];snprintf(message,sizeof message,"%s update failed. The previous version was restored.",a->package.name[0]?a->package.name:a->descriptor.id);
   mp_session_notify(m,MP_NOTIFICATION_ERROR,message);
  }
  mp_services_detach(m->services,i);mp_session_emit(m,"system.app.exited",(int)i);
  /* A short-lived resident can be reaped before its queued READY refusal is
   * polled. Keep the reserved startup failure equivalent to that refusal;
   * otherwise a foreground request becomes only a background restart. */
  if(a->resident&&!a->resident_ready&&(exit_status==126||exit_status==127))a->resident_disabled=1;
  if(a->installed&&a->package.restart&&!a->manual_stop&&exit_status&&a->package.background&&!(a->resident&&a->resident_disabled)){uint64_t now=mp_session_now_ms();if(now>a->restart_window+60000){a->restart_window=now;a->restart_count=0;}if(a->restart_count<3)a->restart_at=now+(1000u<<a->restart_count++);}
  if(a->resident&&a->resident_disabled&&a->resident_active&&!a->manual_stop){a->resident_retry=1;a->restart_at=mp_session_now_ms()+50;}
  a->fd=-1;a->surface=NULL;a->pid=0;a->state=MP_APP_CLOSED;a->exit_status=exit_status;a->percent=-1;a->frame_pending=0;a->close_ms=0;a->close_late=0;
  if(a->worker_pid&&!a->job_active)worker_release(m,i,mp_session_now_ms());
  if(a->installed&&!image_event)image_recovery_request(m);
  ++m->recoveries;m->switcher=0;m->dirty=1;audio_policy(m);return 1;
 }
 return 0;
}
static void receive_notification(struct mp_session *m,unsigned source,const struct mp_packet *p,size_t bytes,uint64_t now)
{
    if ((unsigned)p->a>MP_NOTIFICATION_ERROR || p->b<=0 || p->b>MP_NOTIFICATION_TEXT_MAX ||
        (p->c!=0 && p->c!=1)) return;
    const size_t length=(size_t)p->b, offset=offsetof(struct mp_packet,text);
    size_t expected=offset+length+1+(p->c?MP_NOTIFICATION_ICON_SIZE*MP_NOTIFICATION_ICON_SIZE:0);
    if (expected<MP_PACKET_HEADER) expected=MP_PACKET_HEADER;
    if (bytes!=expected) return;
    const uint8_t *payload=(const uint8_t *)p+offset;
    if (payload[length] || memchr(payload,0,length)) return;
    if (mp_notifications_post(&m->notifications,source,(enum mp_notification_type)p->a,
        (const char *)payload,p->c?payload+length+1:NULL,now)){m->dirty=1;sound_effect(m,p->a==MP_NOTIFICATION_WARNING||p->a==MP_NOTIFICATION_ERROR?MP_SOUND_ALERT:MP_SOUND_NOTICE);}
}
#ifdef __aarch64__
static void transpose_frame(uint32_t *portrait,const uint32_t *pixels)
{
 enum { STRIPE = 16 };
 /* Transpose in cached memory before writing complete scanout rows. */
 for(unsigned x=0;x<MP_APP_WIDTH;x+=STRIPE){
  for(unsigned y=0;y<MP_APP_HEIGHT;y+=4){
   for(unsigned col=0;col<STRIPE;col+=4){
    uint32_t *dest=portrait+(MP_APP_WIDTH-1-x-col)*MP_APP_HEIGHT+y;
    const uint32_t *src=pixels+y*MP_APP_WIDTH+x+col;
    uint32x4x2_t a=vtrnq_u32(vld1q_u32(src),vld1q_u32(src+MP_APP_WIDTH));
    uint32x4x2_t b=vtrnq_u32(vld1q_u32(src+2*MP_APP_WIDTH),vld1q_u32(src+3*MP_APP_WIDTH));
    vst1q_u32(dest,vcombine_u32(vget_low_u32(a.val[0]),vget_low_u32(b.val[0])));
    vst1q_u32(dest-MP_APP_HEIGHT,vcombine_u32(vget_low_u32(a.val[1]),vget_low_u32(b.val[1])));
    vst1q_u32(dest-2*MP_APP_HEIGHT,vcombine_u32(vget_high_u32(a.val[0]),vget_high_u32(b.val[0])));
    vst1q_u32(dest-3*MP_APP_HEIGHT,vcombine_u32(vget_high_u32(a.val[1]),vget_high_u32(b.val[1])));
   }
  }
 }
}
#endif
#ifdef __aarch64__
static void stage_emulator_frame(struct mp_session *m, unsigned slot)
{
 struct app *a=&m->apps[slot];
 if(!a->descriptor.emulator)return;
 if(!m->portrait_frame)m->portrait_frame=malloc(MP_APP_PIXELS*sizeof(uint32_t));
 if(!m->portrait_frame)return;
 transpose_frame(m->portrait_frame,a->surface->pixels[a->frame]);
 m->portrait_slot=slot;
 /* Release the shared frame without waiting for the panel's next refresh. */
 mp_session_painted(m);
}
#endif
/* SDK 1.14.0: keep what this frame changed. Emulator apps keep whole landscape frames (their staged transpose). */
static void record_damage(struct app *a,const struct mp_packet *p)
{
 struct app_damage *d=&a->damage[a->frames%(sizeof a->damage/sizeof *a->damage)];
 int portrait=!a->descriptor.emulator&&(p->b&MP_FRAME_PORTRAIT);
 *d=(struct app_damage){.frame=a->frames,.full=1};
 if(!a->descriptor.emulator&&(p->b&MP_FRAME_DAMAGE)&&portrait==a->portrait&&p->c>0&&p->c<=MP_FRAME_MAX_RECTS){
  d->full=0;
  for(int i=0;i<p->c;i++){
   struct mp_frame_rect r;memcpy(&r,p->text+(size_t)i*sizeof r,sizeof r);
   int x0=r.x<0?0:r.x,y0=r.y<0?0:r.y,x1=r.x+r.width,y1=r.y+r.height;
   x1=x1>MP_APP_WIDTH?MP_APP_WIDTH:x1;
   y1=y1>MP_APP_HEIGHT?MP_APP_HEIGHT:y1;
   if(x1>x0&&y1>y0)d->rects[d->count++]=(struct mp_frame_rect){(int16_t)x0,(int16_t)y0,(int16_t)(x1-x0),(int16_t)(y1-y0)};
  }
 }
 a->portrait=portrait;
}
int mp_session_tick(struct mp_session *m,uint64_t now)
{
 if(m&&mp_keyboard_active(m->root_keyboard)&&mp_keyboard_tick(m->root_keyboard,now))m->dirty=1;
 if(!m)return 0;
 module_job_tick(m,now);
 image_recovery_tick(m,now);
 if(m->notifications.count && mp_notifications_tick(&m->notifications,now))m->dirty=1;
 int saved;
 if(!mp_settings_get(m->settings,MP_SETTING_VOLUME,&saved)&&saved!=m->volume){m->volume=saved;audio_volume(m);}
 if(!mp_settings_get(m->settings,MP_SETTING_AUDIO_POLICY,&saved)&&saved!=m->audio_policy){m->audio_policy=saved;audio_policy(m);}
 int sound_changed=0;
 if(!mp_settings_get(m->settings,MP_SETTING_SOUND_OUTPUT,&saved)&&saved!=m->sound_output){m->sound_output=saved;sound_changed=1;}
 if(!mp_settings_get(m->settings,MP_SETTING_NAV_SOUND,&saved)&&saved!=m->nav_sound){m->nav_sound=saved;sound_changed=1;}
 if(!mp_settings_get(m->settings,MP_SETTING_NOTIFICATION_SOUND,&saved)&&saved!=m->notification_sound){m->notification_sound=saved;sound_changed=1;}
 if(!mp_settings_get(m->settings,MP_SETTING_NAV_TONE,&saved)&&saved!=m->nav_tone){m->nav_tone=saved;sound_changed=1;}
 if(!mp_settings_get(m->settings,MP_SETTING_NAV_VOLUME,&saved)&&saved!=m->nav_volume){m->nav_volume=saved;sound_changed=1;}
 if(!mp_settings_get(m->settings,MP_SETTING_NOTIFICATION_TONE,&saved)&&saved!=m->notification_tone){m->notification_tone=saved;sound_changed=1;}
 if(!mp_settings_get(m->settings,MP_SETTING_NOTIFICATION_VOLUME,&saved)&&saved!=m->notification_volume){m->notification_volume=saved;sound_changed=1;}
 if(sound_changed)audio_settings(m);
 if(m->boot_hint_pid>0&&m->boot_hint_deadline&&now>=m->boot_hint_deadline){kill(m->boot_hint_pid,SIGKILL);m->boot_hint_deadline=0;journal(m,"resume","startup marker clear timed out");}
 if(m->boot_expected&&!m->boot_checked&&m->boot_deadline&&now>=m->boot_deadline){
  m->boot_checked=1;m->boot_disarm=1;m->boot_error=ETIMEDOUT;checkpoint_hint_clear(m);
  mp_session_notify(m,MP_NOTIFICATION_WARNING,"Resume startup timed out. Started Home.");
 }
 late_apps(m,now);
 install_tick(m,now);
 system_tick(m,now);
 if(now>=m->next_beat){
  struct mp_packet p={.type=MP_WATCHDOG_BEAT};
  int audio_healthy=m->audio_pid?now<m->audio_seen_ms+15000:m->audio_restarts<3;
  if(m->render_healthy&&audio_healthy)send_message(m->watchdog_fd,&p,MP_PACKET_HEADER);
  m->next_beat=now+500;
 }
 command(m);
 if(!m->audio_pid&&m->audio_restarts<3&&now>=m->audio_restart_at){++m->audio_restarts;helper(m,0);m->audio_restart_at=now+1000;}
 struct mp_packet p;ssize_t audio_bytes;
 while(m->audio_fd>=0&&(audio_bytes=recv(m->audio_fd,&p,sizeof p,MSG_DONTWAIT|MSG_TRUNC))>0)
  if(audio_bytes==(ssize_t)MP_PACKET_HEADER&&p.magic==MP_SESSION_MAGIC&&p.type==MP_AUDIO_REPORT){m->audio_seen_ms=now;struct mp_audio_state state;memcpy(&state,p.text,sizeof state);if(state.version==1)m->audio_state=state;}
 if(m->audio_pid&&now>=m->audio_seen_ms+6000)kill(m->audio_pid,SIGKILL);
 for(unsigned i=1;i<m->count;i++){
  struct app *a=&m->apps[i];worker_poll(m,i,now);
  if(a->close_ms&&!a->close_late&&a->state==MP_APP_STOPPING&&now>=a->close_ms+MP_SESSION_CLOSE_GRACE_MS){a->close_late=1;m->dirty=1;}
  if(!a->pid)continue;
  if(a->freeze_after&&now>=a->freeze_after){
   a->freeze_after=0;
   if(a->state==MP_APP_BACKGROUND&&!app_setting(i,"cgroup.freeze","1"))
    a->state=MP_APP_SUSPENDED;
  }
  resident_poll(m,i,now);
  for(unsigned j=0;j<8&&a->fd>=0;j++){
   char control[CMSG_SPACE(2*sizeof(int))];struct iovec iov={&p,sizeof p};
   struct msghdr message={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control,.msg_controllen=sizeof control};
   ssize_t n=recvmsg(a->fd,&message,MSG_DONTWAIT|MSG_CMSG_CLOEXEC);if(n<0)break;
   if(message.msg_flags&MSG_TRUNC)n=(ssize_t)sizeof p+1;
   {int fds[2]={-1,-1};unsigned count=0;
    for(struct cmsghdr *c=CMSG_FIRSTHDR(&message);c;c=CMSG_NXTHDR(&message,c))
     if(c->cmsg_level==SOL_SOCKET&&c->cmsg_type==SCM_RIGHTS)
      for(size_t k=0;k<(c->cmsg_len-CMSG_LEN(0))/sizeof(int);k++){int fd;memcpy(&fd,CMSG_DATA(c)+k*sizeof fd,sizeof fd);if(count<2)fds[count]=fd;else close(fd);count++;}
    if(count&&n==(ssize_t)MP_PACKET_HEADER&&p.magic==MP_SESSION_MAGIC&&p.version==MP_SESSION_VERSION&&p.type==MP_APP_WORKER)worker_accept(m,i,&p,fds,count);
    for(unsigned k=0;k<2;k++)if(fds[k]>=0)close(fds[k]);}
   if(p.type==MP_APP_WORKER&&n>=(ssize_t)MP_PACKET_HEADER)continue;
   if(!n){
    if(a->resident&&a->resident_active){close(a->fd);a->fd=-1;break;}
    if(a->installed&&!a->display){close(a->fd);a->fd=-1;a->ready=1;break;}
    if(m->foreground==i)focus(m,0);
    close(a->fd);a->fd=-1;a->state=MP_APP_STOPPING;a->stop_deadline=now+1000;break;
   }
   if(n<(ssize_t)MP_PACKET_HEADER||n>(ssize_t)sizeof p||p.magic!=MP_SESSION_MAGIC||p.version!=MP_SESSION_VERSION){++m->protocol_errors;terminate(m,i,1);break;}
   if(p.type==MP_APP_RETURN_HOME){if(i==m->foreground)focus(m,0);continue;}
   if(p.type==MP_APP_ERROR){a->launch_error=p.b;a->launch_errno=p.a;}
   if(p.type==MP_APP_HEARTBEAT||p.type==MP_APP_HELLO)a->heartbeat=now;
   if(p.type==MP_APP_HELLO){a->display=(!a->installed||!a->package.service||a->package.service_display)&&p.a!=MP_HELLO_SERVICE;a->ready=1;if(!a->display&&m->foreground==i)focus(m,0);p=(struct mp_packet){.type=MP_APP_FOCUS,.a=(int)(i==m->foreground)};send_message(a->fd,&p,MP_PACKET_HEADER);}
   else if(p.type==MP_APP_FRAME){
    if(!a->display||!a->surface||p.a<0||p.a>1||a->frame_pending){++m->protocol_errors;terminate(m,i,1);break;}
    if(i==m->foreground){
     a->frame=p.a;++a->frames;a->frame_pending=1;a->serial=p.serial;m->frame_dirty=1;
     record_damage(a,&p);
#ifdef __aarch64__
     stage_emulator_frame(m,i);
#endif
    }
    else{p.type=MP_APP_ACK;send_message(a->fd,&p,MP_PACKET_HEADER);}
   }else if(p.type==MP_APP_PROGRESS||p.type==MP_APP_TRAY_TEXT){
    if(a->installed&&!(a->package.permissions&MP_PERMISSION_TRAY))continue;
    int was_active=a->package.service_display&&service_display_active(a);
    a->tray_text=p.type==MP_APP_TRAY_TEXT;
    a->tray_icon=p.b>=0&&p.b<=MP_TRAY_WARNING?p.b:MP_TRAY_TASK;
    a->percent=p.a==MP_TRAY_INDETERMINATE?MP_TRAY_INDETERMINATE:p.a<0?MP_TRAY_HIDDEN:p.a>100?100:p.a;
    memcpy(a->progress,p.text,sizeof a->progress);
    a->progress[sizeof a->progress-1]=0;
    if(a->package.service_display&&was_active!=service_display_active(a))m->dirty=1;
   }
   else if(p.type==MP_APP_NOTIFY){if(a->ready)receive_notification(m,i,&p,(size_t)n,now);}
   else if(p.type==MP_APP_SYSTEM_REQUEST){if(a->ready)system_request(m,i,&p,(size_t)n,now);}
   else if(mp_services_packet(m->services,i,&p,(size_t)n)){}
   else if(p.type==MP_APP_PCM&&n==(ssize_t)sizeof p){if(a->installed&&!(a->package.permissions&MP_PERMISSION_AUDIO))continue;p.a=(int)i;send_message(m->audio_fd,&p,sizeof p);}
  }
  if(a->resident&&a->resident_active&&a->ready)a->resident_deadline=0;
  if(!(a->installed&&!a->display)&&a->state!=MP_APP_SUSPENDED&&a->state!=MP_APP_STOPPING&&now>=a->heartbeat&&now-a->heartbeat>(i==m->foreground?6000u:15000u))terminate(m,i,1);
  if(a->state==MP_APP_STOPPING&&a->stop_deadline&&now>=a->stop_deadline){terminate(m,i,1);a->stop_deadline=0;}
  if(a->trial&&!a->trial_done&&a->pid&&a->state!=MP_APP_STOPPING&&now>=a->trial_started+60000)app_trial(m,i,"trial-confirm");
 }
 if(now>=m->next_report){
  m->next_report=now+1000;secure_devices(m->direct_slot!=0);
  struct stat sd;
  int present=!stat("/run/minpocket-sd2.sequence",&sd);
  if(present!=m->storage_seen||(present&&(sd.st_mtim.tv_sec!=m->storage_stamp.tv_sec||
      sd.st_mtim.tv_nsec!=m->storage_stamp.tv_nsec))){
   m->storage_seen=present;
   if(present)m->storage_stamp=sd.st_mtim;
   mp_session_emit(m,"system.storage.changed",present);
  }
  for(unsigned i=1;i<m->count;i++)if(m->apps[i].pid&&!m->apps[i].io_applied)resources(m,i);
  char buffer[8192];size_t n=status(m,buffer,sizeof buffer);
  int fd=open("/run/minpocket-session-status.json.tmp",O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);
  if(fd>=0){if(write(fd,buffer,n)==(ssize_t)n){close(fd);rename("/run/minpocket-session-status.json.tmp","/run/minpocket-session-status.json");}else close(fd);}
 }
 if(!m->boot_checked&&now>=m->started_ms+15000){m->boot_checked=1;journal(m,"resume","storage unavailable; Home fallback");}
 if(m->boot_slot>0&&!m->boot_done){unsigned slot=(unsigned)m->boot_slot;if(!m->apps[slot].pid||m->boot_error||now>=m->boot_deadline){
  if(m->apps[slot].pid)terminate(m,slot,1);
  m->boot_done=1;m->boot_slot=0;mp_session_notify(m,MP_NOTIFICATION_ERROR,"The saved game could not resume. Returned to Home.");
 }}
 /* 2: only the foreground app presented a frame (mp_session_paint_since() may copy just its damage). */
 int changed=m->dirty?1:m->frame_dirty?2:0;m->dirty=0;m->frame_dirty=0;return changed;
}
/* Switcher entries: Home, open apps (also while closing, for SELECT+X), and closed apps whose worker still runs
 * a background job (A reopens them). */
static int switcher_entry(const struct mp_session *m,unsigned i)
{
 const struct app *a=&m->apps[i];
 if(!a->pid)return a->worker_pid&&a->job_active;
 if(!a->ready||!a->display)return 0;
 if(a->state==MP_APP_STOPPING)return a->close_ms!=0;
 return !a->package.service_display||service_display_active(a);
}
static unsigned switchable(const struct mp_session *m,unsigned slots[MP_SESSION_MAX])
{unsigned n=0;slots[n++]=0;for(unsigned i=1;i<m->count;i++)if(switcher_entry(m,i))slots[n++]=i;return n;}
static void mode_input(struct mp_session *m,int value,uint64_t now)
{
 if(value==1&&!m->mode_held){m->mode_held=1;m->mode_used=0;m->mode_down=now;if(m->mode_first&&now>=m->mode_release&&now-m->mode_release<=350){m->mode_pair=1;m->mode_first=0;release_input(m,m->foreground);toggle_switcher(m);}else{m->mode_pair=0;m->mode_first=0;}}
 else if(!value&&m->mode_held){m->mode_held=0;if(m->mode_pair){m->mode_pair=0;return;}m->mode_first=!m->mode_used&&now>=m->mode_down&&now-m->mode_down<=250;m->mode_release=now;}
}
void mp_session_capture_input(struct mp_session *m,int capture)
{
 if(m&&capture)managed_start_cancel(m,NULL);
 if(!m||m->input_captured==capture)return;
 m->input_captured=capture;
 if(capture&&m->root_keyboard)mp_keyboard_suspend(m->root_keyboard);
 if(capture){
  release_input(m,m->foreground);
  memset(m->keys,0,sizeof m->keys);
  m->mode_first=m->mode_held=m->mode_pair=0;
 }else{
  mp_session_sync_joystick(m);
 }
}
void mp_session_sound_preview(struct mp_session *m,unsigned effect,int sound)
{
 if(!m||m->foreground||m->input_captured||m->switcher||m->mode_held||m->power_action)return;
 if(effect!=MP_SOUND_NAV&&effect!=MP_SOUND_NOTICE)return;
 if((effect==MP_SOUND_NAV?!mp_navigation_sound_valid(sound):!mp_notification_sound_valid(sound))||!mp_sound_effect_allowed(effect,m->nav_sound,m->notification_sound,0,m->audio_policy==MP_AUDIO_MUTED))return;
 struct mp_packet packet={.type=MP_AUDIO_PREVIEW,.a=(int)effect,.b=sound};send_message(m->audio_fd,&packet,MP_PACKET_HEADER);
}
int mp_session_home_audio(struct mp_session *m,const int16_t *samples)
{
 /* Home foreground only; never while a system modal, the switcher or a power transition owns the screen. */
 if(!m||m->audio_fd<0||m->foreground||m->switcher||m->power_action)return -1;
 struct mp_packet packet={.type=MP_AUDIO_HOME_PCM,.a=samples?0:1};
 if(!samples)return send_message(m->audio_fd,&packet,MP_PACKET_HEADER);
 memcpy(packet.audio,samples,sizeof packet.audio);return send_message(m->audio_fd,&packet,sizeof packet);
}
void mp_session_navigation_repeat(struct mp_session *m)
{
 if(!m||m->foreground||m->input_captured||m->switcher||m->mode_held)return;
 sound_effect(m,MP_SOUND_NAV);
}
int mp_session_input_with_feedback(struct mp_session *m,const struct input_event *event,int navigation_feedback)
{
 if(!m)return 0;
 if(m->managed_pending.active&&!m->foreground&&event->type==EV_KEY&&event->value==1&&
    (event->code==KEY_POWER||mp_ui_controls_code(event->code)==BTN_SOUTH))managed_start_cancel(m,NULL);
 if(event->type==EV_KEY&&(event->code==KEY_VOLUMEDOWN||event->code==KEY_VOLUMEUP)){
  if(event->value==1){ /* the launcher's timer repeats a held key; kernel repeats (2) never step */
   int next=m->volume+(event->code==KEY_VOLUMEUP?5:-5);
   if(next>=0&&next<=100){m->volume=next;audio_volume(m);mp_settings_set(m->settings,MP_SETTING_VOLUME,next);}
   m->volume_changed=mp_session_now_ms();m->dirty=1;
  }
  return 1;
 }
 if(m->input_captured)return 1;
 if(mp_keyboard_active(m->root_keyboard)&&event->type==EV_KEY&&event->code!=KEY_POWER){
  mp_event key={.type=MP_EVENT_INPUT,.a=event->type,.b=event->code,.c=event->value};
  (void)mp_keyboard_handle_event(m->root_keyboard,&key,mp_session_now_ms());
  m->dirty=1;return 1;
 }
 if(install_input(m,event))return 1;
 if(navigation_feedback&&event->type==EV_KEY&&event->value==1&&!m->mode_held&&(!m->foreground||!m->apps[m->foreground].descriptor.emulator)&&
    (event->code==KEY_LEFT||event->code==KEY_RIGHT||event->code==KEY_UP||event->code==KEY_DOWN||event->code==BTN_EAST||event->code==BTN_SOUTH||event->code==BTN_NORTH||event->code==BTN_WEST))sound_effect(m,MP_SOUND_NAV);
 if(event->type==EV_KEY&&event->code==BTN_MODE){mode_input(m,event->value,mp_session_now_ms());return 1;}
 /* Screenshot: hold M and press R1. Both the press and its release stay with the OS. */
 if(event->type==EV_KEY&&event->code==BTN_TR&&(m->screenshot_key||(m->mode_held&&event->value==1))){
  if(event->value==1){m->mode_used=1;m->screenshot_key=1;m->screenshot_pending=1;}
  else if(!event->value)m->screenshot_key=0;
  return 1;
 }
 if(event->type==EV_KEY&&event->value==1){
  m->mode_first=0;
  if(m->mode_held)m->mode_used=1;
 }
 if(event->type==EV_KEY&&event->code==KEY_POWER){focus(m,0);m->switcher=0;return 0;}
 if(event->type==EV_KEY&&event->code<KEY_CNT)m->keys[event->code]=event->value!=0;
 if(event->type==EV_ABS&&event->code<ABS_CNT)m->axes[event->code]=event->value;
 if(m->switcher){
  struct input_event logical=*event;logical.code=(unsigned short)mp_ui_controls_code(event->code);event=&logical;
  if(event->type==EV_KEY&&event->value==1){
   unsigned slots[MP_SESSION_MAX];mp_ui_task tasks[MP_SESSION_MAX];mp_ui_task_detail details[MP_SESSION_MAX];mp_ui_task_manager view;switcher_view(m,slots,tasks,details,&view);
   enum mp_ui_input_key key=event->code==KEY_DOWN||event->code==KEY_RIGHT||event->code==BTN_TR?MP_UI_KEY_RIGHT:
    event->code==KEY_UP||event->code==KEY_LEFT||event->code==BTN_TL?MP_UI_KEY_LEFT:event->code==BTN_EAST?MP_UI_KEY_ACCEPT:
    event->code==BTN_SOUTH?MP_UI_KEY_BACK:event->code==BTN_NORTH?MP_UI_KEY_TOGGLE:event->code==BTN_WEST?MP_UI_KEY_MENU:MP_UI_KEY_NONE;
   enum mp_ui_task_action action=mp_ui_task_manager_key(&view,key,m->keys[BTN_SELECT]);
   if(view.switcher.count)m->selected=slots[view.switcher.selected];
   if(action==MP_UI_TASK_BACK)toggle_switcher(m);
   else if(action==MP_UI_TASK_CLOSE){journal(m,m->apps[m->selected].descriptor.id,"close requested");request_close(m,m->selected,mp_session_now_ms());}
   else if(action==MP_UI_TASK_FORCE){journal(m,m->apps[m->selected].descriptor.id,"force close");terminate(m,m->selected,1);}
   else if(action==MP_UI_TASK_STOP)worker_stop_job(m,m->selected);
   else if(action==MP_UI_TASK_SWITCH&&m->selected&&!m->apps[m->selected].pid){
    /* A closed app with a running job: reopen it on the same worker. Slot 0 is MinPocket itself (no pid of its
     * own), which is always focused, never reopened. */
    unsigned slot=m->selected;char id[64];snprintf(id,sizeof id,"%s",m->apps[slot].descriptor.id);slot=ensure_app(m,id);
    if(slot<m->count&&!start_app(m,slot,1)){m->switcher=0;m->switcher_return=0;}
   }
   else if(action==MP_UI_TASK_SWITCH){focus(m,m->selected);m->switcher=0;m->switcher_return=0;}
   m->dirty=1;
  }return 1;
 }
 if(!m->foreground)return 0;
 struct mp_packet p={.type=MP_APP_INPUT,.a=event->type,.b=event->code,.c=event->value};
 if(event->type==EV_ABS)p.c=stick_value(m,event->code,event->value);
 if(send_message(m->apps[m->foreground].fd,&p,MP_PACKET_HEADER)){++m->input_drops;terminate(m,m->foreground,1);}
 else ++m->apps[m->foreground].inputs;
 return 1;
}
int mp_session_screenshot_request(struct mp_session *m,char *label,size_t size)
{
 if(!m||!m->screenshot_pending||!label||size<2)return 0;
 m->screenshot_pending=0;
 const struct app *a=m->foreground?&m->apps[m->foreground]:NULL;
 const char *name="Home";char rom[512];
 if(a&&a->game_rom[0]){const char *base=strrchr(a->game_rom,'/');snprintf(rom,sizeof rom,"%s",base?base+1:a->game_rom);char *dot=strrchr(rom,'.');if(dot&&dot!=rom)*dot=0;name=rom;}
 else if(a&&a->descriptor.title&&a->descriptor.title[0])name=a->descriptor.title;
 size_t n=0;
 for(const char *c=name;*c&&n+1<size&&n<48;c++){unsigned char x=(unsigned char)*c;label[n++]=isalnum(x)||x==' '||x=='-'||x=='_'||x=='('||x==')'||x=='.'||x=='+'||x==','?(char)x:'_';}
 while(n&&(label[n-1]==' '||label[n-1]=='.'))--n;
 if(!n)label[n++]='_';
 label[n]=0;
 return 1;
}
int mp_session_input(struct mp_session *m,const struct input_event *event)
{return mp_session_input_with_feedback(m,event,1);}
int mp_session_presenting(const struct mp_session *m){return m&&m->foreground;}
int mp_session_presenting_emulator(const struct mp_session *m)
{return m&&m->foreground&&m->apps[m->foreground].descriptor.emulator;}
int mp_session_launcher_mode(const struct mp_session *m,uint64_t *pressed_ms)
{
 if(!m||m->foreground||m->switcher||m->input_captured||m->power_action||!m->mode_held||m->mode_pair)return 0;
 if(pressed_ms)*pressed_ms=m->mode_down;
 return 1;
}
/* M held with another key: the OS takes the pair (M + Volume = brightness) and M's release opens nothing. */
int mp_session_mode_combo(struct mp_session *m)
{
 if(!m||!m->mode_held||m->mode_pair)return 0;
 m->mode_used=1;return 1;
}
int mp_session_switcher(const struct mp_session *m){return m&&m->switcher;}
int mp_session_system_modal(struct mp_session *m,int open)
{
 if(!m)return -1;
 if(!open){unsigned slot=m->modal_return;m->modal_return=0;return slot?focus(m,slot):0;}
 if(m->modal_return||!m->direct_slot||m->foreground!=m->direct_slot)return 0;
 unsigned slot=m->foreground;
 if(focus(m,0))return -1;
 m->modal_return=slot;m->dirty=1;return 0;
}
void mp_session_notify(struct mp_session *m,enum mp_notification_type type,const char *message)
{
    if (m && mp_notifications_post(&m->notifications,0,type,message,NULL,mp_session_now_ms())){m->dirty=1;sound_effect(m,type==MP_NOTIFICATION_WARNING||type==MP_NOTIFICATION_ERROR?MP_SOUND_ALERT:MP_SOUND_NOTICE);}
}
static void power_begin(struct mp_session *m,int action,uint64_t now,int emergency)
{
 managed_start_cancel(m,NULL);
 if(!m)return;
 if(m->power_action==action){if(emergency)m->power_emergency=1;return;}m->power_emergency=emergency;
 module_job_cancel(m,ECANCELED);
 if(m->root_keyboard)mp_keyboard_suspend(m->root_keyboard);
 mp_settings_request_flush(m->settings);
 m->mode_first=m->mode_held=m->mode_pair=0;
 m->power_action=action;m->power_waiting=0;m->checkpoint_error=0;m->checkpoint_committed=0;
 if(action==MP_POWER_SHUTDOWN&&!emergency){
  int e=mp_checkpoint_clear(MP_CHECKPOINT_DIRECTORY);if(e)m->checkpoint_error=e;
  unsigned target=power_target(m);
  if(target&&m->apps[target].descriptor.emulator&&!m->apps[target].power_watch)m->checkpoint_error=ENOTSUP;
 }m->power_deadline=now+MP_POWER_GRACE_MS;
 if(++m->power_token==0)++m->power_token;
 /* T106: a direct game suspended behind another app or Home is not the checkpoint target, so it would be killed
  * without saving. Quit it normally first (the T103 stop path: it writes its automatic save state, which loads
  * when the game is opened again); shutdown waits for it like for a checkpoint. */
 if(action==MP_POWER_SHUTDOWN&&!emergency){
  unsigned game=m->direct_slot;struct app *g=&m->apps[game];
  if(game&&game!=power_target(m)&&g->pid&&g->descriptor.emulator&&g->state!=MP_APP_STOPPING){
   terminate(m,game,0);g->power_quit=1;m->power_waiting|=1u<<game;
   journal(m,g->descriptor.id,"quitting the suspended game before shutdown");
  }
 }
 for(unsigned i=1;i<m->count;i++){
  struct app *a=&m->apps[i];
  if(!a->ready||!a->pid||!a->power_watch||a->state==MP_APP_STOPPING)continue;
  if(a->state==MP_APP_SUSPENDED&&!(m->power_thawed&(1u<<i))){
   if(!emulator_available(m,i)||app_setting(i,"cgroup.freeze","0"))continue;
   m->power_thawed|=1u<<i;
  }
  struct mp_packet p={.type=MP_APP_POWER_PREPARE,.serial=m->power_token,.a=action,.b=MP_POWER_GRACE_MS};
  if(!send_message(a->fd,&p,MP_PACKET_HEADER))m->power_waiting|=1u<<i;
 }
 journal(m,"power",action==MP_POWER_SLEEP?"preparing sleep":"preparing shutdown");
}
void mp_session_power_begin(struct mp_session *m,int action,uint64_t now){power_begin(m,action,now,0);}
void mp_session_power_critical(struct mp_session *m,uint64_t now){power_begin(m,MP_POWER_SHUTDOWN,now,1);}
int mp_session_power_ready(struct mp_session *m,uint64_t now)
{return !m||(!m->power_waiting&&!mp_settings_pending(m->settings))||now>=m->power_deadline;}
void mp_session_power_end(struct mp_session *m,int resumed)
{
 if(!m)return;
 if(m->checkpoint_committed&&!m->power_emergency){(void)mp_checkpoint_clear(MP_CHECKPOINT_DIRECTORY);checkpoint_hint_clear(m);}m->checkpoint_committed=0;
 m->power_action=0;m->power_waiting=0;m->checkpoint_error=0;m->power_emergency=0;
 for(unsigned i=1;i<m->count;i++)m->apps[i].power_quit=0;
 if(resumed)journal(m,"power","resumed");
 for(unsigned i=1;i<m->count;i++){
  struct app *a=&m->apps[i];
  if(a->pid&&a->ready&&a->power_watch){
   struct mp_packet p={.type=MP_APP_POWER_RESUMED};
   (void)send_message(a->fd,&p,MP_PACKET_HEADER);
  }
  if((m->power_thawed&(1u<<i))&&a->pid&&a->state==MP_APP_SUSPENDED)
   (void)app_setting(i,"cgroup.freeze","1");
 }
 m->power_thawed=0;
}
void mp_session_prepare_poweroff(struct mp_session *m)
{
    if (!m) return;
    managed_start_cancel(m,NULL);
    mp_shutdown_trace("apps_quit_begin",m->count,0);
    if(mp_settings_flush(m->settings))journal(m,"settings","pending settings could not be synchronized before shutdown");
    for (unsigned i=1;i<m->count;++i) {
        struct app *app=&m->apps[i];
        if (!app->pid || app->state==MP_APP_STOPPING) continue;
        mp_shutdown_trace("app_quit_request",i,app->pid);
        app->manual_stop=1;
        if (app->state==MP_APP_SUSPENDED) app_setting(i,"cgroup.freeze","0");
        struct mp_packet quit={.type=MP_APP_QUIT};
        if (app->fd<0 || send_message(app->fd,&quit,MP_PACKET_HEADER)) kill(-app->pid,SIGTERM);
    }
}
int mp_session_storage_idle(const struct mp_session *m)
{
#if MP_SHUTDOWN_DIAGNOSTICS
 if(m&&m->power_action){
  mp_shutdown_trace("storage_platform_workers",m->platform_pid,m->storage_pid);
  mp_shutdown_trace("storage_module_worker",m->module_job.pid,m->count);
  mp_shutdown_trace("storage_image_recovery",m->image_recovery.pid,m->image_recovery.waiting);
  for(unsigned i=1;i<m->count;i++)if(m->apps[i].pid)mp_shutdown_trace("storage_live_app",i,m->apps[i].pid);
 }
#endif
 if(!m||m->platform_pid||m->storage_pid||m->module_job.pid||m->image_recovery.pid||m->image_recovery.waiting)return 0;
 for(unsigned i=1;i<m->count;i++)if(m->apps[i].pid)return 0;
 return 1;
}
int mp_session_notifications_visible(const struct mp_session *m){return m&&m->notifications.count;}
unsigned mp_session_take_notifications(struct mp_session *m,void (*take)(void *,const struct mp_notification_entry *),void *context)
{
 if(!m||!m->notifications.count||!take)return 0;
 unsigned count=m->notifications.count;
 for(unsigned i=0;i<count;i++)take(context,&m->notifications.entries[i]);
 m->notifications.count=0;m->dirty=1;
 return count;
}
unsigned mp_session_notifications_wait(const struct mp_session *m,uint64_t now)
{return m&&m->notifications.count?mp_notifications_wait(&m->notifications,now):UINT_MAX;}
void mp_session_paint_notifications(const struct mp_session *m,const struct mp_font_surface *surface,struct mp_ui_rect tray)
{if(m&&m->notifications.count)mp_notifications_draw(&m->notifications,surface,tray);}
/* Copies rectangle r (960x720 frame coordinates) of an app frame to the surface. A portrait frame is stored in the
 * MP1 scanout's layout, so on that surface each frame column is one contiguous row copy. */
static void copy_app_rect(const struct mp_font_surface *surface,const uint32_t *pixels,int portrait,struct mp_frame_rect r)
{
 if(portrait&&surface->y_stride==1&&surface->x_stride<0){
  for(int x=r.x;x<r.x+r.width;x++)
   memcpy(surface->pixels+(ptrdiff_t)x*surface->x_stride+r.y,pixels+(size_t)(MP_APP_WIDTH-1-x)*MP_APP_HEIGHT+(size_t)r.y,
          (size_t)r.height*sizeof(uint32_t));
  return;
 }
 for(int y=r.y;y<r.y+r.height;y++)for(int x=r.x;x<r.x+r.width;x++)
  surface->pixels[(ptrdiff_t)y*surface->y_stride+(ptrdiff_t)x*surface->x_stride]=
   portrait?pixels[(size_t)(MP_APP_WIDTH-1-x)*MP_APP_HEIGHT+(size_t)y]:pixels[(size_t)y*MP_APP_WIDTH+(size_t)x];
}
void mp_session_paint(struct mp_session *m,const struct mp_font_surface *surface)
{
 if(!m||!m->foreground)return;
 struct app *a=&m->apps[m->foreground];
 const uint32_t *pixels=a->surface?a->surface->pixels[a->frame]:NULL;
#ifdef __aarch64__
 if(a->ready&&m->portrait_slot==m->foreground){
  if(surface->width==MP_APP_WIDTH&&surface->height==MP_APP_HEIGHT&&surface->y_stride==1&&
     surface->x_stride<=-MP_APP_HEIGHT){
   uint32_t *scanout=surface->pixels+(MP_APP_WIDTH-1)*surface->x_stride;
   if(surface->x_stride==-MP_APP_HEIGHT)
    memcpy(scanout,m->portrait_frame,MP_APP_PIXELS*sizeof(uint32_t));
   else
    for(unsigned x=0;x<MP_APP_WIDTH;x++)
     memcpy(scanout-(ptrdiff_t)x*surface->x_stride,m->portrait_frame+x*MP_APP_HEIGHT,MP_APP_HEIGHT*sizeof(uint32_t));
  }else{
   for(unsigned y=0;y<surface->height;y++)for(unsigned x=0;x<surface->width;x++)
    surface->pixels[(ptrdiff_t)y*surface->y_stride+(ptrdiff_t)x*surface->x_stride]=
        m->portrait_frame[(MP_APP_WIDTH-1-x)*MP_APP_HEIGHT+y];
  }
  return;
 }
#endif
 if(pixels&&a->ready&&a->portrait){
  copy_app_rect(surface,pixels,1,(struct mp_frame_rect){0,0,MP_APP_WIDTH,MP_APP_HEIGHT});
  return;
 }
 for(unsigned y=0;y<surface->height;y++)for(unsigned x=0;x<surface->width;x++)
  surface->pixels[(ptrdiff_t)y*surface->y_stride+(ptrdiff_t)x*surface->x_stride]=pixels&&a->ready?pixels[y*MP_APP_WIDTH+x]:mp_theme_active()->colors.surface;
 if(!a->ready)mp_font_draw_px(surface,60,100,28,"Starting application",mp_theme_active()->colors.accent);
}
unsigned mp_session_frame_mark(const struct mp_session *m,unsigned *slot)
{
 unsigned fg=m?m->foreground:0;
 if(slot)*slot=fg;
 return fg?m->apps[fg].frames:0;
}
int mp_session_paint_since(struct mp_session *m,const struct mp_font_surface *surface,unsigned slot,unsigned frames,
                           struct mp_ui_rect *bounds)
{
 if(bounds)*bounds=(struct mp_ui_rect){0};
 if(!m||!m->foreground||slot!=m->foreground||!surface||surface->width!=MP_APP_WIDTH||surface->height!=MP_APP_HEIGHT)
  return 0;
 struct app *a=&m->apps[slot];
 enum{HISTORY=sizeof a->damage/sizeof *a->damage};
 if(!a->ready||!a->surface||a->descriptor.emulator||a->frames<frames||a->frames-frames>HISTORY)return 0;
 for(unsigned f=frames+1;f<=a->frames;f++){
  const struct app_damage *d=&a->damage[f%HISTORY];
  if(d->frame!=f||d->full)return 0;
 }
 /* Every frame since then is known: copy the union of their rectangles from the newest frame. */
 const uint32_t *pixels=a->surface->pixels[a->frame];
 int x0=MP_APP_WIDTH,y0=MP_APP_HEIGHT,x1=0,y1=0;
 for(unsigned f=frames+1;f<=a->frames;f++){
  const struct app_damage *d=&a->damage[f%HISTORY];
  for(int i=0;i<d->count;i++){
   copy_app_rect(surface,pixels,a->portrait,d->rects[i]);
   const struct mp_frame_rect *r=&d->rects[i];
   x0=r->x<x0?r->x:x0;
   y0=r->y<y0?r->y:y0;
   x1=r->x+r->width>x1?r->x+r->width:x1;
   y1=r->y+r->height>y1?r->y+r->height:y1;
  }
 }
 if(bounds&&x1>x0)*bounds=(struct mp_ui_rect){x0,y0,(unsigned)(x1-x0),(unsigned)(y1-y0)};
 return 1;
}
static void short_text(char *out,size_t size,const char *text,unsigned height,unsigned width)
{snprintf(out,size,"%s",text);if(mp_font_width_px(out,height)<=width)return;size_t cut=strlen(out);do{if(cut)cut--;while(cut&&((unsigned char)out[cut]&0xc0)==0x80)cut--;if(cut+4>size)continue;memcpy(out+cut,"...",4);if(mp_font_width_px(out,height)<=width)return;}while(cut);out[0]=0;}
static void tile(const struct mp_font_surface *s,struct mp_package *p,const char *name,int x,int y,int selected,int prefer_banner,int launcher_tile,int width,int height)
{
 mp_ui_fill(s,(struct mp_ui_rect){x+4,y+6,width,height},mp_theme_active()->status.box.frame.recess);
 mp_ui_fill(s,(struct mp_ui_rect){x,y,width,height},p?p->color:0x414868);
 const struct mp_app_art *art=p&&prefer_banner?mp_package_art(p,1):NULL;
 int cover=art!=NULL;
 if(!art&&p)art=mp_package_art(p,0);
 if(art){
  unsigned w=width,h=height,sw=art->width,sh=art->height,sx=0,sy=0;
  if(cover){
   if(sw*h>sh*w){sw=sh*w/h;if(!sw)sw=1;sx=(art->width-sw)/2;}
   else{sh=sw*h/w;if(!sh)sh=1;sy=(art->height-sh)/2;}
  }else{
   h=w*sh/sw;
   if(h>(unsigned)height){h=height;w=h*sw/sh;}
  }
  int left=x+(width-(int)w)/2,top=y+(height-(int)h)/2;
  for(unsigned row=0;row<h;row++)for(unsigned col=0;col<w;col++)
   if(left+(int)col>=0&&top+(int)row>=0&&left+col<s->width&&top+row<s->height)
    s->pixels[(ptrdiff_t)(top+row)*s->y_stride+(ptrdiff_t)(left+col)*s->x_stride]=
     art->pixels[(sy+row*sh/h)*art->width+sx+col*sw/w];
 }else if(launcher_tile){
  const struct mp_paint paint={.surface=*s};
  mp_brand_draw(&paint,x+(width-MP_BRAND_SWITCHER_WIDTH)/2,y+(height-MP_BRAND_SWITCHER_HEIGHT)/2,
                MP_BRAND_SWITCHER_WIDTH,MP_BRAND_SWITCHER_HEIGHT,mp_brand_switcher);
 }else{
  int scraper=p&&(!strcmp(p->id,MP_SCRAPER_APP_ID)||!strcmp(p->id,MP_SCRAPER_LEGACY_APP_ID));
  if(!scraper){char glyph[2]={name&&name[0]?name[0]:'?',0};unsigned w=mp_font_width_px(glyph,56);mp_font_draw_px(s,x+(width-(int)w)/2,y+(height-56)/2,56,glyph,mp_theme_active()->colors.status_text);}
  if(scraper){
   int cx=x+width/2,cy=y+height/2;mp_ui_fill(s,(struct mp_ui_rect){cx-63,cy-42,100,68},mp_theme_active()->colors.muted);mp_ui_fill(s,(struct mp_ui_rect){cx-48,cy-32,102,70},mp_theme_active()->colors.status_text);mp_ui_fill(s,(struct mp_ui_rect){cx-42,cy-26,90,58},mp_theme_active()->status.box.background);
   for(int i=0;i<5;i++)mp_ui_fill(s,(struct mp_ui_rect){cx-30-i*4,cy+10+i*4,8+i*8,4},mp_theme_active()->colors.muted);
   mp_ui_fill(s,(struct mp_ui_rect){cx+32,cy-4,8,40},mp_theme_active()->colors.accent);for(int i=0;i<4;i++)mp_ui_fill(s,(struct mp_ui_rect){cx+14+i*6,cy+26+i*6,44-i*12,6},mp_theme_active()->colors.accent);
  }
 }
 if(selected){
  const int stroke=3;
  const uint32_t color=mp_theme_active()->colors.boundary;
  mp_ui_fill(s,(struct mp_ui_rect){x,y,width,stroke},color);
  mp_ui_fill(s,(struct mp_ui_rect){x,y+height-stroke,width,stroke},color);
  mp_ui_fill(s,(struct mp_ui_rect){x,y+stroke,stroke,height-stroke*2},color);
  mp_ui_fill(s,(struct mp_ui_rect){x+width-stroke,y+stroke,stroke,height-stroke*2},color);
 }
 char title[96];short_text(title,sizeof title,name,21,width);mp_font_draw_px(s,x+(width-(int)mp_font_width_px(title,21))/2,y+height+18,21,title,selected?mp_theme_active()->colors.status_text:mp_theme_active()->colors.muted);
}
static unsigned visible_apps(struct mp_session *m,struct mp_package *items[MP_PACKAGE_MAX])
{
 unsigned count=0;
 for(unsigned i=0;i<m->packages.count;i++){
  struct mp_package *p=&m->packages.items[i];
  if(p->service_display){
   unsigned slot=find_app(m,p->id);
   if(slot>=m->count||!service_display_active(&m->apps[slot]))continue;
  }
  items[count++]=p;
 }
 return count;
}
#include "apps-theme.inc"
void mp_session_paint_apps(struct mp_session *m,const struct mp_font_surface *s,unsigned *selection)
{
 if(m&&apps_theme_draw(m,s,selection))return;
 const struct mp_theme *theme=mp_theme_active();
 const struct mp_button_legend legends[]={
  {mp_ui_controls_confirm_glyph(),"Open",NULL},
  {mp_ui_controls_back_glyph(),"Back",NULL}
 };
 unsigned first_legend=1;
 struct mp_package *items[MP_PACKAGE_MAX];
 unsigned count=m&&m->packages_ready?visible_apps(m,items):0;
 unsigned pending=m&&m->packages_ready?m->install.pending.count:0,total=count+pending;
 if(!m||!m->packages_ready){
  mp_font_draw_px(s,60,210,21,"Waiting for apps",theme->colors.muted);
 }else if(!total){
  *selection=0;
  mp_font_draw_px(s,60,210,24,"No apps installed",theme->colors.status_text);
  mp_font_draw_px(s,60,270,19,"Copy .app bundles to the Apps folder to install them.",theme->colors.muted);
 }else{
  if(*selection>=total)*selection=total-1;
  unsigned columns=mp_theme_metric(MP_TM_APP_COLUMNS),page_size=columns*2,first=(*selection/page_size)*page_size;
  mp_ui_bounds area={60,210,820,400};
  for(unsigned i=first;i<total&&i<first+page_size;i++){mp_ui_bounds box;if(mp_ui_collection_bounds(area,columns,2,mp_theme_metric(MP_TM_APP_GAP),i-first,&box))continue;
   if(i<count)tile(s,items[i],items[i]->name,box.x,box.y,i==*selection,1,0,box.width,box.height-31);
   else{char label[128];mp_review_card(&m->install.pending.items[i-count],label,sizeof label);tile(s,NULL,label,box.x,box.y,i==*selection,1,0,box.width,box.height-31);}}
  first_legend=0;
 }
 mp_button_footer(s,legends+first_legend,2-first_legend,theme->colors.muted);
}
int mp_session_apps_key(struct mp_session *m,unsigned *selection,int horizontal,int vertical,int activate)
{
 if(!m)return 0;
 if(activate<0)managed_start_cancel(m,NULL);
 int result=apps_theme_key(m,selection,horizontal,vertical,activate);if(result)return result==2;
 struct mp_package *items[MP_PACKAGE_MAX];
 unsigned count=visible_apps(m,items),total=count+m->install.pending.count;
 if(!total)return 0;
 if(*selection>=total)*selection=total-1;
 unsigned columns=mp_theme_metric(MP_TM_APP_COLUMNS);
 if((horizontal<0&&*selection%columns==0)||(horizontal>0&&*selection%columns==columns-1))horizontal=0;
 int next=(int)*selection+horizontal+vertical*(int)columns;
 if(next<0)next=0;
 if((unsigned)next>=total)next=(int)total-1;
 *selection=(unsigned)next;
 if(activate>0){if(*selection<count)automation_activate(m,items[*selection]);else install_open_pending(m,*selection-count);}
 return activate<0;
}
void mp_session_paint_switcher(struct mp_session *m,const struct mp_font_surface *s)
{
 if(!m||!m->switcher)return;
 unsigned slots[MP_SESSION_MAX];mp_ui_task tasks[MP_SESSION_MAX];mp_ui_task_detail details[MP_SESSION_MAX];mp_ui_task_manager view;switcher_view(m,slots,tasks,details,&view);
 mp_task_manager_draw(&view,s,NULL);
}
unsigned mp_session_switcher_tasks(struct mp_session *m,struct mp_task_view *out,unsigned capacity,unsigned *selected)
{
 if(!m||!m->switcher||!out||!capacity)return 0;
 unsigned slots[MP_SESSION_MAX];mp_ui_task tasks[MP_SESSION_MAX];mp_ui_task_detail details[MP_SESSION_MAX];mp_ui_task_manager view;switcher_view(m,slots,tasks,details,&view);
 unsigned count=view.switcher.count<capacity?view.switcher.count:capacity;
 for(unsigned i=0;i<count;i++)
  out[i]=(struct mp_task_view){.title=tasks[i].title,.status=details[i].status,.accept=details[i].accept,
   .icon=tasks[i].icon,.icon_width=tasks[i].icon_width,.icon_height=tasks[i].icon_height,.icon_format=tasks[i].icon_format,
   .closable=tasks[i].closable!=0,.can_stop=details[i].can_stop!=0,.can_force=details[i].can_force!=0};
 if(selected)*selected=view.switcher.selected<count?view.switcher.selected:0;
 return count;
}
void mp_session_status_bar(struct mp_session *m,struct mp_status_bar *bar,uint64_t now)
{
 if(!m)return;
 /* Bag items (status-bar.h): no reserved width; each shows while it fits. */
 for(unsigned i=1;i<MP_SESSION_MAX;i++){snprintf(m->indicator_ids[i],sizeof m->indicator_ids[i],"app-%u",i);struct mp_status_indicator p={m->indicator_ids[i],&mp_activity_indicator_ops,&m->indicators[i]};int rc=mp_status_bar_register(bar,&p,0,now);if(rc){char entry[64];snprintf(entry,sizeof entry,"%s indicator unavailable (%d)",m->indicator_ids[i],rc);fprintf(stderr,"MinPocket status: %s\n",entry);journal(m,"system",entry);}}
}
void mp_session_update_indicators(struct mp_session *m,uint64_t now)
{
 if(!m)return;
 int show_tasks=1;(void)mp_settings_get(m->settings,MP_SETTING_TASK_INDICATORS,&show_tasks);
 for(unsigned i=1;i<MP_SESSION_MAX;i++){
  struct app *a=&m->apps[i];char label[64]="";int icon=a->tray_icon;
  /* A background job (T109) is shown whether or not its app is open; otherwise the app's own progress. */
  int job=show_tasks&&i<m->count&&a->worker_pid&&a->job_active;
  int visible=job||(show_tasks&&i<m->count&&a->pid&&a->percent!=MP_TRAY_HIDDEN&&a->percent<100&&a->state!=MP_APP_SUSPENDED&&a->state!=MP_APP_STOPPING);
  if(job){icon=a->job_icon;if(a->job_percent>=0)snprintf(label,sizeof label,"%d%%",a->job_percent);}
  else if(visible){if(a->tray_text)short_text(label,sizeof label,a->progress,mp_theme_active()->status.text_height,70);else if(a->percent>=0)snprintf(label,sizeof label,"%d%%",a->percent);}
  if(m->indicators[i].icon!=icon){m->indicators[i].icon=icon;++m->indicators[i].stamp;}mp_activity_update(&m->indicators[i],label,visible,now);
 }
}
void mp_session_emit(struct mp_session *m,const char *topic,int value)
{if(!m)return;
 if(!strcmp(topic,"system.wifi.connected"))m->network_link=value!=0;
 if(!strncmp(topic,"system.wifi.",12)||!strncmp(topic,"system.storage.",15)||!strcmp(topic,"system.power.low")){
  char entry[128];snprintf(entry,sizeof entry,"%s=%d",topic,value);journal(m,"system",entry);
 }
 if(!m->services||m->platform_pid||!m->packages.generation||
    m->initial_events||
    !bootstrap_general_ready(m)||
    (m->boot_expected&&mp_session_boot_resuming(m))){for(unsigned i=0;i<8;i++)if(!m->pending_events[i].name[0]||!strcmp(m->pending_events[i].name,topic)){snprintf(m->pending_events[i].name,64,"%s",topic);m->pending_events[i].value=value;break;}}else mp_services_publish(m->services,topic,value);}
void mp_session_frame_submitted(struct mp_session *m)
{
 if(!m||!m->foreground)return;
 struct app *a=&m->apps[m->foreground];
 if(a->frames!=a->presented_frame){
  a->presented_frame=a->frames;
  ++a->presented;
 }
}
void mp_session_painted(struct mp_session *m)
{
 if(!m||!m->foreground)return;
 struct app *a=&m->apps[m->foreground];
 if(a->frame_pending){struct mp_packet p={.type=MP_APP_ACK,.serial=a->serial};send_message(a->fd,&p,MP_PACKET_HEADER);a->frame_pending=0;}
}
int mp_session_tray(const struct mp_session *m,char *label,size_t capacity)
{
 if(!m)return 0;
 unsigned jobs=0;int percent=0;
 for(unsigned i=1;i<m->count;i++)if(m->apps[i].pid&&(m->apps[i].percent==MP_TRAY_INDETERMINATE||(m->apps[i].percent>=0&&m->apps[i].percent<100))&&m->apps[i].state!=MP_APP_SUSPENDED){++jobs;percent=m->apps[i].percent;}
 if(jobs>1)snprintf(label,capacity,"%u",jobs);
 else if(jobs&&percent>=0)snprintf(label,capacity,"%d%%",percent);
 else if(capacity)label[0]=0;
 return jobs!=0;
}

int mp_session_tray_icon(const struct mp_session *m)
{
 if(m)for(unsigned i=1;i<m->count;i++)if(m->apps[i].pid&&(m->apps[i].percent==MP_TRAY_INDETERMINATE||(m->apps[i].percent>=0&&m->apps[i].percent<100))&&m->apps[i].state!=MP_APP_SUSPENDED)return m->apps[i].tray_icon;
 return MP_TRAY_TASK;
}

void mp_session_render_health(struct mp_session *m,int healthy)
{if(m)m->render_healthy=healthy!=0;}

unsigned mp_session_installed_count(const struct mp_session *m)
{return m&&m->packages_ready?m->packages.count:0;}
int mp_session_installed(const struct mp_session *m,const char *id)
{return m&&m->packages_ready&&id&&mp_packages_find(&m->packages,id)!=NULL;}
int mp_session_open(struct mp_session *m,const char *id)
{if(!m||!id)return -1;unsigned slot=ensure_app(m,id);return slot<m->count?start_app(m,slot,1):-1;}

void mp_session_prepare_game(struct mp_session *m,const char *rom)
{
 const struct mp_package *app=NULL;const char *core=rom?mp_library_default_core(rom):NULL;
 if(m&&rom&&core&&m->packages_ready&&!m->foreground&&!m->switcher&&!m->power_action&&!mp_session_text_active(m)){char game_app[96];if(!mp_app_policy_nth("game-launch",0,game_app,sizeof game_app))app=mp_packages_find(&m->packages,game_app);}
 if(!app||!app->emulator||!app->version[0]){if(m&&m->game_prepare)mp_game_prepare_select(m->game_prepare,NULL,NULL);return;}
 /* The installed app's version is one path component, never arbitrary JSON. */
 if(!isdigit((unsigned char)app->version[0]))return;
 for(const char *p=app->version;*p;p++)if(!isalnum((unsigned char)*p)&&*p!='.'&&*p!='-'&&*p!='+')return;
 if(!m->game_prepare_attempted){
  m->game_prepare_attempted=1;
  char driver[256];ssize_t n=readlink("/sys/bus/platform/devices/fde60000.gpu/driver",driver,sizeof driver-1);
  if(n>0){driver[n]=0;const char *name=strrchr(driver,'/');m->game_prepare_mali=name&&!strcmp(name,"/mali");}
  m->game_prepare=mp_game_prepare_create(MP_DATA_ROOT,MP_SD2_ROOT);
 }
 if(app->resident){mp_game_prepare_select(m->game_prepare,rom,"");return;}
 char path[768];int n=snprintf(path,sizeof path,"/var/lib/minpocket/applications/installed/%s/%s/%scores/%s_libretro.so",app->id,app->version,m->game_prepare_mali?"mali/":"",core);
 if(n>0&&(size_t)n<sizeof path)mp_game_prepare_select(m->game_prepare,rom,path);
}

int mp_session_open_game(struct mp_session *m,const char *rom)
{
 if(!m||!mp_library_default_core(rom))return -EINVAL;
 /* The app the OS policy grants game-launch opens ROMs from Home (app-policy.h). */
 char game_app[96];if(mp_app_policy_nth("game-launch",0,game_app,sizeof game_app))return -ENOENT;
 unsigned slot=ensure_app(m,game_app);
 if(slot>=m->count||!m->apps[slot].descriptor.emulator)return -ENOENT;
 int fd=mp_library_open_rom(MP_DATA_ROOT,MP_SD2_ROOT,rom);
 if(fd<0)return -ENODATA;
 close(fd);
 int result=start_app_with_rom(m,slot,1,rom);
 return result==-EBUSY?result:result?-EIO:0;
}

int mp_session_open_gba(struct mp_session *m,const char *rom)
{return mp_library_is_gba(rom)?mp_session_open_game(m,rom):-EINVAL;}

int mp_session_text_entry(struct mp_session *m,const struct mp_keyboard_field *fields,unsigned count,const char *title,const char *confirm,mp_keyboard_accept_fn accept,void *context)
{
 if(!m||m->foreground||m->input_captured||m->switcher||m->power_action)return -1;
 if(!m->root_keyboard)m->root_keyboard=mp_keyboard_create();
 if(!m->root_keyboard)return -1;
 release_input(m,0);memset(m->keys,0,sizeof m->keys);m->mode_first=m->mode_held=m->mode_pair=0;
 if(!mp_keyboard_open(m->root_keyboard,fields,count,title,confirm,accept,NULL,context))return -1;
 managed_start_cancel(m,NULL);
 m->dirty=1;return 0;
}
/* Session-owned modal: PocketKeys text entry or the install review dialog (T046). */
int mp_session_text_active(const struct mp_session *m){return m&&(mp_keyboard_active(m->root_keyboard)||install_dialog_active(m));}
unsigned mp_session_text_wait(const struct mp_session *m,uint64_t now)
{int wait=m?mp_keyboard_wait(m->root_keyboard,now):-1;unsigned result=wait<0?UINT_MAX:(unsigned)wait;
 if(install_dialog_active(m)){unsigned dialog=mp_ui_dialog_wait(&m->install.dialog,now);if(dialog<result)result=dialog;}return result;}
void mp_session_paint_text(struct mp_session *m,const struct mp_font_surface *surface)
{if(m&&mp_keyboard_active(m->root_keyboard))(void)mp_keyboard_draw_strided(m->root_keyboard,surface->pixels,surface->x_stride,surface->y_stride);install_paint(m,surface);}
