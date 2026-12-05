/* SPDX-License-Identifier: GPL-2.0-only
 * Private producer ownership/WAL helpers. Included after cleanup_job, before
 * mp_image_prepare. No client-supplied record/path reaches these operations. */
#define IMAGE_RECORD_MAGIC 0x4d504952u
#define IMAGE_JOB_PREFIX "minpocket-image-"
#define IMAGE_JOB_LIMIT 64u
struct image_record {
 uint32_t magic,version,roots,reserved;
 int32_t controller,worker;
 uint64_t controller_start,worker_start;
 char boot[40],nonce[8];
};
static int image_boot_identity(char out[40])
{
 memset(out,0,40);int fd=open("/proc/sys/kernel/random/boot_id",O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
 if(fd<0)return -1;
 ssize_t n=read(fd,out,39);int e=errno;close(fd);
 if(n!=37||out[36]!='\n'){errno=n<0?e:EBADMSG;return -1;}out[36]=0;
 for(unsigned i=0;i<36;i++) {
  if(i==8||i==13||i==18||i==23){if(out[i]=='-')continue;}
  else if(strchr("0123456789abcdef",out[i]))continue;
  errno=EBADMSG;return -1;
 }
 return 0;
}
static int image_process_birth(pid_t pid,uint64_t *birth,int *exited)
{
 char path[64],body[4096];*birth=0;*exited=1;
 if(pid<=1){errno=EINVAL;return -1;}
 snprintf(path,sizeof path,"/proc/%ld/stat",(long)pid);
 int fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
 if(fd<0)return errno==ENOENT||errno==ESRCH?0:-1;
 ssize_t n=read(fd,body,sizeof body-1);int e=errno;close(fd);
 if(n<=0||n>=(ssize_t)sizeof body-1){errno=n<0?e:EBADMSG;return -1;}body[n]=0;
 char *end=strrchr(body,')');
 if(!end||end[1]!=' '){errno=EBADMSG;return -1;}
 char *save=NULL,*part=strtok_r(end+2," ",&save);
 for(unsigned field=3;field<=22;field++) {
  if(!part){errno=EBADMSG;return -1;}
  if(field==3)*exited=part[0]=='Z'||part[0]=='X';
  if(field==22) {
   char *last=NULL;errno=0;unsigned long long value=strtoull(part,&last,10);
   if(errno||!value||!last||*last||part[0]<'0'||part[0]>'9'){errno=EBADMSG;return -1;}
   *birth=value;
  }
  part=strtok_r(NULL," ",&save);
 }
 return 0;
}
static int image_record_valid(const struct image_record *r,const char *nonce)
{
 if(r->magic!=IMAGE_RECORD_MAGIC||r->version!=1||r->reserved||!r->roots||r->roots>MP_RUNTIME_IMAGE_ROOTS||
    r->controller<=1||!r->controller_start||r->worker<0||r->worker==1||r->worker==r->controller||
    ((!r->worker)!=(!r->worker_start))||strnlen(r->nonce,sizeof r->nonce)!=6||r->nonce[7]||
    strspn(r->nonce,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=6||
    strcmp(r->nonce,nonce)||strnlen(r->boot,sizeof r->boot)!=36||r->boot[37]||r->boot[38]||r->boot[39]){errno=EBADMSG;return -1;}
 return 0;
}
static int image_record_write(int dir,const struct image_record *r)
{
 int fd=openat(dir,"record.new",O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
 if(fd<0)return -1;
 ssize_t n=write(fd,r,sizeof *r);int error=n==sizeof *r?0:n<0?errno:EIO;
 if(close(fd)&&!error)error=errno;
 if(!error&&renameat(dir,"record.new",dir,"record"))error=errno;
 if(error){unlinkat(dir,"record.new",0);errno=error;return -1;}return 0;
}
static int image_private_stat(int fd,mode_t type,mode_t mode,off_t size)
{
 struct stat s;if(fstat(fd,&s))return -1;
 if((s.st_mode&S_IFMT)!=type||s.st_uid||s.st_gid||(s.st_mode&07777)!=mode||
    (type==S_IFREG&&(s.st_nlink!=1||s.st_size!=size))){errno=EACCES;return -1;}
 return 0;
}
static int image_record_begin(struct image_job *job,unsigned roots,struct image_record *r)
{
 memset(r,0,sizeof *r);r->magic=IMAGE_RECORD_MAGIC;r->version=1;r->roots=roots;r->controller=getpid();
 int exited=0;
 if(image_private_stat(job->dir,S_IFDIR,0700,0)||image_boot_identity(r->boot)||
    image_process_birth(getpid(),&r->controller_start,&exited)||exited){if(!errno)errno=ECHILD;return -1;}
 const char *nonce=strrchr(job->directory,'-');if(!nonce||copy_text(r->nonce,sizeof r->nonce,nonce+1)||image_record_valid(r,nonce+1))return -1;
 job->lease=openat(job->dir,"lease",O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
 if(job->lease<0||flock(job->lease,LOCK_EX|LOCK_NB)||image_private_stat(job->lease,S_IFREG,0600,0))return -1;
 return image_record_write(job->dir,r);
}
static int image_record_read(int dir,const char *nonce,struct image_record *r)
{
 memset(r,0,sizeof *r);int fd=openat(dir,"record",O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC);
 if(fd<0)return -1;
 int error=image_private_stat(fd,S_IFREG,0600,sizeof *r)?errno:0;
 if(!error&&pread(fd,r,sizeof *r,0)!=sizeof *r)error=errno?errno:EIO;
 close(fd);if(error){errno=error;return -1;}
 return image_record_valid(r,nonce);
}
static int image_owners_dead(const struct image_record *r)
{
 char boot[40];if(image_boot_identity(boot))return -1;
 if(strcmp(boot,r->boot)){errno=ESTALE;return -1;}
 uint64_t birth;int exited;
 if(image_process_birth(r->controller,&birth,&exited))return -1;
 if(birth==r->controller_start&&!exited){errno=EBUSY;return -1;}
 if(r->worker) {
  if(image_process_birth(r->worker,&birth,&exited))return -1;
  if(birth==r->worker_start&&!exited){errno=EBUSY;return -1;}
 }
 return 0;
}
/* Reject unknown entries before any kernel mutation. A stale record.new is
 * harmless only when its original owners are dead and its identity is safe. */
static int image_job_entries(int dir,unsigned roots)
{
 int copy=openat(dir,".",O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(copy<0)return -1;
 DIR *entries=fdopendir(copy);if(!entries){int e=errno;close(copy);errno=e;return -1;}
 struct dirent *item;int error=0;unsigned count=0;
 errno=0;
 while((item=readdir(entries))) {
  const char *name=item->d_name;if(!strcmp(name,".")||!strcmp(name,".."))continue;
  if(++count>3+2*MP_RUNTIME_IMAGE_ROOTS+1){error=E2BIG;break;}
  mode_t kind=0;dev_t device=0;
  if(!strcmp(name,"record")||!strcmp(name,"record.new")||!strcmp(name,"lease"))kind=S_IFREG;
  else if(!strcmp(name,"control")){kind=S_IFCHR;device=makedev(10,236);}
  else for(unsigned i=0;i<roots;i++) {
   char expected[32];snprintf(expected,sizeof expected,"block-%u",i);
   if(!strcmp(expected,name)){kind=S_IFBLK;break;}
   snprintf(expected,sizeof expected,"mount-%u",i);if(!strcmp(expected,name)){kind=S_IFDIR;break;}
  }
  struct stat st;
  if(!kind){error=EBADMSG;break;}
  if(fstatat(dir,name,&st,AT_SYMLINK_NOFOLLOW)){error=errno;break;}
  mode_t mode=kind==S_IFDIR?0700:0600;
  if((st.st_mode&S_IFMT)!=kind||st.st_uid||st.st_gid||(st.st_mode&07777)!=mode||
     (kind!=S_IFDIR&&st.st_nlink!=1)||(kind==S_IFCHR&&st.st_rdev!=device)){error=EACCES;break;}
  errno=0;
 }
 if(!error&&errno)error=errno;
 closedir(entries);if(error){errno=error;return -1;}return 0;
}
static int image_recover_one(int run,const char *name,int *busy)
{
 *busy=0;struct image_job job={.control=-1,.dir=-1,.lease=-1};int error=0,result=-1;
 const char *nonce=name+sizeof IMAGE_JOB_PREFIX-1;
 if(strlen(nonce)!=6||strspn(nonce,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=6){errno=EBADMSG;return -1;}
 job.dir=openat(run,name,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
 if(job.dir<0)return errno==ENOENT?0:-1;
 if(image_private_stat(job.dir,S_IFDIR,0700,0)){error=errno;goto out;}
 job.lease=openat(job.dir,"lease",O_RDWR|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
 if(job.lease<0||image_private_stat(job.lease,S_IFREG,0600,0)){error=errno;goto out;}
 if(flock(job.lease,LOCK_EX|LOCK_NB)) {
  if(errno==EWOULDBLOCK){*busy=1;result=0;}else error=errno;
  goto out;
 }
 struct image_record record;
 if(image_record_read(job.dir,nonce,&record)){error=errno;goto out;}
 if(image_owners_dead(&record)) {
  if(errno==EBUSY){*busy=1;result=0;}else error=errno;
  goto out;
 }
 if(image_job_entries(job.dir,record.roots)){error=errno;goto out;}
 for(unsigned i=0;i<record.roots;i++) {
  snprintf(job.names[i],sizeof job.names[i],"mp-image-%ld-%s-%u",(long)record.controller,nonce,i);
  snprintf(job.uuids[i],sizeof job.uuids[i],"minpocket-image:%ld:%s:%u",(long)record.controller,nonce,i);
 }
 /* Normal cleanup can die after unlinking control but before the record.
  * Recreate only this exact protected private control node if absent. */
 if(mknodat(job.dir,"control",S_IFCHR|0600,makedev(10,236))&&errno!=EEXIST){error=errno;goto out;}
 job.control=openat(job.dir,"control",O_RDWR|O_NOFOLLOW|O_CLOEXEC);
 struct stat ctl;
 if(job.control<0||fstat(job.control,&ctl)||!S_ISCHR(ctl.st_mode)||ctl.st_rdev!=makedev(10,236)||ctl.st_uid||ctl.st_gid||
    (ctl.st_mode&07777)!=0600||ctl.st_nlink!=1){error=errno?errno:EACCES;goto out;}
 /* Preflight all UUIDs before removing any mapping. */
 for(unsigned i=0;i<record.roots;i++) {
  unsigned char buffer[DM_BYTES] __attribute__((aligned(8)));struct dm_ioctl *io=request(buffer,&job,i);
  if(ioctl(job.control,DM_DEV_STATUS,io)){if(errno==ENXIO)continue;error=errno;goto out;}
  if(strcmp(io->uuid,job.uuids[i])){error=ESTALE;goto out;}
  char block[32];snprintf(block,sizeof block,"block-%u",i);struct stat node;
  if(fstatat(job.dir,block,&node,AT_SYMLINK_NOFOLLOW)) {
   if(errno!=ENOENT){error=errno;goto out;}
  }else if(!S_ISBLK(node.st_mode)||node.st_rdev!=(dev_t)io->dev){error=ESTALE;goto out;}
 }
 snprintf(job.directory,sizeof job.directory,"/run/%s",name);
 if(cleanup_job(&job,record.roots,1)){error=errno;goto out;}
 result=1;
out:
 if(job.control>=0)close(job.control);
 if(job.dir>=0)close(job.dir);
 if(job.lease>=0)close(job.lease);
 if(error){errno=error;return -1;}return result;
}
int mp_image_recover(unsigned *recovered,unsigned *busy)
{
 if(recovered)*recovered=0;
 if(busy)*busy=0;
 if(geteuid()!=0){errno=EPERM;return -1;}
 int run=open("/run",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(run<0)return -1;
 struct stat st;if(fstat(run,&st)||st.st_uid||st.st_gid||(st.st_mode&0022)) {
  int error=errno?errno:EACCES;close(run);errno=error;return -1;
 }
 DIR *entries=fdopendir(run);if(!entries){int e=errno;close(run);errno=e;return -1;}
 int error=0;unsigned count=0,candidates=0;uint64_t deadline=milliseconds()+IMAGE_WORK_MS;struct dirent *item;
 errno=0;
 while((item=readdir(entries))) {
  if(++count>4096||milliseconds()>=deadline){if(!error)error=E2BIG;break;}
  if(strncmp(item->d_name,IMAGE_JOB_PREFIX,sizeof IMAGE_JOB_PREFIX-1))continue;
  if(++candidates>IMAGE_JOB_LIMIT){if(!error)error=E2BIG;break;}
  int live=0,result=image_recover_one(run,item->d_name,&live);
  if(result<0&&!error)error=errno;
  if(result>0&&recovered)(*recovered)++;
  if(live&&busy)(*busy)++;
  errno=0;
 }
 if(!error&&errno)error=errno;
 closedir(entries);if(error){errno=error;return -1;}return 0;
}
