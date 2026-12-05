/* SPDX-License-Identifier: GPL-2.0-only */
/* Included by the shared CPU worker only in the qualified-kernel experiment.
 * The CPU request is independent of user policy. Never restore a value read
 * from the aggregate scaling_min_freq file. Kernel expiry/close owns cleanup. */
static int cpu_lease_write(int descriptor,unsigned target)
{
 char text[32];int bytes=snprintf(text,sizeof text,"%u\n",target);ssize_t n;
 do{n=write(descriptor,text,(size_t)bytes);}while(n<0&&errno==EINTR);
 return n==bytes?0:-1;
}
static void cpu_lease_release(int *descriptor)
{
 if(*descriptor>=0){(void)cpu_lease_write(*descriptor,0);close(*descriptor);*descriptor=-1;}
}
int mp_ui_performance_worker(void)
{
 if(geteuid())return 1;
 prctl(PR_SET_NAME,"minpocket-ui-cpu",0,0,0);
 int lock=open(MP_UI_CPU_LOCK,O_RDWR|O_CREAT|O_CLOEXEC,0600);
 if(lock<0||flock(lock,LOCK_EX))return 1;
 struct sigaction action={.sa_handler=stop};sigemptyset(&action.sa_mask);sigaction(SIGTERM,&action,NULL);sigaction(SIGINT,&action,NULL);sigaction(SIGHUP,&action,NULL);
 int cpu_descriptor=open(MP_UI_CPU_CONTROL,O_WRONLY|O_CLOEXEC|O_NOFOLLOW);
 int cpu_active=0,gpu_active=0;unsigned gpu_original=0;uint64_t expires=0,retry_after=0;
 while(!stopping){
  uint64_t now=milliseconds();
  if((cpu_active||gpu_active)&&now>=expires){
   if(cpu_active&&cpu_descriptor>=0&&cpu_lease_write(cpu_descriptor,0))cpu_lease_release(&cpu_descriptor);
   cpu_active=0;if(gpu_active)restore_gpu(gpu_original);gpu_active=0;
  }
  struct pollfd input={3,POLLIN,0};int timeout=(cpu_active||gpu_active)?(int)(expires-now):-1;
  int ready=poll(&input,1,timeout);if(ready<0){if(errno==EINTR)continue;break;}
  if(!ready)continue;
  if(input.revents&(POLLHUP|POLLERR|POLLNVAL))break;
  unsigned char bytes[64];ssize_t size=recv(3,bytes,sizeof bytes,MSG_DONTWAIT);
  if(size<=0){if(size<0&&(errno==EAGAIN||errno==EINTR))continue;break;}
  if(!bytes[0]){
   if(cpu_descriptor>=0&&cpu_lease_write(cpu_descriptor,0))cpu_lease_release(&cpu_descriptor);
   cpu_active=0;if(gpu_active)restore_gpu(gpu_original);gpu_active=0;continue;
  }
  unsigned target=bytes[0]==2?startup_floor():1104000;
  now=milliseconds();
  if(cpu_descriptor<0&&now>=retry_after){cpu_descriptor=open(MP_UI_CPU_CONTROL,O_WRONLY|O_CLOEXEC|O_NOFOLLOW);retry_after=now+1000;}
  if(cpu_descriptor>=0){
   if(!cpu_lease_write(cpu_descriptor,target))cpu_active=1;
   else{cpu_lease_release(&cpu_descriptor);cpu_active=0;retry_after=now+1000;}
  }
  /* A missing kernel endpoint leaves schedutil operational. In this mode no
   * fallback writes the administrator's global CPU minimum. */
  if(!gpu_active){gpu_original=read_policy(MP_UI_GPU_POLICY);if(gpu_original&&gpu_original<400000000&&!write_policy(MP_UI_GPU_POLICY,400000000))gpu_active=1;}
  if(cpu_active||gpu_active)expires=milliseconds()+350;
 }
 cpu_lease_release(&cpu_descriptor);
 if(gpu_active)restore_gpu(gpu_original);
 close(lock);return 0;
}
