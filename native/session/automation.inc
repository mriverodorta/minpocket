/* SPDX-License-Identifier: GPL-2.0-only */
/* T046 service controls and command schedules. Included by session.c after install-flow.inc.
 * - Services: an installed `service` app (not `cli`) starts automatically only after the owner turns it on (Apps screen dialog or
 *   `minpocket-sessionctl enable ID`). Enabled services start in the background once storage and the boot boundary
 *   are ready, and again after a catalog change installs one. Turning one off also stops it.
 * - Schedules: `minpocket-sessionctl schedule ID MIN HOUR DAY MONTH WEEKDAY` runs a `cli` or `service` app (its
 *   manifest entry and arguments) in the background in local wall-clock time. A run is skipped while the previous
 *   one is still active, and minutes missed while the device was off or asleep are never replayed.
 * - Storage: Data/System/app-automation-v1, root-owned 0600 (apps/automation.h). The file is read once storage is
 *   ready; a missing or unreadable file means nothing is automatic. */
#ifndef MP_AUTOMATION_FILE
#define MP_AUTOMATION_FILE MP_DATA_ROOT "/System/app-automation-v1"
#endif
enum {MP_AUTOMATION_ACCEPT=0x4e03,MP_AUTOMATION_CLOSE=0x4e04};
static int automation_ready(struct mp_session *m)
{return m->packages_ready&&m->packages.generation&&bootstrap_general_ready(m)&&!m->power_action&&(!m->boot_expected||!mp_session_boot_resuming(m));}
static void automation_load(struct mp_session *m)
{
 struct mp_automation_state *a=&m->automation;a->loaded=1;memset(&a->config,0,sizeof a->config);
 int fd=open(MP_AUTOMATION_FILE,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);if(fd<0)return;
 struct stat st;char text[8192];ssize_t n=-1;
 if(!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==geteuid()&&!(st.st_mode&022)&&st.st_size<(off_t)sizeof text)n=read(fd,text,sizeof text-1);
 close(fd);if(n<0){journal(m,"system","app automation file ignored");return;}
 text[n]=0;if(mp_automation_parse(text,&a->config))journal(m,"system","app automation file has no format line");
}
static int automation_save(struct mp_session *m)
{
 char text[8192],temporary[sizeof MP_AUTOMATION_FILE+8];int n=mp_automation_format(&m->automation.config,text,sizeof text);if(n<0)return -1;
 snprintf(temporary,sizeof temporary,"%s.tmp",MP_AUTOMATION_FILE);
 int fd=open(temporary,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);if(fd<0)return -1;
 int bad=write(fd,text,(size_t)n)!=n||fchmod(fd,0600)||fsync(fd);bad|=close(fd);
 if(bad||rename(temporary,MP_AUTOMATION_FILE)){unlink(temporary);return -1;}return 0;
}
static int automation_running(struct mp_session *m,const char *id)
{unsigned slot=find_app(m,id);return slot<m->count&&m->apps[slot].pid>0;}
#ifdef MP_AUTOMATION_TEST_START
#define automation_start MP_AUTOMATION_TEST_START /* host checks record starts instead of spawning apps */
#else
static int automation_start(struct mp_session *m,const char *id)
{unsigned slot=ensure_app(m,id);return slot<m->count&&slot&&!start_app(m,slot,0)?0:-1;}
#endif
static void automation_start_services(struct mp_session *m)
{
 struct mp_automation_state *a=&m->automation;a->started_generation=m->packages.generation;
 for(unsigned i=0;i<a->config.service_count;i++){
  const char *id=a->config.services[i];const struct mp_package *p=mp_packages_find(&m->packages,id);
  if(!p||!p->service||p->command||automation_running(m,id))continue;
  unsigned slot=find_app(m,id);if(slot<m->count&&(m->apps[slot].manual_stop||m->apps[slot].restart_at))continue;
  if(automation_start(m,id))journal(m,id,"automatic start failed");
 }
}
static void automation_run(struct mp_session *m,const char *id)
{
 struct mp_automation_state *a=&m->automation;const struct mp_package *p=mp_packages_find(&m->packages,id);
 if(!p||!p->service){journal(m,id,"scheduled run skipped: not an installed command or service app");return;}
 if(automation_running(m,id)){a->skipped++;journal(m,id,"scheduled run skipped: the previous run is still active");return;}
 if(automation_start(m,id))journal(m,id,"scheduled run failed to start");else{a->runs++;journal(m,id,"scheduled run started");}
}
static void automation_tick(struct mp_session *m,time_t wall)
{
 struct mp_automation_state *a=&m->automation;if(!automation_ready(m))return;
 if(!a->loaded)automation_load(m);
 if(a->started_generation!=m->packages.generation)automation_start_services(m);
 struct tm local;if(!a->config.schedule_count||!localtime_r(&wall,&local))return;
 for(unsigned i=0;i<a->config.schedule_count;i++)if(mp_automation_due(&a->config.schedules[i],(long long)(wall/60),&local))automation_run(m,a->config.schedules[i].id);
}
/* Turning a service on starts it now; turning it off stops it. Returns 0 or -1 (unknown app, full list, not saved). */
static int automation_set_service(struct mp_session *m,const char *id,int enabled)
{
 struct mp_automation_state *a=&m->automation;if(!a->loaded)return -1;
 const struct mp_package *p=mp_packages_find(&m->packages,id);if(enabled&&(!p||!p->service||p->command))return -1;
 struct mp_automation previous=a->config;
 if(mp_automation_set_service(&a->config,id,enabled)||automation_save(m)){a->config=previous;return -1;}
 journal(m,id,enabled?"automatic start turned on":"automatic start turned off");
 unsigned slot=find_app(m,id);
 if(enabled){if(slot<m->count)m->apps[slot].manual_stop=0;if(!automation_running(m,id)&&automation_start(m,id))journal(m,id,"start failed");}
 else if(slot<m->count&&slot&&m->apps[slot].pid){managed_start_cancel(m,id);m->apps[slot].manual_stop=1;terminate(m,slot,0);}
 return 0;
}
static int automation_set_schedule(struct mp_session *m,const char *id,const char *expression)
{
 struct mp_automation_state *a=&m->automation;if(!a->loaded)return -1;
 const struct mp_package *p=mp_packages_find(&m->packages,id);if(expression&&*expression&&(!p||!p->service))return -1;
 struct mp_automation previous=a->config;
 if(mp_automation_set_schedule(&a->config,id,expression)||automation_save(m)){a->config=previous;return -1;}
 journal(m,id,expression&&*expression?"schedule set":"schedule removed");return 0;
}
/* Apps screen: a headless service opens its on/off dialog; everything else opens normally. */
static void automation_open_dialog(struct mp_session *m,const struct mp_package *p)
{
 struct mp_automation_state *a=&m->automation;
 if(install_busy(m)||mp_keyboard_active(m->root_keyboard)||!automation_ready(m)||!a->loaded)return;
 int enabled=mp_automation_service(&a->config,p->id);char title[96],message[160];
 snprintf(title,sizeof title,"%.79s",p->name);
 snprintf(message,sizeof message,"%s",enabled?"Starts automatically and runs in the background. Turn off to stop it.":
                                              "Off. Turn on to run it now and whenever MinPocket starts.");
 mp_ui_dialog_config c={.kind=MP_UI_WORKSPACE_CONFIRM_MODAL,.title=title,.message=message,.accept=enabled?"Turn off":"Turn on",
                        .accept_action=MP_AUTOMATION_ACCEPT,.cancel_action=MP_AUTOMATION_CLOSE};
 if(mp_ui_dialog_open(&m->install.dialog,&c))return;
 snprintf(a->dialog_id,sizeof a->dialog_id,"%s",p->id);a->dialog_enabled=enabled;
 release_input(m,m->foreground);memset(m->keys,0,sizeof m->keys);m->mode_first=m->mode_held=m->mode_pair=0;
 managed_start_cancel(m,NULL);m->dirty=1;
}
static void automation_activate(struct mp_session *m,const struct mp_package *p)
{if(p->service&&!p->command&&!p->service_display)automation_open_dialog(m,p);else mp_session_open(m,p->id);}
/* Called by install_decide for the actions of the shared OS dialog. Returns 1 when handled. */
static int automation_decide(struct mp_session *m,mp_ui_component_event e)
{
 struct mp_automation_state *a=&m->automation;if(e.action!=MP_AUTOMATION_ACCEPT&&e.action!=MP_AUTOMATION_CLOSE)return 0;
 if(e.action==MP_AUTOMATION_ACCEPT&&a->dialog_id[0]&&automation_set_service(m,a->dialog_id,!a->dialog_enabled))
  mp_session_notify(m,MP_NOTIFICATION_ERROR,"Could not change the automatic start setting");
 a->dialog_id[0]=0;m->dirty=1;return 1;
}
/* minpocket-sessionctl: enable ID | disable ID | schedule ID M H D MON W | unschedule ID | automation.
 * Returns -1 when VERB is not an automation command, else the command result (0 or 1) with REPLY filled. */
static int automation_command(struct mp_session *m,const char *verb,const char *id,const char *rest,char *reply,size_t size)
{
 if(!strcmp(verb,"automation")){
  if(!m->automation.loaded){snprintf(reply,size,"ERR app storage is not ready");return 1;}
  if(mp_automation_format(&m->automation.config,reply,size)<0){snprintf(reply,size,"ERR automation listing too long");return 1;}
  return 0;
 }
 int rc;
 if(!strcmp(verb,"enable"))rc=automation_set_service(m,id,1);
 else if(!strcmp(verb,"disable"))rc=automation_set_service(m,id,0);
 else if(!strcmp(verb,"schedule"))rc=*rest?automation_set_schedule(m,id,rest):-1;
 else if(!strcmp(verb,"unschedule"))rc=automation_set_schedule(m,id,NULL);
 else return -1;
 snprintf(reply,size,"%s",rc?"ERR automation command rejected":"OK");return rc?1:0;
}
