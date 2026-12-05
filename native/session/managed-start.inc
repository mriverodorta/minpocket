/* SPDX-License-Identifier: GPL-2.0-only */
static int managed_storage_allowed(const struct mp_session *m,const struct app *a)
{
 if(!a->installed)return 1;
 if(bootstrap_general_ready(m))return 1;
 return 0;
}
static void managed_start_cancel(struct mp_session *m,const char *id)
{
 if(!m||!m->managed_pending.active||(id&&strcmp(m->managed_pending.id,id)))return;
 memset(&m->managed_pending,0,sizeof m->managed_pending);
 mp_startup_trace("managed_request_cancelled");
}
static int managed_start_queue(struct mp_session *m,unsigned slot,const char *rom)
{
 struct app *a=&m->apps[slot];
 if(m->power_action||m->input_captured||m->switcher||mp_keyboard_active(m->root_keyboard)||
    (m->boot_expected&&!m->boot_checked))return -EBUSY;
 if(a->package.service_display||!emulator_available(m,slot))return -1;
 size_t id_length=strlen(a->descriptor.id),rom_length=rom?strlen(rom):0;
 if(!id_length||id_length>=sizeof m->managed_pending.id||rom_length>=sizeof m->managed_pending.rom)return -EINVAL;
 struct mp_managed_pending pending={.active=1,.has_rom=rom!=NULL,.deadline_ms=mp_session_now_ms()+15000};
 memcpy(pending.id,a->descriptor.id,id_length+1);if(rom)memcpy(pending.rom,rom,rom_length+1);
 m->managed_pending=pending;m->dirty=1;mp_startup_trace("managed_request_queued");return 0;
}
static void managed_start_poll(struct mp_session *m)
{
 if(!m->managed_pending.active)return;
 if(m->power_action||m->input_captured||m->switcher||mp_keyboard_active(m->root_keyboard)){managed_start_cancel(m,NULL);return;}
 if(mp_session_now_ms()>=m->managed_pending.deadline_ms){
  managed_start_cancel(m,NULL);mp_session_notify(m,MP_NOTIFICATION_ERROR,"Application setup is taking too long. Try again.");return;
 }
 int ready=bootstrap_general_ready(m);
 if(!ready){
  const struct mp_bootstrap_state *b=&m->bootstrap;
  if(b->initialized&&!b->general_ok&&!m->platform_pid&&b->retry_count>=1&&!b->retry_pending&&!b->need_scan){
   managed_start_cancel(m,NULL);mp_session_notify(m,MP_NOTIFICATION_ERROR,"Application setup failed. Returned to Home.");
  }
  return;
 }
 struct mp_managed_pending pending=m->managed_pending;
 memset(&m->managed_pending,0,sizeof m->managed_pending);mp_startup_trace("managed_request_dequeued");
 unsigned slot=ensure_app(m,pending.id);
 if(slot>=m->count||start_app_with_rom(m,slot,1,pending.has_rom?pending.rom:NULL)){
  mp_session_notify(m,MP_NOTIFICATION_ERROR,"The application could not start. Returned to Home.");return;
 }
 mp_startup_trace("managed_request_released");
}
