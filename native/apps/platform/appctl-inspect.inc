/* SPDX-License-Identifier: GPL-2.0-only */
/* T046: bounded pre-install inspection, pending-install report and reviewed installation.
 * Included by appctl.c. Archives in user storage are opened with the application account's file permissions
 * (setfsuid/setfsgid 2000) and are read only through that descriptor afterwards, so a request cannot make root
 * read a file the requesting app could not read, and swapping the path later cannot change what is installed. */
#include <sys/fsuid.h>
#ifndef MP_PENDING_APPS_DIR
#define MP_PENDING_APPS_DIR MP_DATA_ROOT "/Apps"
#endif
#ifndef MP_PENDING_PACKS_DIR
#define MP_PENDING_PACKS_DIR MP_DATA_ROOT MP_DATA_SYSTEM "/RuntimePacks"
#endif
#ifndef MP_PENDING_REPORT
#define MP_PENDING_REPORT "/run/minpocket-pending-apps"
#endif
#define PENDING_MAX 16
#define INSPECT_MISSING_MAX 8
static int open_as_app(const char *name)
{
 (void)setfsgid(APP_UID);(void)setfsuid(APP_UID);
 int fd=open(name,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK),error=errno;
 (void)setfsuid(0);(void)setfsgid(0);
 struct stat st;if(fd>=0&&(fstat(fd,&st)||!S_ISREG(st.st_mode))){close(fd);fd=-1;error=EINVAL;}
 if(fd>=0){int flags=fcntl(fd,F_GETFL);if(flags<0||fcntl(fd,F_SETFL,flags&~O_NONBLOCK)){close(fd);fd=-1;error=EIO;}}
 errno=error;return fd;
}
static void hash_fd(int fd,char out[65])
{
 static unsigned char buffer[65536];mbedtls_sha256_context hash;mbedtls_sha256_init(&hash);if(mbedtls_sha256_starts(&hash,0))fail("SHA-256 init");
 for(off_t at=0;;){ssize_t n=pread(fd,buffer,sizeof buffer,at);if(n<0&&errno==EINTR)continue;if(n<0)fail("Read archive");if(!n)break;if(mbedtls_sha256_update(&hash,buffer,(size_t)n))fail("SHA-256 update");at+=n;}
 unsigned char digest[32];if(mbedtls_sha256_finish(&hash,digest))fail("SHA-256 finish");mbedtls_sha256_free(&hash);for(unsigned i=0;i<32;i++)snprintf(out+2*i,3,"%02x",digest[i]);
}
/* libarchive opens the inode behind the descriptor through its /proc magic link: no path is resolved again. */
static struct archive *open_archive_fd(int fd)
{
 char proc[64];snprintf(proc,sizeof proc,"/proc/self/fd/%d",fd);
 struct archive *a=archive_read_new();archive_read_support_format_zip(a);archive_read_support_filter_none(a);
 if(archive_read_open_filename(a,proc,65536)!=ARCHIVE_OK)fail("Open ZIP: %s",archive_error_string(a));
 return a;
}
/* The root metadata file of an archive (manifest.json or runtime.json), at most 64 KiB. */
static json_object *archive_metadata(int fd,const char *wanted)
{
 struct archive *a=open_archive_fd(fd);
 struct archive_entry *entry;char *body=NULL;size_t size=0;
 while(archive_read_next_header(a,&entry)==ARCHIVE_OK){
  const char *name=archive_entry_pathname(entry);if(!name||strcmp(name,wanted))continue;
  la_int64_t declared=archive_entry_size(entry);
  if(archive_entry_filetype(entry)!=AE_IFREG||declared<2||declared>65536)fail("Invalid %s",wanted);
  body=malloc((size_t)declared);if(!body)fail("Out of memory");
  const void *block;size_t length;la_int64_t offset;int rc;
  while((rc=archive_read_data_block(a,&block,&length,&offset))==ARCHIVE_OK){if(offset<0||(uint64_t)offset!=size||length>(size_t)declared-size)fail("Read %s",wanted);memcpy(body+size,block,length);size+=length;}
  if(rc!=ARCHIVE_EOF||size!=(size_t)declared)fail("Read %s",wanted);
  break;
 }
 archive_read_free(a);if(!body)fail("Archive has no %s at its root",wanted);
 int memory=memfd_create("minpocket-metadata",MFD_CLOEXEC);if(memory<0)fail("Metadata buffer");
 full_write(memory,body,(size_t)size);free(body);if(lseek(memory,0,SEEK_SET))fail("Metadata buffer");
 return read_json_fd(memory,wanted,0);
}
struct inspect_missing {char id[48],minimum[72],pack[256];};
struct inspect_result {
 int runtime;char id[48],name[80],version[72],kind[16],state[16],installed[72],sha256[65];
 uint64_t archive_bytes,expanded_bytes,free_bytes;unsigned missing_count;struct inspect_missing missing[INSPECT_MISSING_MAX];
};
/* The newest pack in RuntimePacks that supplies ID at or above MINIMUM. */
static void inspect_pack(const char *id,const char *minimum,char *pack,size_t size)
{
 snprintf(pack,size,"-");DIR *d=opendir(MP_PENDING_PACKS_DIR);if(!d)return;struct dirent *e;char best[72]="";unsigned seen=0;
 while((e=readdir(d))&&seen<PENDING_MAX){
  size_t n=strlen(e->d_name);if(n<9||n>200||strcmp(e->d_name+n-8,".runtime")||e->d_name[0]=='.')continue;seen++;
  char file[4096];path(file,MP_PENDING_PACKS_DIR "/%s",e->d_name);
  pid_t child;int link[2];if(pipe2(link,O_CLOEXEC))continue;child=fork();if(child<0){close(link[0]);close(link[1]);continue;}
  if(!child){ /* fail() exits: inspect each pack in its own process */
   close(link[0]);int null=open("/dev/null",O_WRONLY|O_CLOEXEC);if(null>=0)dup2(null,2);
   int fd=open_as_app(file);if(fd<0)_exit(1);json_object *r=archive_metadata(fd,"runtime.json");
   const char *rid=string(r,"id",1),*release=string(r,"release",1);
   if(strcmp(rid,id)||!token(release,64)||json_object_get_int(field(r,"abi",json_type_int,1))!=1)_exit(1);
   full_write(link[1],release,strlen(release));_exit(0);
  }
  close(link[1]);char release[72]={0};ssize_t got=read(link[0],release,sizeof release-1);close(link[0]);
  int status=0;while(waitpid(child,&status,0)<0&&errno==EINTR){}
  if(!WIFEXITED(status)||WEXITSTATUS(status)||got<=0)continue;release[got]=0;
  if(minimum&&strverscmp(release,minimum)<0)continue;
  if(!best[0]||strverscmp(release,best)>0){snprintf(best,sizeof best,"%s",release);snprintf(pack,size,"%s",e->d_name);}
 }
 closedir(d);
}
static void inspect_archive(int fd,struct inspect_result *r)
{
 memset(r,0,sizeof *r);struct stat st;if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<0||(uint64_t)st.st_size>MAX_EXPANDED)fail("Invalid application archive");
 r->archive_bytes=(uint64_t)st.st_size;hash_fd(fd,r->sha256);
 char proc[64];snprintf(proc,sizeof proc,"/proc/self/fd/%d",fd);r->expanded_bytes=zip_extract(proc,NULL,0);
 json_object *m=NULL;
 /* An archive is a runtime pack when it has runtime.json and no manifest.json. */
 struct archive *a=open_archive_fd(fd);
 struct archive_entry *entry;int has_manifest=0,has_runtime=0;
 while(archive_read_next_header(a,&entry)==ARCHIVE_OK){const char *name=archive_entry_pathname(entry);if(name&&!strcmp(name,"manifest.json"))has_manifest=1;if(name&&!strcmp(name,"runtime.json"))has_runtime=1;}
 archive_read_free(a);
 r->runtime=!has_manifest&&has_runtime;m=archive_metadata(fd,r->runtime?"runtime.json":"manifest.json");
 keys(m,r->runtime?"|format||id||abi||release||requires||commands||libraries|":"|format||id||name||version||target||kind||icon||banner||entry||requires||background||integration||restart||activation||color||extensions||runtime_minimums||startup_cache||runtime_images||modules||worker|");
 if(json_object_get_int(field(m,"format",json_type_int,1))!=1)fail("Unsupported manifest format");
 const char *id=string(m,"id",1);if(!token(id,40)||strlen(id)<3)fail("Invalid or reserved ID");
 snprintf(r->id,sizeof r->id,"%s",id);
 if(r->runtime){
  if(json_object_get_int(field(m,"abi",json_type_int,1))!=1||!token(string(m,"release",1),64))fail("Unsupported runtime ABI/release");
  snprintf(r->version,sizeof r->version,"%s",string(m,"release",1));snprintf(r->name,sizeof r->name,"%s",id);snprintf(r->kind,sizeof r->kind,"runtime");
 }else{
  const char *name=string(m,"name",1),*version=string(m,"version",1),*kind=string(m,"kind",1);
  if(!*name||strlen(name)>79||strpbrk(name,"\r\n")||!version_string(version))fail("Invalid app name/version");
  for(const char *c=name;*c;c++)if((unsigned char)*c<32)fail("Invalid app name");
  if(strcmp(string(m,"target",1),"minpocket-aarch64-musl-v1"))fail("Unsupported CPU/libc target");
  if(strcmp(kind,"cli")&&strcmp(kind,"service")&&strcmp(kind,"ui")&&strcmp(kind,"emulator"))fail("Unsupported application kind");
  snprintf(r->name,sizeof r->name,"%s",name);snprintf(r->version,sizeof r->version,"%s",version);snprintf(r->kind,sizeof r->kind,"%s",kind);
 }
 char registry[4096];path(registry,STORE "/registry/%s%s.json",r->runtime?"runtime-":"app-",id);
 if(r->runtime&&(!strcmp(id,"base")||os_runtime(id)))snprintf(r->state,sizeof r->state,"system");
 else if(access(registry,F_OK))snprintf(r->state,sizeof r->state,"new");
 else{
  json_object *current=read_json(registry);snprintf(r->installed,sizeof r->installed,"%s",string(current,"version",1));json_object_put(current);
  int order=strverscmp(r->version,r->installed);snprintf(r->state,sizeof r->state,"%s",order>0?"update":order<0?"older":"installed");
 }
 json_object *requires=field(m,"requires",json_type_object,!r->runtime),*minimums=r->runtime?NULL:field(m,"runtime_minimums",json_type_object,0);
 if(requires){
  json_object_object_foreach(requires,dep,abi){
   if(!token(dep,40)||!json_object_is_type(abi,json_type_int)||json_object_get_int(abi)!=1)fail("Invalid runtime requirement");
   if(!strcmp(dep,"base"))continue;
   const char *minimum=minimums?string(minimums,dep,0):NULL;if(minimum&&!token(minimum,64))fail("Invalid runtime minimum for %s",dep);
   char record[4096];path(record,STORE "/registry/runtime-%s.json",dep);int satisfied=0;
   if(!access(record,F_OK)){json_object *have=read_json(record);satisfied=!minimum||strverscmp(string(have,"version",1),minimum)>=0;json_object_put(have);}
   if(satisfied)continue;
   if(r->missing_count==INSPECT_MISSING_MAX)fail("Too many missing runtimes");
   struct inspect_missing *x=&r->missing[r->missing_count++];
   snprintf(x->id,sizeof x->id,"%s",dep);snprintf(x->minimum,sizeof x->minimum,"%s",minimum?minimum:"-");inspect_pack(dep,minimum,x->pack,sizeof x->pack);
  }
 }
 struct statvfs fs;r->free_bytes=statvfs(STORE,&fs)?0:(uint64_t)fs.f_bavail*fs.f_frsize;
 json_object_put(m);
}
static void inspect_print(FILE *out,const char *file,const struct inspect_result *r)
{
 fprintf(out,"file=%s\nsha256=%s\npackage=%s\nid=%s\nname=%s\nversion=%s\nkind=%s\nstate=%s\ninstalled=%s\narchive_bytes=%llu\nexpanded_bytes=%llu\nfree_bytes=%llu\n",
  file,r->sha256,r->runtime?"runtime":"app",r->id,r->name,r->version,r->kind,r->state,r->installed[0]?r->installed:"-",
  (unsigned long long)r->archive_bytes,(unsigned long long)r->expanded_bytes,(unsigned long long)r->free_bytes);
 for(unsigned i=0;i<r->missing_count;i++)fprintf(out,"missing=%s %s %s\n",r->missing[i].id,r->missing[i].minimum,r->missing[i].pack);
}
/* One block per archive. A failing archive (fail() exits) still produces a block with state=invalid and the
 * first error line; nothing an archive contains reaches the report unchecked. */
