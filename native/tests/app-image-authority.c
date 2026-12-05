/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#define MP_APP_STORE "/tmp/mp-app-image-authority-fixture"
#define main appctl_program_main
#include "apps/platform/appctl.c"
#undef main
#include <assert.h>

static unsigned controls;
static void record_write(const char *name,const char *body)
{int fd=open(name,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);assert(fd>=0);assert(write(fd,body,strlen(body))==(ssize_t)strlen(body)&&!close(fd));}
static void reject_record(const char *name)
{
 pid_t child=fork();assert(child>=0);
 if(!child){json_object *o=read_json_fd(open(name,O_RDONLY|O_CLOEXEC|O_NONBLOCK),name,1);json_object_put(o);_exit(0);}
 int status;assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==1);controls++;
}
int main(void)
{
 assert(geteuid()==0);assert(!mkdir(STORE,0700));char file[4096],other[4096];
 path(file,STORE "/record");path(other,STORE "/other");record_write(file,"{\"value\":1}");
 int pinned=open(file,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);assert(pinned>=0);
 assert(!rename(file,other));record_write(file,"{\"value\":2}");
 json_object *o=read_json_fd(pinned,file,1);assert(json_object_get_int(field(o,"value",json_type_int,1))==1);json_object_put(o);controls++;
 assert(!chmod(file,0660));reject_record(file);assert(!chmod(file,0600));
 assert(!chown(file,2000,2000));reject_record(file);assert(!chown(file,0,0));
 char link[4096];path(link,STORE "/link");assert(!linkat(AT_FDCWD,file,AT_FDCWD,link,0));reject_record(file);assert(!unlink(link));
 assert(!unlink(file));record_write(file,"{\"value\":1,\"value\":2}");reject_record(file);assert(!unlink(file));
 assert(!mkfifo(file,0600));reject_record(file);assert(!unlink(file)&&!unlink(other));
 directory(STORE "/installed/org.example.image/1.0.0",0755);
 json_object *m=json_tokener_parse("{\"id\":\"org.example.image\",\"version\":\"1.0.0\"}");
 json_object *record=json_tokener_parse("{\"id\":\"org.example.image\",\"version\":\"1.0.0\",\"root\":\"" STORE "/installed/org.example.image/1.0.0\"}");
 assert(m&&record);int root=installed_image_root(record,m,"org.example.image");assert(root>=0&&!close(root));controls++;
 json_object_object_add(record,"id",json_object_new_string("org.example.other"));
 assert(installed_image_root(record,m,"org.example.image")==-1&&errno==ESTALE);controls++;
 json_object_object_add(record,"id",json_object_new_string("org.example.image"));
 json_object_object_add(record,"root",json_object_new_string("/tmp/other"));
 assert(installed_image_root(record,m,"org.example.image")==-1&&errno==ESTALE);controls++;
 json_object_object_add(record,"root",json_object_new_string(STORE "/installed/org.example.image/1.0.0"));
 json_object_object_add(record,"version",json_object_new_string("2.0.0"));
 assert(installed_image_root(record,m,"org.example.image")==-1&&errno==ESTALE);controls++;
 json_object_object_add(record,"version",json_object_new_string("1.0.0"));
 assert(!chmod(STORE "/installed",0775));assert(installed_image_root(record,m,"org.example.image")==-1&&errno==EACCES);controls++;
 assert(!chmod(STORE "/installed",0755)&&!chown(STORE "/installed",2000,2000));
 assert(installed_image_root(record,m,"org.example.image")==-1&&errno==EACCES);controls++;
 assert(!chown(STORE "/installed",0,0));
 assert(!rename(STORE "/installed/org.example.image/1.0.0",STORE "/installed/org.example.image/actual"));
 assert(!symlink("actual",STORE "/installed/org.example.image/1.0.0"));
 assert(installed_image_root(record,m,"org.example.image")==-1);controls++;
 assert(!unlink(STORE "/installed/org.example.image/1.0.0")&&!rmdir(STORE "/installed/org.example.image/actual"));
 assert(!rmdir(STORE "/installed/org.example.image")&&!rmdir(STORE "/installed")&&!rmdir(STORE));
 json_object_put(m);json_object_put(record);
 printf("PASS actual Appctl authority: %u pinned-record/ownership/link/JSON/generation/ancestry controls. Isolated fixture, not native installation.\n",controls);return 0;
}
