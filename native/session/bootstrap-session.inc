/* SPDX-License-Identifier: GPL-2.0-only */
static void bootstrap_initialize(struct mp_session *m)
{
 if(m->bootstrap.initialized)return;
 m->bootstrap.initialized=1;m->bootstrap.channel=-1;
}
static void bootstrap_close(struct mp_session *m)
{
 if(!m->bootstrap.initialized)return;
 if(m->bootstrap.channel>=0)close(m->bootstrap.channel);
 m->bootstrap.channel=-1;m->bootstrap.release_pending=0;
}
/* Close the parent's endpoint before dup2: either endpoint can occupy3.
 * Even dup2(3,3) is required to remove CLOEXEC in the spawned child. */
static int bootstrap_spawn(struct mp_session *m)
{
 bootstrap_initialize(m);bootstrap_close(m);
 struct mp_bootstrap_state *b=&m->bootstrap;
 b->selected_ready=b->selected_scanned=b->general_ok=b->need_scan=0;b->child=0;
 b->selected_ready_ns=b->release_ns=b->general_exit_ns=0;
 memset(&b->selection,0,sizeof b->selection);
 char *args[]={"minpocket-appctl","mount",NULL};
 posix_spawn_file_actions_t actions;int error=posix_spawn_file_actions_init(&actions);
 if(!error){
  error=posix_spawn_file_actions_addopen(&actions,1,"/run/minpocket-app-platform.log",O_WRONLY|O_CREAT|O_APPEND,0600);
  if(!error)error=posix_spawn_file_actions_adddup2(&actions,1,2);
  if(!error)error=posix_spawn(&m->platform_pid,MP_PLATFORM_COMMAND,&actions,NULL,args,environ);
  posix_spawn_file_actions_destroy(&actions);
 }
 if(error){
  m->platform_pid=0;b->retry_pending=b->retry_count<1;
  if(m->boot_expected&&!m->boot_checked){m->boot_checked=1;m->boot_disarm=1;checkpoint_hint_clear(m);}
  journal(m,"bootstrap","application initialization could not start");return error;
 }
 b->child=m->platform_pid;
 return 0;
}
static int bootstrap_general_ready(const struct mp_session *m)
{
 return m->bootstrap.initialized&&m->bootstrap.general_ok&&!m->platform_pid&&
        !m->bootstrap.need_scan&&m->packages.generation;
}
static void bootstrap_poll(struct mp_session *m)
{
 struct mp_bootstrap_state *b=&m->bootstrap;if(!b->initialized)return;
 if(b->retry_pending&&!b->need_scan&&!m->platform_pid&&!m->foreground&&!m->power_action&&!m->module_job.pid&&
    !m->storage_pid&&
    (m->boot_checked||!m->boot_expected)&&(!m->boot_expected||!mp_session_boot_resuming(m))
   ){
  /* No retry while another application owns gameplay, even if Home has
   * temporary focus. Existing ownership remains authoritative. */
  for(unsigned i=1;i<m->count;i++)if(m->apps[i].pid&&(!m->apps[i].resident||m->apps[i].resident_active))return;
  b->retry_pending=0;if(b->retry_count>=1)return;b->retry_count++;
  (void)bootstrap_spawn(m);
 }
}
static void bootstrap_catalog_result(struct mp_session *m,int scan_result)
{
 if(scan_result){
  /* Failure still counts as the required post-child scan attempt. It cannot
   * grant readiness, but must not prevent the one setup retry forever. */
  if(!m->platform_pid&&!m->bootstrap.general_ok)m->bootstrap.need_scan=0;
  return;
 }
 m->bootstrap.need_scan=0;
 if(m->bootstrap.general_ok)mp_startup_trace("platform_general_catalog_ready");
}
static int bootstrap_resume_allowed(const struct mp_session *m)
{
 return bootstrap_general_ready(m)
 ;
}
static void bootstrap_child(struct mp_session *m,int status)
{
 bootstrap_initialize(m);struct mp_bootstrap_state *b=&m->bootstrap;
 bootstrap_close(m);b->child=0;b->selected_ready=b->selected_scanned=0;
 b->general_ok=WIFEXITED(status)&&WEXITSTATUS(status)==0;b->need_scan=1;
 mp_startup_trace(b->general_ok?"platform_general_child_success":"platform_general_child_failure");
 b->general_exit_ns=mp_session_now_ms()*1000000;
 m->packages.generation=0;m->next_discovery=0;
 if(!b->general_ok){
  b->retry_pending=b->retry_count<1;
  if(!m->boot_slot&&!m->boot_checked){m->boot_checked=1;m->boot_disarm=1;checkpoint_hint_clear(m);}
  journal(m,"bootstrap",b->retry_count?"application initialization failed after retry":"application initialization failed");
 }
}
