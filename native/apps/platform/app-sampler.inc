/* SPDX-License-Identifier: GPL-2.0-only */
/* Diagnostic builds only (MP_STARTUP_DIAGNOSTICS): a poor man's profiler for a resumed app. Forked right before the
 * app's execve, it samples every thread of the app (the forking process, which becomes the app) every ~2 ms for
 * 3 s through /proc: state, CPU ticks, major faults, current syscall and the file behind its fd argument. Output:
 * /tmp/minpocket-app-samples ("ms tid comm state utime stime majflt syscall fd-path"). */
#if MP_STARTUP_DIAGNOSTICS
#include <dirent.h>
static void sampler_line(FILE *out,pid_t pid,const char *tid,double ms)
{
 char path[96],buffer[512],state='?';unsigned long utime=0,stime=0,majflt=0;
 snprintf(path,sizeof path,"/proc/%d/task/%s/stat",(int)pid,tid);
 FILE *f=fopen(path,"r");if(!f)return;
 if(fgets(buffer,sizeof buffer,f)){char *p=strrchr(buffer,')');if(p)sscanf(p+2,"%c %*d %*d %*d %*d %*d %*u %*u %*u %lu %*u %lu %lu",&state,&majflt,&utime,&stime);}
 fclose(f);
 char syscall_text[160]={0};snprintf(path,sizeof path,"/proc/%d/task/%s/syscall",(int)pid,tid);
 f=fopen(path,"r");if(f){if(!fgets(syscall_text,sizeof syscall_text,f))syscall_text[0]=0;fclose(f);}
 char *nl=strchr(syscall_text,'\n');if(nl)*nl=0;
 long number=-1;unsigned long arg0=0;sscanf(syscall_text,"%ld %lx",&number,&arg0);
 char target[256]="-";
 /* read, pread64, readv, mmap, fstat, close, ioctl, write: arg0 is a descriptor */
 if(number==63||number==67||number==65||number==222||number==80||number==29||number==64){
  snprintf(path,sizeof path,"/proc/%d/fd/%lu",(int)pid,arg0);ssize_t n=readlink(path,target,sizeof target-1);target[n>0?n:0]=0;if(n<=0)strcpy(target,"-");}
 char comm[32]="?";snprintf(path,sizeof path,"/proc/%d/task/%s/comm",(int)pid,tid);
 f=fopen(path,"r");if(f){if(fgets(comm,sizeof comm,f))comm[strcspn(comm,"\n ")]=0;fclose(f);}
 fprintf(out,"%.2f %s %s %c %lu %lu %lu %ld %s\n",ms,tid,comm,state,utime,stime,majflt,number,target);
}
/* Every process of the app's cgroup (launch scripts fork the real program), and every other process's CPU
 * ticks plus the per-CPU busy ticks, rescanned every ~20 ms. Lines: "ms OTHER pid comm utime stime majflt" when
 * another process used CPU since the previous scan, "ms CPU busy0 busy1 busy2 busy3" (cumulative ticks). */
