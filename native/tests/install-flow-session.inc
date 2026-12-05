/* SPDX-License-Identifier: GPL-2.0-only */
/* T046 install flow in the session: pending cards, the review dialog, app install requests and their replies.
 * Included by tests/session.c; appctl children are recorded by session_fixture_spawn. */
_Static_assert(MP_SYSTEM_INSTALL_REQUEST==18,"Python, Lua and Rust bindings pin INSTALL_REQUEST to 18");
static struct mp_packet install_fixture_reply(int fd)
{
 for(;;){struct mp_packet p={0};assert(recv(fd,&p,sizeof p,MSG_DONTWAIT)>=(ssize_t)MP_PACKET_HEADER);if(p.type==MP_APP_SYSTEM_REPLY)return p;}
}
static int install_fixture_quiet(int fd)
{
 struct mp_packet p;ssize_t n;while((n=recv(fd,&p,sizeof p,MSG_DONTWAIT))>0)if(p.type==MP_APP_SYSTEM_REPLY)return 0;return 1;
}
static void install_fixture_write(const char *name,const char *text)
{FILE *f=fopen(name,"w");assert(f&&fputs(text,f)>=0&&!fclose(f));}
static void install_fixture_request(struct mp_session *m,unsigned slot,const char *path)
{request(m,slot,MP_SYSTEM_INSTALL_REQUEST,0,path);}
static const char install_fixture_sha[]="0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
static void install_fixture_review(const char *state,const char *missing)
{
 char text[2048];snprintf(text,sizeof text,"file=Tool.app\nsha256=%s\npackage=app\nid=org.example.tool\nname=Example Tool\n"
  "version=1.2.0\nkind=ui\nstate=%s\ninstalled=1.1.0\narchive_bytes=1048576\nexpanded_bytes=3145728\nfree_bytes=1073741824\n%s",
  install_fixture_sha,state,missing);
 install_fixture_write(MP_INSTALL_REVIEW_FILE,text);
}
static void install_flow_test(void)
{
 struct mp_session *m=calloc(1,sizeof *m);int first[2],second[2];
 assert(m&&!socketpair(AF_UNIX,SOCK_SEQPACKET,0,first)&&!socketpair(AF_UNIX,SOCK_SEQPACKET,0,second));
 m->count=3;m->foreground=1;
 m->apps[1].fd=first[0];m->apps[1].pid=101;m->apps[1].ready=1;m->apps[1].descriptor.id="org.example.files";
 m->apps[2].fd=second[0];m->apps[2].pid=102;m->apps[2].ready=1;m->apps[2].descriptor.id="org.example.other";
 m->packages_ready=1;m->services=(struct mp_services *)&m->install; /* never dereferenced by this flow */
 m->bootstrap.initialized=1;m->bootstrap.general_ok=1;m->packages.generation=1;
 install_init(m);install_fixture_spawn=1;install_fixture_spawned=0;

 /* Paths outside user storage, traversal, hidden entries and other extensions are refused. */
 const char *refused[]={"/etc/shadow.app","/media/Data/../etc/x.app","/media/Data/.minpocket/x.app","/media/Data/Apps/tool.zip","relative.app"};
 for(unsigned i=0;i<5;i++){install_fixture_request(m,1,refused[i]);assert(install_fixture_reply(first[1]).a==EINVAL);}
 /* Only the foreground app may ask. */
 install_fixture_request(m,2,"/media/Data/Apps/Tool.app");assert(install_fixture_reply(second[1]).a==EACCES);
 assert(!install_fixture_spawned);

 /* Accepted request: inspect first, the reply waits for the decision and the installation. */
 install_fixture_request(m,1,"/media/Data/Apps/Tool.app");
 assert(install_fixture_quiet(first[1])&&install_fixture_spawned==1&&!strcmp(install_fixture_argv[1],"inspect")&&
        !strcmp(install_fixture_argv[2],"/media/Data/Apps/Tool.app"));
 install_fixture_request(m,1,"/media/Data/Apps/Tool.app");assert(install_fixture_reply(first[1]).a==EBUSY);
 install_fixture_review("update","");
 assert(mp_session_child(m,m->install.review_pid,0));
 assert(install_dialog_active(m)&&mp_session_text_active(m)&&m->install.confirm);
 assert(strstr(m->install.dialog.state.info_title,"Update Example Tool?")&&strstr(m->install.dialog.state.info_body,"1.1.0 to 1.2.0"));
 /* The dialog owns controller input: nothing reaches the requesting app. */
 struct mp_packet input;while(recv(first[1],&input,sizeof input,MSG_DONTWAIT)>0){} /* releases sent on opening */
 struct input_event key={.type=EV_KEY,.code=KEY_DOWN,.value=1};
 assert(mp_session_input_with_feedback(m,&key,0)==1);key.value=0;(void)mp_session_input_with_feedback(m,&key,0);
 while(recv(first[1],&input,sizeof input,MSG_DONTWAIT)>0)assert(input.type!=MP_APP_INPUT);
 m->install.dialog.state.choice=1;install_decide(m,mp_ui_dialog_key(&m->install.dialog,MP_UI_WORKSPACE_ACCEPT,200));
 assert(!install_dialog_active(m)&&install_fixture_spawned==2&&!strcmp(install_fixture_argv[1],"install-checked")&&
        !strcmp(install_fixture_argv[2],"/media/Data/Apps/Tool.app")&&!strcmp(install_fixture_argv[3],install_fixture_sha));
 assert(install_fixture_quiet(first[1]));
 assert(mp_session_child(m,m->install.install_pid,0));
 assert(!install_fixture_reply(first[1]).a&&m->install.scan_wanted);

 /* Declined review. */
 install_fixture_request(m,1,"/media/Data/Apps/Tool.app");install_fixture_review("new","");
 assert(mp_session_child(m,m->install.review_pid,0)&&install_dialog_active(m));
 install_decide(m,mp_ui_dialog_key(&m->install.dialog,MP_UI_WORKSPACE_BACK,300));
 assert(install_fixture_reply(first[1]).a==ECANCELED&&install_fixture_spawned==3);
 /* A missing runtime without an offline pack is shown, not installed. */
 install_fixture_request(m,1,"/media/Data/Apps/Tool.app");install_fixture_review("new","missing=python3.12 1.0.0 -\n");
 assert(mp_session_child(m,m->install.review_pid,0)&&install_dialog_active(m)&&!m->install.confirm);
 assert(strstr(m->install.dialog.state.info_body,"Missing: python3.12 1.0.0"));
 install_decide(m,mp_ui_dialog_key(&m->install.dialog,MP_UI_WORKSPACE_ACCEPT,400));
 assert(install_fixture_reply(first[1]).a==ENOENT&&install_fixture_spawned==4);
 /* A failed installation reports EIO and its reason as a toast. */
 install_fixture_request(m,1,"/media/Data/Apps/Tool.app");install_fixture_review("new","missing=python3.12 1.0.0 python.runtime\n");
 assert(mp_session_child(m,m->install.review_pid,0)&&m->install.confirm&&strstr(m->install.dialog.state.info_body,"Also installs python3.12"));
 m->install.dialog.state.choice=1;install_decide(m,mp_ui_dialog_key(&m->install.dialog,MP_UI_WORKSPACE_ACCEPT,500));
 install_fixture_write(MP_INSTALL_RESULT_FILE,"MinPocket: The archive changed after it was reviewed\n");
 unsigned toasts=m->notifications.count;
 assert(mp_session_child(m,m->install.install_pid,1<<8));
 assert(install_fixture_reply(first[1]).a==EIO&&m->notifications.count==toasts+1);
 /* The requester left before the decision: no reply to a stale process. */
 install_fixture_request(m,1,"/media/Data/Apps/Tool.app");install_fixture_review("new","");
 m->apps[1].pid=111;assert(mp_session_child(m,m->install.review_pid,0));
 install_decide(m,mp_ui_dialog_key(&m->install.dialog,MP_UI_WORKSPACE_BACK,600));
 assert(install_fixture_quiet(first[1])&&!m->install.requested);
 m->apps[1].pid=101;

 /* Pending cards: the Apps grid lists them after the installed apps and A opens the cached review. */
 install_fixture_write(MP_PENDING_APPS_FILE,"format=1\n\nfile=Tool.app\nsha256=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\npackage=app\n"
  "id=org.example.tool\nname=Example Tool\nversion=1.0.0\nkind=ui\nstate=new\ninstalled=-\narchive_bytes=10\nexpanded_bytes=20\nfree_bytes=1073741824\n"
  "\nfile=Broken.app\nstate=invalid\nerror=Archive has no manifest.json at its root\n");
 m->install.pending_pid=4242;assert(mp_session_child(m,4242,0)&&m->install.pending.count==2);
 char label[128];mp_review_card(&m->install.pending.items[1],label,sizeof label);assert(!strcmp(label,"Cannot install Broken.app"));
 m->foreground=0;unsigned selection=0;
 (void)mp_session_apps_key(m,&selection,0,0,1);
 assert(install_dialog_active(m)&&m->install.confirm&&!strcmp(m->install.path,"/media/Data/Apps/Tool.app")&&
        strstr(m->install.dialog.state.info_title,"Install Example Tool?"));
 m->install.dialog.state.choice=1;install_decide(m,mp_ui_dialog_key(&m->install.dialog,MP_UI_WORKSPACE_ACCEPT,700));
 assert(!strcmp(install_fixture_argv[1],"install-checked")&&!strcmp(install_fixture_argv[3],install_fixture_sha));
 assert(mp_session_child(m,m->install.install_pid,0)&&install_fixture_quiet(first[1]));
 (void)mp_session_apps_key(m,&selection,1,0,0);assert(selection==1);
 (void)mp_session_apps_key(m,&selection,0,0,1);
 assert(install_dialog_active(m)&&!m->install.confirm&&strstr(m->install.dialog.state.info_body,"no manifest.json"));
 install_decide(m,mp_ui_dialog_key(&m->install.dialog,MP_UI_WORKSPACE_ACCEPT,800));assert(!install_dialog_active(m));
 install_fixture_spawn=0;
 close(first[0]);close(first[1]);close(second[0]);close(second[1]);
 if(m->install.notify>=0)close(m->install.notify);
 free(m);
 unlink(MP_INSTALL_REVIEW_FILE);unlink(MP_INSTALL_RESULT_FILE);unlink(MP_PENDING_APPS_FILE);
 puts("Install flow: refused paths, foreground-only requests, inspect-then-review, dialog input ownership, digest-checked install, decline/missing-runtime/failure replies, stale requester, pending cards.");
}
