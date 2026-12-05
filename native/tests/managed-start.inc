/* SPDX-License-Identifier: GPL-2.0-only */
/* Actual central launch functions. Syscall spies reject before host mutation. */
static struct mp_session *managed_fixture(void)
{
 struct mp_session *m=calloc(1,sizeof *m);assert(m);
 m->count=1;m->apps[0].descriptor.id="home";m->cgroups=1;
 m->server=m->audio_fd=m->watchdog_fd=-1;m->packages.notify=-1;
 for(unsigned i=0;i<4;i++)m->admin[i]=-1;
 m->packages_ready=1;m->packages.generation=1;m->platform_pid=12345;
 m->next_discovery=UINT64_MAX;
 m->packages.count=1;struct mp_package *p=&m->packages.items[0];
 strcpy(p->id,"org.example.waiting");strcpy(p->name,"Waiting");
 strcpy(p->version,"1.0.0");strcpy(p->entry,"managed:app");p->daily=1440;
 bootstrap_initialize(m);
 managed_fixture_cgroup_attempts=managed_fixture_device_attempts=0;
 managed_fixture_mkdir_active=1;
 return m;
}
static void managed_fixture_free(struct mp_session *m)
{
 bootstrap_close(m);mp_services_close(m->services);
 mp_keyboard_destroy(m->root_keyboard);free(m);managed_fixture_mkdir_active=0;
}
static void managed_fixture_ready(struct mp_session *m)
{
 m->platform_pid=0;m->bootstrap.general_ok=1;m->bootstrap.need_scan=0;
 m->packages.generation=2;
}
static void managed_fixture_command(struct mp_session *m,const char *text)
{
 int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair));
 m->admin[0]=pair[0];assert(send(pair[1],text,strlen(text),0)==(ssize_t)strlen(text));
 command(m);char result[64];assert(recv(pair[1],result,sizeof result,0)>0);close(pair[1]);
}
static int managed_fixture_direct_open(void *context,int *volume)
{(void)context;(void)volume;assert(!"device spy must reject first");return -1;}
static const char *managed_fixture_accept(void *context,const char *const *values,unsigned count)
{(void)context;(void)values;(void)count;return NULL;}
static void managed_storage_boundary_test(void)
{
 struct mp_session *m=managed_fixture();
 assert(!mp_session_open(m,"org.example.waiting"));
 assert(!managed_fixture_cgroup_attempts&&!m->foreground&&m->count==2&&!m->apps[1].pid);
 assert(m->managed_pending.active&&!strcmp(m->managed_pending.id,"org.example.waiting"));
 /* Copied ID/ROM survive catalog and descriptor reuse. Invalid requests retain
  * the previously accepted request instead of replacing it. */
 char rom[]="Roms/GB/Fixture.gb";
 assert(!start_app_with_rom(m,1,1,rom));rom[0]='X';
 assert(m->managed_pending.has_rom&&!strcmp(m->managed_pending.rom,"Roms/GB/Fixture.gb"));
 assert(mp_session_open(m,"org.example.missing")<0&&m->managed_pending.active);
 assert(mp_session_open_game(m,"invalid")<0&&m->managed_pending.active);
 assert(start_app_with_rom(m,1,0,NULL)==-EAGAIN&&!managed_fixture_cgroup_attempts);
 strcpy(m->apps[1].resume_token,"synthetic");assert(start_app(m,1,1)==-EAGAIN);
 m->apps[1].resume_token[0]=0;
 m->packages.items[1]=m->packages.items[0];strcpy(m->packages.items[1].id,"org.example.latest");m->packages.count=2;
 assert(!mp_session_open(m,"org.example.latest"));assert(!strcmp(m->managed_pending.id,"org.example.latest"));
 /* An unfinished or failed child, a failed fresh scan, or generation0 cannot
  * grant process permissions. Success alone also requires its fresh scan. */
 m->platform_pid=0;managed_start_poll(m);assert(!managed_fixture_cgroup_attempts&&m->managed_pending.active);
 m->bootstrap.general_ok=1;m->bootstrap.need_scan=1;managed_start_poll(m);
 assert(!managed_fixture_cgroup_attempts&&m->managed_pending.active);
 bootstrap_catalog_result(m,-1);assert(m->bootstrap.need_scan);
 m->bootstrap.need_scan=0;m->packages.generation=0;managed_start_poll(m);
 assert(!managed_fixture_cgroup_attempts&&m->managed_pending.active);
 /* Release resolves the replacement version. The cgroup spy stops the actual
  * launch at its first permission step; failure notifies and never replays. */
 strcpy(m->packages.items[1].version,"2.0.0");managed_fixture_ready(m);
 managed_start_poll(m);assert(managed_fixture_cgroup_attempts==1&&!m->managed_pending.active);
 unsigned slot=find_app(m,"org.example.latest");assert(slot<m->count&&!strcmp(m->apps[slot].package.version,"2.0.0"));
 assert(m->notifications.count==1);managed_start_poll(m);
 assert(managed_fixture_cgroup_attempts==1&&m->notifications.count==1);
 managed_fixture_free(m);
 /* A removed package must not reuse a stale descriptor. */
 m=managed_fixture();assert(!mp_session_open(m,"org.example.waiting"));m->packages.count=0;
 managed_fixture_ready(m);managed_start_poll(m);
 assert(!managed_fixture_cgroup_attempts&&!m->managed_pending.active&&m->notifications.count==1);
 managed_fixture_free(m);
 /* Idle resident activation reaches no hardware before readiness. Once ready,
  * the actual device-permission function reaches the rejecting lstat spy. */
 m=managed_fixture();unsigned s=ensure_app(m,"org.example.waiting");struct app *a=&m->apps[s];
 a->pid=2147482989;a->resident=1;a->control_fd=99;m->direct_av.open=managed_fixture_direct_open;
 assert(!start_app(m,s,1)&&m->managed_pending.active&&!managed_fixture_device_attempts);
 assert(!start_app(m,s,0)&&m->managed_pending.active&&!managed_fixture_device_attempts);
 managed_fixture_ready(m);managed_start_poll(m);
 assert(managed_fixture_device_attempts>=1&&!m->managed_pending.active&&!a->resident_active);
 managed_fixture_free(m);
}
static void managed_cancellation_test(void)
{
 for(unsigned mode=0;mode<11;mode++){
  struct mp_session *m=managed_fixture();assert(!mp_session_open(m,"org.example.waiting"));
  switch(mode){
   case 0:managed_fixture_command(m,"stop org.example.waiting");break;
   case 1:{struct input_event e={.type=EV_KEY,.code=(unsigned short)mp_ui_controls_code(BTN_SOUTH),.value=1};
    (void)mp_session_input_with_feedback(m,&e,0);break;}
   case 2:mp_session_capture_input(m,1);break;
   case 3:toggle_switcher(m);break;
   case 4:mp_session_power_begin(m,MP_POWER_SLEEP,100);break;
   case 5:mp_session_power_critical(m,100);break;
   case 6:{struct mp_keyboard_field f={"Name","Fixture",MP_KEYBOARD_TEXT,0};
    assert(!mp_session_text_entry(m,&f,1,"Test","Accept",managed_fixture_accept,NULL));break;}
   case 7:m->managed_pending.deadline_ms=1;managed_start_poll(m);assert(m->notifications.count==1);break;
   case 8:m->platform_pid=0;m->bootstrap.retry_count=1;managed_start_poll(m);assert(m->notifications.count==1);break;
   case 9:m->apps[1].pid=2147482989;m->apps[1].display=1;m->foreground=1;
    assert(!start_app(m,1,1));break; /* Existing foreground focus needs no setup. */
   case 10:managed_fixture_command(m,"focus home");break;
  }
  assert(!m->managed_pending.active&&!managed_fixture_cgroup_attempts&&!managed_fixture_device_attempts);
  unsigned notices=m->notifications.count;managed_fixture_ready(m);managed_start_poll(m);
  assert(!managed_fixture_cgroup_attempts&&m->notifications.count==notices);
  managed_fixture_free(m);
 }
 /* A mismatched stop leaves the request. App-owned Back is normal input. */
 struct mp_session *m=managed_fixture();assert(!mp_session_open(m,"org.example.waiting"));
 managed_start_cancel(m,"org.example.other");assert(m->managed_pending.active);
 int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair));
 m->foreground=1;m->apps[1].fd=pair[0];
 struct input_event e={.type=EV_KEY,.code=BTN_SOUTH,.value=1};
 assert(mp_session_input_with_feedback(m,&e,0)&&m->managed_pending.active);
 struct mp_packet p;assert(recv(pair[1],&p,sizeof p,0)>0&&p.type==MP_APP_INPUT);
 close(pair[0]);close(pair[1]);managed_fixture_free(m);
 /* Conflicting modal/Power requests do not replace an accepted intent. */
 for(unsigned mode=0;mode<4;mode++){
  m=managed_fixture();assert(!mp_session_open(m,"org.example.waiting"));
  uint64_t deadline=m->managed_pending.deadline_ms;
  if(mode==0)m->power_action=MP_POWER_SLEEP;
  else if(mode==1)m->switcher=1;
  else if(mode==2)m->input_captured=1;
  else{m->boot_expected=1;m->boot_checked=0;}
  assert(start_app(m,1,1)==-EBUSY&&m->managed_pending.deadline_ms==deadline);
  managed_fixture_free(m);
 }
}
static void managed_retry_test(void)
{
 struct mp_session *m=managed_fixture();m->platform_pid=0;
 bootstrap_fixture_spawn=1;bootstrap_fixture_spawn_count=0;bootstrap_fixture_spawn_error=EIO;
 assert(bootstrap_spawn(m)==EIO&&m->bootstrap.retry_pending&&!m->boot_checked);
 bootstrap_poll(m);bootstrap_poll(m);
 assert(bootstrap_fixture_spawn_count==2&&m->bootstrap.retry_count==1&&!m->bootstrap.retry_pending);
 assert(!bootstrap_general_ready(m));managed_fixture_free(m);
 /* Failed post-child scan still permits exactly one setup retry. */
 m=managed_fixture();m->bootstrap.child=m->platform_pid;
 bootstrap_fixture_spawn_count=0;bootstrap_fixture_spawn_error=0;
 bootstrap_child(m,1<<8);m->platform_pid=0;
 assert(m->bootstrap.need_scan&&!bootstrap_general_ready(m));bootstrap_catalog_result(m,-1);
 assert(!m->bootstrap.need_scan);bootstrap_poll(m);
 assert(bootstrap_fixture_spawn_count==1&&m->platform_pid==2147482990);
 assert(mp_session_child(m,2147482990,1<<8));bootstrap_catalog_result(m,-1);bootstrap_poll(m);
 assert(bootstrap_fixture_spawn_count==1&&!bootstrap_general_ready(m));managed_fixture_free(m);
 bootstrap_fixture_spawn=0;bootstrap_fixture_spawn_error=0;
}
struct managed_service_events {unsigned apps,storage,wifi,launch;int last_wifi;};
static void managed_fixture_event(void *context,const char *topic,int value)
{
 struct managed_service_events *e=context;
 if(!strcmp(topic,"system.apps.changed"))e->apps++;
 if(!strcmp(topic,"system.storage.ready"))e->storage++;
 if(!strcmp(topic,"system.wifi.connected")){e->wifi++;e->last_wifi=value;}
}
static int managed_fixture_launch(void *context,const char *id)
{
 struct managed_service_events *e=context;assert(!strcmp(id,"org.example.waiting"));
 e->launch++;return -1;
}
static void managed_services_test(void)
{
 struct mp_session *m=managed_fixture();struct managed_service_events e={0};
 m->services=mp_services_open((struct mp_service_host){.context=&e,.event=managed_fixture_event,.launch=managed_fixture_launch},"/tmp");assert(m->services);
 struct mp_package *p=&m->packages.items[0];p->background=1;
 p->permissions=MP_PERMISSION_SCHEDULE;p->interval=60;mp_services_configure(m->services,p);
 unsigned slot=ensure_app(m,p->id);m->apps[slot].restart_at=1;
 m->initial_events=1;
 mp_session_emit(m,"system.apps.changed",1);mp_session_emit(m,"system.wifi.connected",1);mp_session_emit(m,"system.wifi.connected",0);
 late_apps(m,100);late_apps(m,60101);
 assert(!e.apps&&!e.storage&&!e.wifi&&!e.launch&&!managed_fixture_cgroup_attempts&&m->apps[slot].restart_at==1);
 managed_fixture_ready(m);
 /* Coalesce the fresh generation with its cached predecessor before initial
  * publication; readiness must not publish apps.changed twice. */
 mp_session_emit(m,"system.apps.changed",2);assert(!e.apps);
 late_apps(m,60102);
 assert(e.apps==1&&e.storage==1&&e.wifi==1&&!e.last_wifi&&!e.launch);
 assert(managed_fixture_cgroup_attempts==1&&!m->apps[slot].restart_at&&!m->initial_events);
 late_apps(m,120103);
 assert(e.launch==1&&e.apps==1&&e.storage==1&&managed_fixture_cgroup_attempts==1);
 managed_fixture_free(m);
}
static void managed_start_test(void)
{
 managed_storage_boundary_test();managed_cancellation_test();managed_retry_test();managed_services_test();
 puts("Managed launch boundary: owned intent, fresh-success/selected authority, resident permissions, cancellation, service/restart deferral, coalesced events and bounded retry passed.");
}
