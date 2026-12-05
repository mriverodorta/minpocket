void mp_session_expect_boot_resume(struct mp_session *m,int expected){if(m){m->boot_expected=expected!=0;if(expected)m->boot_deadline=mp_session_now_ms()+15000;}}
/* SPDX-License-Identifier: GPL-2.0-only */
static void checkpoint_hint_clear(struct mp_session *m){
 if(m->boot_hint_pid>0)return;
 char *args[]={"minpocket-library","resume-clear",NULL};pid_t child=0;
 if(!posix_spawn(&child,MP_SYSTEM_LIBRARY_TOOL,NULL,NULL,args,environ)){m->boot_hint_pid=child;m->boot_hint_deadline=mp_session_now_ms()+1000;}
}
static void checkpoint_boot_id(char out[40]){out[0]=0;int fd=open("/proc/sys/kernel/random/boot_id",O_RDONLY|O_CLOEXEC);if(fd<0)return;ssize_t n=read(fd,out,39);close(fd);if(n>0){out[n]=0;out[strcspn(out,"\r\n")]=0;}}
static int checkpoint_power_ack(struct mp_session *m,unsigned slot,const void *data,size_t size){
 if(size!=sizeof(struct mp_checkpoint_reply)||slot!=power_target(m)||m->power_action!=MP_POWER_SHUTDOWN||!(m->power_waiting&(1u<<slot)))return EINVAL;
 struct mp_checkpoint_reply reply;memcpy(&reply,data,sizeof reply);
 if(reply.version!=1||reply.error<0||reply.error>4095||!memchr(reply.token,0,sizeof reply.token)||reply.reserved[0]||reply.reserved[1]||reply.reserved[2])return EINVAL;
 int error=reply.error;if(!error&&m->power_emergency)error=ECANCELED;
 if(!error){struct app *a=&m->apps[slot];struct mp_boot_checkpoint record={0};snprintf(record.app,sizeof record.app,"%s",a->descriptor.id);snprintf(record.version,sizeof record.version,"%s",a->package.version);snprintf(record.content,sizeof record.content,"%s",a->game_rom);memcpy(record.token,reply.token,sizeof record.token);checkpoint_boot_id(record.boot_id);
  if(!record.boot_id[0])error=EIO;else error=mp_checkpoint_store(MP_CHECKPOINT_DIRECTORY,&record);
 }
 if(error&&!m->power_emergency)(void)mp_checkpoint_clear(MP_CHECKPOINT_DIRECTORY);
 m->checkpoint_error=error;m->checkpoint_committed=!error;m->power_waiting&=~(1u<<slot);journal(m,m->apps[slot].descriptor.id,error?"shutdown checkpoint failed":"shutdown checkpoint committed");return error;
}
int mp_session_power_error(struct mp_session *m,uint64_t now){if(!m||m->power_action!=MP_POWER_SHUTDOWN)return 0;if(m->checkpoint_error)return m->checkpoint_error;unsigned target=power_target(m);if(now>=m->power_deadline&&target&&m->apps[target].descriptor.emulator&&(m->power_waiting&(1u<<target)))return ETIMEDOUT;return 0;}
int mp_session_checkpoint_armed(const struct mp_session *m){return m&&m->checkpoint_committed;}
int mp_session_boot_resuming(const struct mp_session *m){return m&&(!m->boot_checked||(m->boot_slot>0&&!m->boot_done));}
#include "input-snapshot.h"
static void checkpoint_input_close(struct mp_session *m)
{if(m->boot_input_valid){close(m->boot_input_fd);m->boot_input_valid=0;}}
void mp_session_primary_input(struct mp_session *m,int fd)
{
 if(!m)return;
 checkpoint_input_close(m);
 if(fd<0||!m->boot_expected||m->boot_checked)return;
 int query=mp_input_snapshot_open(fd);
 if(query>=0){m->boot_input_fd=query;m->boot_input_valid=1;}
}
static int checkpoint_back_held(struct mp_session *m,unsigned back){
 if(back>=KEY_CNT)return 0;
 if(back<KEY_CNT&&m->keys[back])return 1;
 if(m->boot_input_valid){int held=mp_input_snapshot_key(m->boot_input_fd,back);if(held>=0)return held;}
 for(unsigned i=0;i<32;i++){char path[64],name[64]={0};snprintf(path,sizeof path,"/dev/input/event%u",i);int fd=open(path,O_RDONLY|O_NONBLOCK|O_CLOEXEC);if(fd<0)continue;
  int primary=ioctl(fd,EVIOCGNAME(sizeof name-1),name)>=0&&!strcmp(name,"MP1 controls");
  int held=primary?mp_input_snapshot_key(fd,back):-1;close(fd);if(held>=0)return held;
 }return 0;
}
static void checkpoint_boot_try(struct mp_session *m){
 /* Closing an evdev client can wait for an RCU grace period. Keep this out of
  * successful resume preparation; release after restored presentation or Home. */
 if(m->boot_checked&&(!m->boot_slot||m->boot_done))checkpoint_input_close(m);
 if(m->boot_disarm){struct statfs storage;if(!statfs("/var/lib/minpocket/applications",&storage)&&(unsigned long)storage.f_type==0xef53UL&&!mp_checkpoint_clear(MP_CHECKPOINT_DIRECTORY))m->boot_disarm=0;}
 /* Mounting ext4 alone does not make its catalog ready. The platform
  * child invalidates the generation when it finishes; wait for a fresh scan. */
 if(m->boot_checked||!m->packages_ready||
    !bootstrap_resume_allowed(m)||
    !m->packages.generation)return;
    struct statfs storage;if(statfs("/var/lib/minpocket/applications",&storage)||(unsigned long)storage.f_type!=0xef53UL)return;
 /* The store is mounted: start the per-boot RAM copy of the GPU driver now, and
  * let a resumed game use it. Absent/failed capsules fall back to installed files. */
 if(mp_graphics_driver_tick&&mp_graphics_driver_tick(mp_session_now_ms())==MP_GRAPHICS_DRIVER_RUNNING&&m->boot_expected)return;
 m->boot_checked=1;
 mp_startup_trace("resume_checkpoint_peek_begin");
 struct mp_boot_checkpoint record={0};int e=mp_checkpoint_peek(MP_CHECKPOINT_DIRECTORY,&record);
 mp_startup_trace("resume_checkpoint_peek_end");if(e==ENOENT){if(m->boot_expected)checkpoint_hint_clear(m);return;}
 char boot[40];checkpoint_boot_id(boot);if(!e&&boot[0]&&!strcmp(boot,record.boot_id))return;
 mp_startup_trace("resume_checkpoint_claim_begin");
 e=mp_checkpoint_claim(MP_CHECKPOINT_DIRECTORY,&record);
 mp_startup_trace("resume_checkpoint_claim_end");
 mp_startup_trace("resume_hint_clear_begin");checkpoint_hint_clear(m);mp_startup_trace("resume_hint_clear_end");if(e){mp_session_notify(m,MP_NOTIFICATION_WARNING,"The resume record is invalid. Started Home.");return;}
 mp_startup_trace("resume_back_layout_begin");unsigned back=mp_ui_controls_code(BTN_SOUTH);mp_startup_trace("resume_back_layout_end");
 mp_startup_trace("resume_back_query_begin");int back_held=checkpoint_back_held(m,back);mp_startup_trace("resume_back_query_end");
 if(back_held){journal(m,"resume","bypassed by Back");return;}
 mp_startup_trace("resume_selected_app_resolve_begin");
 unsigned slot=ensure_app(m,record.app);
 mp_startup_trace("resume_selected_app_resolve_end");if(slot>=m->count||strcmp(m->apps[slot].package.version,record.version)){journal(m,"resume","saved application version unavailable after catalog scan");mp_session_notify(m,MP_NOTIFICATION_WARNING,"The saved application changed or is unavailable. Started Home.");return;}
 struct app *a=&m->apps[slot];if(a->pid){mp_session_notify(m,MP_NOTIFICATION_WARNING,"Resume could not obtain exclusive application ownership.");return;}
 snprintf(a->resume_token,sizeof a->resume_token,"%s",record.token);m->boot_checkpoint=record;m->boot_slot=(int)slot;m->boot_deadline=mp_session_now_ms()+15000;m->boot_done=0;
 if(start_app_with_rom(m,slot,1,record.content[0]?record.content:NULL)){m->boot_slot=0;mp_session_notify(m,MP_NOTIFICATION_ERROR,"The saved application could not start. Returned to Home.");return;}
 journal(m,record.app,"boot checkpoint claimed; direct launch requested");
}