static void inspect_block(FILE *out,const char *file,const char *shown)
{
 int out_pipe[2],err_pipe[2];if(pipe2(out_pipe,O_CLOEXEC)||pipe2(err_pipe,O_CLOEXEC))fail("Inspection pipe");
 fflush(out);pid_t child=fork();if(child<0)fail("Start inspection");
 if(!child){
  close(out_pipe[0]);close(err_pipe[0]);dup2(err_pipe[1],2);
  int fd=open_as_app(file);if(fd<0)fail("Cannot read the archive: %s",strerror(errno));
  struct inspect_result r;inspect_archive(fd,&r);FILE *f=fdopen(out_pipe[1],"w");if(!f)_exit(1);inspect_print(f,shown,&r);fclose(f);_exit(0);
 }
 close(out_pipe[1]);close(err_pipe[1]);
 static char text[16384],error[512];size_t used=0,errors=0;ssize_t n;
 while((n=read(out_pipe[0],text+used,sizeof text-1-used))>0)used+=(size_t)n;close(out_pipe[0]);
 while((n=read(err_pipe[0],error+errors,sizeof error-1-errors))>0)errors+=(size_t)n;close(err_pipe[0]);
 text[used]=0;error[errors]=0;int status=0;while(waitpid(child,&status,0)<0&&errno==EINTR){}
 if(WIFEXITED(status)&&!WEXITSTATUS(status)&&used){fputs(text,out);return;}
 char *line=error;if(!strncmp(line,"MinPocket: ",11))line+=11;line[strcspn(line,"\r\n")]=0;
 for(char *c=line;*c;c++)if((unsigned char)*c<32||*c==127)*c=' ';
 fprintf(out,"file=%s\nstate=invalid\nerror=%s\n",shown,*line?line:"Unreadable archive");
}
static int pending_names_compare(const void *a,const void *b){return strcmp(*(char *const *)a,*(char *const *)b);}
/* The .app files in Data/Apps that are not installed at the same or a newer version, sorted by name. */
static void pending_report(void)
{
 /* Hashing copied archives must not compete with the foreground: idle CPU and I/O priority. */
 (void)setpriority(PRIO_PROCESS,0,19);(void)syscall(SYS_ioprio_set,1,0,(3<<13));
 static char text[PENDING_MAX*2048];FILE *out=fmemopen(text,sizeof text,"w");if(!out)fail("Pending report buffer");
 fprintf(out,"format=1\n");
 DIR *d=opendir(MP_PENDING_APPS_DIR);char *names[PENDING_MAX];unsigned count=0;
 if(d){struct dirent *e;while((e=readdir(d))&&count<PENDING_MAX){size_t n=strlen(e->d_name);if(n<5||n>120||e->d_name[0]=='.'||strcmp(e->d_name+n-4,".app")||strpbrk(e->d_name,"\r\n"))continue;names[count++]=strdup(e->d_name);}closedir(d);}
 qsort(names,count,sizeof *names,pending_names_compare);
 for(unsigned i=0;i<count;i++){
  char file[4096],block[8192];path(file,MP_PENDING_APPS_DIR "/%s",names[i]);
  FILE *one=fmemopen(block,sizeof block,"w");if(!one)fail("Pending block buffer");inspect_block(one,file,names[i]);fclose(one);
  if(strstr(block,"\nstate=installed\n")||strstr(block,"\nstate=older\n")||strstr(block,"\npackage=runtime\n")){free(names[i]);continue;}
  fprintf(out,"\n%s",block);free(names[i]);
 }
 if(fclose(out))fail("Pending report too large");
 char temp[4096];path(temp,"%s.tmp-%ld",MP_PENDING_REPORT,(long)getpid());
 int fd=open(temp,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0644);if(fd<0)fail("Pending report");
 full_write(fd,text,strlen(text));if(close(fd)||rename(temp,MP_PENDING_REPORT))fail("Publish pending report");
}
/* A reviewed request: the session showed FILE's inspection and the user accepted. Install the offline packs
 * that supply its missing runtimes, then the archive itself only if its content still has the reviewed digest. */
