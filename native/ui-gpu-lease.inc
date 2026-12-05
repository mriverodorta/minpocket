/* SPDX-License-Identifier: GPL-2.0-only */
/* Independent bounded CPU/GPU requests in the existing shared worker.
 * Neither aggregate global minimum is read or written in this mode. */
struct ui_owned_lease {int descriptor,active;uint64_t retry_after;};
static int owned_write(int fd,unsigned target)
{
 char text[32];int bytes=snprintf(text,sizeof text,"%u\n",target);ssize_t n;
 do{n=write(fd,text,(size_t)bytes);}while(n<0&&errno==EINTR);
 return n==bytes?0:-1;
}
static void owned_close(struct ui_owned_lease *lease)
{
 if(lease->descriptor>=0){(void)owned_write(lease->descriptor,0);close(lease->descriptor);}
 lease->descriptor=-1;lease->active=0;
}
static void owned_zero(struct ui_owned_lease *lease)
{
 if(lease->descriptor>=0&&owned_write(lease->descriptor,0))owned_close(lease);
 lease->active=0;
}
static void owned_hint(struct ui_owned_lease *lease,const char *path,unsigned target,uint64_t now)
{
 if(lease->descriptor<0&&now>=lease->retry_after){
  lease->descriptor=open(path,O_WRONLY|O_CLOEXEC|O_NOFOLLOW);lease->retry_after=now+1000;
 }
 if(lease->descriptor>=0){
  if(!owned_write(lease->descriptor,target))lease->active=1;
  else{owned_close(lease);lease->retry_after=now+1000;}
 }
}
int mp_ui_performance_worker(void)
{
 if(geteuid())return 1;
 prctl(PR_SET_NAME,"minpocket-ui-cpu",0,0,0);
 int lock=open(MP_UI_CPU_LOCK,O_RDWR|O_CREAT|O_CLOEXEC,0600);
 if(lock<0||flock(lock,LOCK_EX))return 1;
 struct sigaction action={.sa_handler=stop};sigemptyset(&action.sa_mask);sigaction(SIGTERM,&action,NULL);sigaction(SIGINT,&action,NULL);sigaction(SIGHUP,&action,NULL);
 uint64_t now=milliseconds(),expires=0;
 struct ui_owned_lease cpu={open(MP_UI_CPU_CONTROL,O_WRONLY|O_CLOEXEC|O_NOFOLLOW),0,now+1000};
 struct ui_owned_lease gpu={open(MP_UI_GPU_CONTROL,O_WRONLY|O_CLOEXEC|O_NOFOLLOW),0,now+1000};
 while(!stopping){
  now=milliseconds();
  if((cpu.active||gpu.active)&&now>=expires){owned_zero(&cpu);owned_zero(&gpu);}
  struct pollfd input={3,POLLIN,0};int timeout=(cpu.active||gpu.active)?(int)(expires-now):-1;
  int ready=poll(&input,1,timeout);if(ready<0){if(errno==EINTR)continue;break;}
  if(!ready)continue;
  if(input.revents&(POLLHUP|POLLERR|POLLNVAL))break;
  unsigned char bytes[64];ssize_t size=recv(3,bytes,sizeof bytes,MSG_DONTWAIT);
  if(size<=0){if(size<0&&(errno==EAGAIN||errno==EINTR))continue;break;}
  if(!bytes[0]){owned_zero(&cpu);owned_zero(&gpu);continue;}
  now=milliseconds();
  owned_hint(&cpu,MP_UI_CPU_CONTROL,bytes[0]==2?startup_floor():1104000,now);
  owned_hint(&gpu,MP_UI_GPU_CONTROL,400000000,now);
  if(cpu.active||gpu.active)expires=milliseconds()+350;
 }
 owned_close(&cpu);owned_close(&gpu);close(lock);return 0;
}
