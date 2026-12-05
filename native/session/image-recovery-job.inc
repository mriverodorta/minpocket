/* SPDX-License-Identifier: GPL-2.0-only
 * Bounded asynchronous lifecycle work, never a directory scan on the render
 * thread. A busy producer retries only after another real child-exit event. */
#ifndef MP_IMAGE_RECOVERY_RUNNER
#define MP_IMAGE_RECOVERY_RUNNER MP_PLATFORM_COMMAND
#endif
#ifndef MP_IMAGE_RECOVERY_LOG
#define MP_IMAGE_RECOVERY_LOG "/run/minpocket-app-platform.log"
#endif
static void image_recovery_request(struct mp_session *m)
{
 struct mp_image_recovery_job *job=&m->image_recovery;
 if(job->pid>0){job->again=1;return;}
 posix_spawn_file_actions_t actions;
 int error=posix_spawn_file_actions_init(&actions);
 if(error){job->waiting=1;journal(m,"runtime-images","recovery action setup failed");return;}
 error=posix_spawn_file_actions_addopen(&actions,0,"/dev/null",O_RDONLY,0);
 if(!error)error=posix_spawn_file_actions_addopen(&actions,1,"/dev/null",O_WRONLY,0);
 if(!error)error=posix_spawn_file_actions_addopen(&actions,2,MP_IMAGE_RECOVERY_LOG,O_WRONLY|O_CREAT|O_APPEND,0600);
 char *args[]={"minpocket-appctl","recover-images",NULL};pid_t pid=0;
 if(!error)error=posix_spawn(&pid,MP_IMAGE_RECOVERY_RUNNER,&actions,NULL,args,environ);
 posix_spawn_file_actions_destroy(&actions);
 if(error){job->waiting=1;journal(m,"runtime-images","recovery worker could not start");return;}
 job->pid=pid;job->deadline=mp_session_now_ms()+8000;job->again=job->waiting=job->timed_out=0;
}
static void image_recovery_tick(struct mp_session *m,uint64_t now)
{
 struct mp_image_recovery_job *job=&m->image_recovery;
 if(job->pid>0&&job->deadline&&now>=job->deadline) {
  /* This is still our unreaped child, so its PID cannot refer to a successor. */
  kill(job->pid,SIGKILL);job->deadline=0;job->timed_out=1;
  journal(m,"runtime-images","recovery worker exceeded its deadline");
 }
}
static void image_recovery_reaped(struct mp_session *m,int status)
{
 struct mp_image_recovery_job *job=&m->image_recovery;
 int again=job->again;job->pid=0;job->deadline=0;job->again=0;
 job->waiting=WIFEXITED(status)&&WEXITSTATUS(status)==75;
 if(!job->waiting&&(!WIFEXITED(status)||WEXITSTATUS(status)))journal(m,"runtime-images","recovery worker failed; ownership evidence retained");
 if(again)image_recovery_request(m);
}
