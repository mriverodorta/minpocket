/* Synthetic SDK/lifecycle checks. No game or device files. */
static void checkpoint_session_test(void)
{
 session_storage_fixture=1;
 struct mp_session *m=calloc(1,sizeof *m);assert(m);m->count=2;m->foreground=1;m->apps[0].descriptor.id="home";
 bootstrap_initialize(m);m->bootstrap.general_ok=1;
 struct app *a=&m->apps[1];a->descriptor.id="org.example.game";a->descriptor.emulator=1;strcpy(a->package.version,"1.0.0");strcpy(a->game_rom,"Roms/GB/Test.gb");
 m->power_action=MP_POWER_SHUTDOWN;m->power_token=55;m->power_waiting=2;m->power_deadline=3000;
 struct mp_checkpoint_reply cp={.version=1};strcpy(cp.token,"0123456789abcdef0123456789abcdef");
 assert(checkpoint_power_ack(m,2,&cp,sizeof cp)==EINVAL);
 assert(checkpoint_power_ack(m,1,&cp,sizeof cp-1)==EINVAL);
 m->power_emergency=1;assert(checkpoint_power_ack(m,1,&cp,sizeof cp)==ECANCELED);assert(!mp_session_checkpoint_armed(m));struct mp_boot_checkpoint empty;assert(mp_checkpoint_peek(MP_CHECKPOINT_DIRECTORY,&empty)==ENOENT);m->power_emergency=0;m->power_waiting=2;
 cp.error=EIO;assert(checkpoint_power_ack(m,1,&cp,sizeof cp)==EIO);assert(mp_session_power_error(m,1000)==EIO);assert(!mp_session_checkpoint_armed(m));
 m->checkpoint_error=0;m->power_waiting=2;assert(!mp_session_power_error(m,2999));assert(mp_session_power_error(m,3000)==ETIMEDOUT);
 m->power_action=MP_POWER_SLEEP;assert(!mp_session_power_error(m,3000));
 m->power_action=MP_POWER_SHUTDOWN;m->power_waiting=2;cp.error=0;
 assert(!checkpoint_power_ack(m,1,&cp,sizeof cp));assert(mp_session_checkpoint_armed(m));
 struct mp_boot_checkpoint record;assert(!mp_checkpoint_peek(MP_CHECKPOINT_DIRECTORY,&record));assert(!strcmp(record.app,a->descriptor.id));
 m->packages_ready=1;m->packages.generation=1;m->boot_checked=0;checkpoint_boot_try(m);assert(!m->boot_slot);assert(!mp_checkpoint_peek(MP_CHECKPOINT_DIRECTORY,&record)); /* Same boot cannot consume it. */
 mp_session_power_end(m,0);assert(mp_checkpoint_peek(MP_CHECKPOINT_DIRECTORY,&record)==ENOENT);
 /* Power dialog over a direct game: the launcher is in front and the paused game is the checkpoint target. */
 m->foreground=0;m->power_action=MP_POWER_SHUTDOWN;m->power_waiting=2;m->power_deadline=3000;
 assert(checkpoint_power_ack(m,1,&cp,sizeof cp)==EINVAL);assert(!mp_session_power_error(m,3000));
 m->modal_return=1;assert(mp_session_power_error(m,3000)==ETIMEDOUT);
 assert(!checkpoint_power_ack(m,1,&cp,sizeof cp));assert(mp_session_checkpoint_armed(m));
 mp_session_power_end(m,0);assert(mp_checkpoint_peek(MP_CHECKPOINT_DIRECTORY,&record)==ENOENT);m->modal_return=0;m->foreground=1;
 strcpy(record.boot_id,"00000000-0000-0000-0000-000000000000");assert(!mp_checkpoint_store(MP_CHECKPOINT_DIRECTORY,&record));m->boot_checked=0;assert(!mp_checkpoint_claim(MP_CHECKPOINT_DIRECTORY,&record));assert(mp_checkpoint_peek(MP_CHECKPOINT_DIRECTORY,&record)==ENOENT); /* Claim consumes once. */
 /* A mounted filesystem is insufficient while bootstrap/catalog loading races.
  * Preserve the actual durable checkpoint until both readiness gates pass. */
 assert(!mp_checkpoint_store(MP_CHECKPOINT_DIRECTORY,&record));
 m->boot_checked=0;m->platform_pid=123;m->packages.generation=1;
 checkpoint_boot_try(m);assert(!m->boot_checked&&!mp_checkpoint_peek(MP_CHECKPOINT_DIRECTORY,&empty));
 m->platform_pid=0;m->packages.generation=0;
 checkpoint_boot_try(m);assert(!m->boot_checked&&!mp_checkpoint_peek(MP_CHECKPOINT_DIRECTORY,&empty));
 m->packages.generation=1;m->keys[mp_ui_controls_code(BTN_SOUTH)]=1;
 checkpoint_boot_try(m);assert(m->boot_checked&&!m->boot_slot&&mp_checkpoint_peek(MP_CHECKPOINT_DIRECTORY,&empty)==ENOENT);
 char path[256];snprintf(path,sizeof path,"%s/attempt",MP_CHECKPOINT_DIRECTORY);unlink(path);rmdir(MP_CHECKPOINT_DIRECTORY);free(m);session_storage_fixture=0;
}
