/* SPDX-License-Identifier: GPL-2.0-only */
/* T046 install flow. Included by session.c after the bootstrap helpers.
 * - Pending cards: after storage readiness, `appctl pending` inspects Data/Apps (inotify-coalesced, idle priority,
 *   never while an emulator presents). The Apps collection lists the result after the installed apps.
 * - Review: a card opens the shared SDK dialog with the cached inspection; an app's MP_SYSTEM_INSTALL_REQUEST runs
 *   `appctl inspect PATH` first. The dialog is OS-owned and modal over Home or the requesting app.
 * - Install: accepting runs `appctl install-checked PATH SHA256`, which installs offline runtime packs for missing
 *   dependencies and refuses an archive whose content changed after review. All reads use the app account. */
#ifndef MP_INSTALL_REVIEW_FILE
#define MP_INSTALL_REVIEW_FILE "/run/minpocket-install-review"
#endif
#ifndef MP_INSTALL_RESULT_FILE
#define MP_INSTALL_RESULT_FILE "/run/minpocket-install-result"
#endif
#ifndef MP_PENDING_APPS_FILE
#define MP_PENDING_APPS_FILE "/run/minpocket-pending-apps"
#endif
#ifndef MP_APPS_DROP_DIR
#define MP_APPS_DROP_DIR MP_DATA_ROOT "/Apps"
#endif
#include <sys/inotify.h>
enum {MP_INSTALL_ACCEPT=0x4e01,MP_INSTALL_CLOSE=0x4e02};
static void install_init(struct mp_session *m)
{struct mp_install_flow *f=&m->install;f->notify=inotify_init1(IN_NONBLOCK|IN_CLOEXEC);f->watch=-1;f->scan_wanted=1;}
static int install_busy(const struct mp_session *m)
{const struct mp_install_flow *f=&m->install;return f->review_pid||f->install_pid||f->requested||mp_ui_dialog_active(&f->dialog);}
static int install_dialog_active(const struct mp_session *m){return m&&mp_ui_dialog_active(&m->install.dialog);}
static int install_ready(struct mp_session *m)
{return m->packages_ready&&m->services&&bootstrap_general_ready(m)&&!m->power_action&&(!m->boot_expected||!mp_session_boot_resuming(m));}
static int install_spawn(pid_t *pid,char *const args[],const char *output)
{
 posix_spawn_file_actions_t actions;posix_spawn_file_actions_init(&actions);
 posix_spawn_file_actions_addopen(&actions,1,output,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW,0600);
 if(strcmp(output,MP_INSTALL_RESULT_FILE))posix_spawn_file_actions_addopen(&actions,2,"/run/minpocket-app-platform.log",O_WRONLY|O_CREAT|O_APPEND|O_NOFOLLOW,0600);
 else posix_spawn_file_actions_adddup2(&actions,1,2);
 int error=posix_spawn(pid,MP_PLATFORM_COMMAND,&actions,NULL,args,environ);
 posix_spawn_file_actions_destroy(&actions);if(error)*pid=0;return error;
}
static int install_read(const char *name,char *out,size_t size)
{
 int fd=open(name,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return -1;
 size_t used=0;ssize_t n;while(used<size-1&&(n=read(fd,out+used,size-1-used))>0)used+=(size_t)n;
 close(fd);out[used]=0;return used?0:-1;
}
static void install_reply(struct mp_session *m,int error)
{
 struct mp_install_flow *f=&m->install;if(!f->requested)return;f->requested=0;
 unsigned slot=f->request_slot;
 if(slot<m->count&&m->apps[slot].pid==f->request_app&&m->apps[slot].fd>=0){
  struct mp_packet p={.serial=f->request_id,.a=MP_SYSTEM_INSTALL_REQUEST};system_reply(m->apps[slot].fd,&p,error,NULL,0);
 }
}
static int install_verdict_error(const struct mp_review *r)
{
 switch(mp_review_verdict(r)){
 case MP_REVIEW_INVALID:return EINVAL;case MP_REVIEW_CURRENT:return EEXIST;
 case MP_REVIEW_MISSING_RUNTIME:return ENOENT;case MP_REVIEW_NO_SPACE:return ENOSPC;default:return ECANCELED;
 }
}
static void install_open_dialog(struct mp_session *m)
{
 struct mp_install_flow *f=&m->install;char title[96],message[160],accept[32];
 f->confirm=mp_review_dialog(&f->review,title,sizeof title,message,sizeof message,accept,sizeof accept);
 mp_ui_dialog_config c={.kind=f->confirm?MP_UI_WORKSPACE_CONFIRM_MODAL:MP_UI_WORKSPACE_INFO_MODAL,.title=title,.message=message,.accept=accept,
                        .accept_action=MP_INSTALL_ACCEPT,.cancel_action=MP_INSTALL_CLOSE};
 if(mp_ui_dialog_open(&f->dialog,&c)){install_reply(m,EIO);return;}
 release_input(m,m->foreground);memset(m->keys,0,sizeof m->keys);m->mode_first=m->mode_held=m->mode_pair=0;
 managed_start_cancel(m,NULL);m->dirty=1;
}
/* A pending card: the cached inspection opens at once; install-checked verifies the digest again. */
static void install_open_pending(struct mp_session *m,unsigned index)
{
 struct mp_install_flow *f=&m->install;
 if(index>=f->pending.count||install_busy(m)||mp_keyboard_active(m->root_keyboard)||!install_ready(m))return;
 f->review=f->pending.items[index];
 if(snprintf(f->path,sizeof f->path,MP_APPS_DROP_DIR "/%s",f->review.file)>=(int)sizeof f->path)return;
 f->review_ready=1;install_open_dialog(m);
}
/* Absolute path under Data, Games or an SD2 volume, without dot components or hidden entries. */
static int install_path_allowed(const char *p)
{
 static const char *const roots[]={MP_DATA_ROOT "/",MP_GAMES_ROOT "/",MP_SD2_ROOT "/"};int inside=0;
 for(unsigned i=0;i<3;i++)if(!strncmp(p,roots[i],strlen(roots[i])))inside=1;
 if(!inside||strstr(p,"//")||strstr(p,"/."))return 0;
 for(const char *c=p;*c;c++)if((unsigned char)*c<32||*c==127)return 0;
 size_t n=strlen(p);
 return (n>4&&!strcmp(p+n-4,".app"))||(n>8&&!strcmp(p+n-8,".runtime"));
}
static int install_request(struct mp_session *m,unsigned slot,const struct mp_packet *p,const char *data,size_t size)
{
 struct mp_install_flow *f=&m->install;
 if(slot!=m->foreground)return EACCES;
 if(!install_ready(m))return EAGAIN;
 if(install_busy(m)||mp_keyboard_active(m->root_keyboard))return EBUSY;
 if(!size||size>=sizeof f->path||memchr(data,0,size))return EINVAL;
 char requested[sizeof f->path];memcpy(requested,data,size);requested[size]=0;
 if(!install_path_allowed(requested))return EINVAL;
 memcpy(f->path,requested,size+1);f->review_ready=0;
 char *args[]={"minpocket-appctl","inspect",f->path,NULL};
 int error=install_spawn(&f->review_pid,args,MP_INSTALL_REVIEW_FILE);if(error)return error;
 f->requested=1;f->request_slot=slot;f->request_app=m->apps[slot].pid;f->request_id=p->serial;
 journal(m,m->apps[slot].descriptor.id,"requested an installation review");
 return EINPROGRESS;
}
static void install_decide(struct mp_session *m,mp_ui_component_event e)
{
 struct mp_install_flow *f=&m->install;if(!e.action||automation_decide(m,e))return;m->dirty=1;
 if(e.action==MP_INSTALL_ACCEPT&&f->confirm&&f->review_ready){
  char *args[]={"minpocket-appctl","install-checked",f->path,f->review.sha256,NULL};
  char message[160];
  if(install_spawn(&f->install_pid,args,MP_INSTALL_RESULT_FILE)){
   snprintf(message,sizeof message,"Could not start installing %.80s",f->review.name);mp_session_notify(m,MP_NOTIFICATION_ERROR,message);install_reply(m,EIO);
  }else{snprintf(message,sizeof message,"%s %.80s...",!strcmp(f->review.state,"update")?"Updating":"Installing",f->review.name);mp_session_notify(m,MP_NOTIFICATION_INFO,message);}
  return;
 }
 install_reply(m,f->confirm?ECANCELED:install_verdict_error(&f->review));
}
static int install_child(struct mp_session *m,pid_t pid,int status)
{
 struct mp_install_flow *f=&m->install;int ok=WIFEXITED(status)&&!WEXITSTATUS(status);
 if(f->pending_pid&&pid==f->pending_pid){
  f->pending_pid=0;static char text[MP_PENDING_MAX*2048+64];
  if(ok&&!install_read(MP_PENDING_APPS_FILE,text,sizeof text)&&!mp_pending_parse(text,&f->pending))m->dirty=1;
  else journal(m,"system","pending apps scan failed");
  return 1;
 }
 if(f->review_pid&&pid==f->review_pid){
  f->review_pid=0;static char text[8192];
  if(!ok||install_read(MP_INSTALL_REVIEW_FILE,text,sizeof text)||mp_review_parse(text,&f->review)){install_reply(m,EIO);return 1;}
  /* The request names a path; show the archive's own file name. */
  const char *base=strrchr(f->path,'/');snprintf(f->review.file,sizeof f->review.file,"%.127s",base?base+1:f->path);
  f->review_ready=1;install_open_dialog(m);return 1;
 }
 if(f->install_pid&&pid==f->install_pid){
  f->install_pid=0;char message[192];
  if(ok){snprintf(message,sizeof message,"%s %.80s",!strcmp(f->review.state,"update")?"Updated":"Installed",f->review.name);mp_session_notify(m,MP_NOTIFICATION_INFO,message);journal(m,"system",message);}
  else{
   char text[512]="";(void)install_read(MP_INSTALL_RESULT_FILE,text,sizeof text);
   char *line=strstr(text,"MinPocket: ");line=line?line+11:text;line[strcspn(line,"\r\n")]=0;
   snprintf(message,sizeof message,"Could not install %.60s: %.80s",f->review.name,*line?line:"unknown error");
   mp_session_notify(m,MP_NOTIFICATION_ERROR,message);journal(m,"system",message);
  }
  install_reply(m,ok?0:EIO);f->scan_wanted=1;f->scan_at=0;m->dirty=1;return 1;
 }
 return 0;
}
static int install_input(struct mp_session *m,const struct input_event *event)
{
 struct mp_install_flow *f=&m->install;if(!mp_ui_dialog_active(&f->dialog))return 0;
 if(event->type==EV_KEY&&event->code==KEY_POWER)return 0;
 if(event->type==EV_KEY){
  mp_event e={.type=MP_EVENT_INPUT,.a=event->type,.b=event->code,.c=event->value};
  install_decide(m,mp_ui_dialog_input(&f->dialog,&e,mp_session_now_ms()));m->dirty=1;
 }
 return 1;
}
static void install_paint(struct mp_session *m,const struct mp_font_surface *surface)
{
 if(!install_dialog_active(m))return;
 mp_ui_component_theme theme=mp_ui_component_default_theme();
 mp_ui_canvas canvas={surface->pixels,surface->width,surface->height,surface->x_stride,surface->y_stride};
 (void)mp_ui_dialog_draw(&m->install.dialog,&theme,&canvas);
}
static void install_tick(struct mp_session *m,uint64_t now)
{
 struct mp_install_flow *f=&m->install;
 if(mp_ui_dialog_active(&f->dialog)){mp_ui_component_event e;if(mp_ui_dialog_update(&f->dialog,now,&e))m->dirty=1;install_decide(m,e);}
 if(f->notify<0||!install_ready(m))return;
 if(f->watch<0){
  if(!mkdir(MP_APPS_DROP_DIR,0770)&&chown(MP_APPS_DROP_DIR,2000,2000))journal(m,"system","Apps folder ownership");
  f->watch=inotify_add_watch(f->notify,MP_APPS_DROP_DIR,IN_CLOSE_WRITE|IN_MOVED_TO|IN_MOVED_FROM|IN_DELETE|IN_DELETE_SELF|IN_MOVE_SELF|IN_ATTRIB);
  if(f->watch<0){close(f->notify);f->notify=-1;journal(m,"system","Apps folder cannot be watched");return;}
 }
 char events[4096] __attribute__((aligned(8)));ssize_t n;
 while((n=read(f->notify,events,sizeof events))>0){
  for(ssize_t at=0;at+(ssize_t)sizeof(struct inotify_event)<=n;){struct inotify_event *e=(struct inotify_event *)(events+at);if(e->mask&IN_IGNORED)f->watch=-1;at+=(ssize_t)(sizeof *e+e->len);}
  f->scan_wanted=1;f->scan_at=now+500;
 }
 if(f->scan_wanted&&now>=f->scan_at&&!f->pending_pid&&!f->review_pid&&!f->install_pid&&!mp_session_presenting_emulator(m)){
  char *args[]={"minpocket-appctl","pending",NULL};
  if(!install_spawn(&f->pending_pid,args,"/run/minpocket-app-platform.log"))f->scan_wanted=0;else f->scan_at=now+5000;
 }
}