struct other_proc {pid_t pid;unsigned long ticks;};
static int read_cgroup(const char *pid,char *buffer,size_t size)
{
 char path[64];snprintf(path,sizeof path,"/proc/%s/cgroup",pid);
 FILE *f=fopen(path,"r");if(!f)return -1;
 size_t n=fread(buffer,1,size-1,f);fclose(f);buffer[n]=0;return 0;
}
static unsigned scan_processes(FILE *out,double ms,const char *app_cgroup,pid_t self,pid_t *pids,unsigned max,struct other_proc *others,unsigned *other_count)
{
 unsigned n=0,seen=0;struct other_proc next[512];DIR *d=opendir("/proc");if(!d)return 0;struct dirent *e;
 while((e=readdir(d))){
  if(e->d_name[0]<'1'||e->d_name[0]>'9')continue;
  pid_t pid=(pid_t)atoi(e->d_name);if(pid==self)continue;
  char path[64],buffer[512],comm[32]="?";snprintf(path,sizeof path,"/proc/%s/stat",e->d_name);
  FILE *f=fopen(path,"r");if(!f)continue;
  unsigned long utime=0,stime=0,majflt=0;
  if(fgets(buffer,sizeof buffer,f)){
   char *open=strchr(buffer,'('),*p=strrchr(buffer,')');
   if(open&&p){size_t len=(size_t)(p-open-1);if(len>=sizeof comm)len=sizeof comm-1;memcpy(comm,open+1,len);comm[len]=0;for(char *c=comm;*c;c++)if(*c==' ')*c='_';
    sscanf(p+2,"%*c %*d %*d %*d %*d %*d %*u %*u %*u %lu %*u %lu %lu",&majflt,&utime,&stime);}
  }
  fclose(f);
  char group[256];
  if(!read_cgroup(e->d_name,group,sizeof group)&&!strcmp(group,app_cgroup)){if(n<max)pids[n++]=pid;continue;}
  unsigned long ticks=utime+stime,before=ticks;int known=0;
  for(unsigned i=0;i<*other_count;i++)if(others[i].pid==pid){before=others[i].ticks;known=1;break;}
  if(known&&ticks!=before)fprintf(out,"%.2f OTHER %d %s %lu %lu %lu\n",ms,(int)pid,comm,utime,stime,majflt);
  else if(!known&&ticks)fprintf(out,"%.2f NEW %d %s %lu %lu %lu\n",ms,(int)pid,comm,utime,stime,majflt);
  if(seen<512)next[seen++]=(struct other_proc){pid,ticks};
 }
 closedir(d);memcpy(others,next,seen*sizeof *others);*other_count=seen;
 FILE *stat=fopen("/proc/stat","r");
 if(stat){char line[256];fprintf(out,"%.2f CPU",ms);
  while(fgets(line,sizeof line,stat)&&!strncmp(line,"cpu",3)){
   if(line[3]==' ')continue;unsigned long v[8]={0};
   sscanf(line+4,"%*d %lu %lu %lu %lu %lu %lu %lu %lu",&v[0],&v[1],&v[2],&v[3],&v[4],&v[5],&v[6],&v[7]);
   fprintf(out," %lu/%lu",v[0]+v[1]+v[2]+v[5]+v[6]+v[7],v[4]);}
  fputc('\n',out);fclose(stat);}
 return n;
}
static void start_app_sampler(void)
{
 pid_t app=getpid();static char app_cgroup[256];if(read_cgroup("self",app_cgroup,sizeof app_cgroup))return;
 pid_t child=fork();if(child!=0)return;
 if(syscall(SYS_close_range,3u,~0u,0)&&errno==ENOSYS)for(int fd=3;fd<1024;fd++)close(fd);
 /* the sampler excludes itself by pid; it stays in the app's cgroup */
 FILE *out=fopen("/tmp/minpocket-app-samples","w");if(!out)_exit(0);
 struct timespec begin;clock_gettime(CLOCK_BOOTTIME,&begin);
 static struct other_proc others[512];unsigned other_count=0;
 pid_t pids[64]={app};unsigned count=1;
 for(unsigned tick=0;;tick++){
  struct timespec now;clock_gettime(CLOCK_BOOTTIME,&now);
  double ms=(double)now.tv_sec*1000+now.tv_nsec/1e6;
  if(ms-((double)begin.tv_sec*1000+begin.tv_nsec/1e6)>3000)break;
  if(tick%8==0)count=scan_processes(out,ms,app_cgroup,getpid(),pids,64,others,&other_count);
  for(unsigned i=0;i<count;i++){
   char task_dir[64];snprintf(task_dir,sizeof task_dir,"/proc/%d/task",(int)pids[i]);
   DIR *d=opendir(task_dir);if(!d)continue;struct dirent *e;
   while((e=readdir(d)))if(e->d_name[0]!='.')sampler_line(out,pids[i],e->d_name,ms);
   closedir(d);
  }
  struct timespec pause={0,2000000};nanosleep(&pause,NULL);
 }
 fclose(out);_exit(0);
}
#endif