static void install_checked(const char *file,const char *sha256)
{
 if(strlen(sha256)!=64||strspn(sha256,"0123456789abcdef")!=64)fail("Invalid reviewed digest");
 int fd=open_as_app(file);if(fd<0)fail("Cannot read the archive: %s",strerror(errno));
 struct inspect_result r;inspect_archive(fd,&r);
 if(strcmp(r.sha256,sha256))fail("The archive changed after it was reviewed");
 if(!strcmp(r.state,"system"))fail("Runtime %s is provided by the OS system image",r.id);
 for(unsigned i=0;i<r.missing_count;i++){
  if(!strcmp(r.missing[i].pack,"-"))fail("Install %s %s or newer first",r.missing[i].id,r.missing[i].minimum);
  char pack[4096];path(pack,MP_PENDING_PACKS_DIR "/%s",r.missing[i].pack);
  source_fd=open_as_app(pack);if(source_fd<0)fail("Cannot read runtime pack %s",r.missing[i].pack);
  expected_sha256[0]=0;install(pack,1);close(source_fd);source_fd=-1;
 }
 source_fd=fd;snprintf(expected_sha256,sizeof expected_sha256,"%s",sha256);install(file,r.runtime);
 close(fd);source_fd=-1;expected_sha256[0]=0;
}
