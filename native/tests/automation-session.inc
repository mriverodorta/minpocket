/* SPDX-License-Identifier: GPL-2.0-only */
/* T046 service controls and command schedules: the automation file, automatic service starts, schedule runs
 * without overlap or replay, the Apps on/off dialog and the minpocket-sessionctl commands.
 * Included by tests/session.c; starts are recorded by automation_fixture_start instead of spawning apps. */
static unsigned automation_fixture_starts;static char automation_fixture_last[64];
static int automation_fixture_start(struct mp_session *m,const char *id)
{(void)m;automation_fixture_starts++;snprintf(automation_fixture_last,sizeof automation_fixture_last,"%s",id);return 0;}
static char *automation_fixture_file(void)
{static char text[8192];FILE *f=fopen(MP_AUTOMATION_FILE,"r");if(!f)return NULL;size_t n=fread(text,1,sizeof text-1,f);fclose(f);text[n]=0;return text;}
static int automation_fixture_command(struct mp_session *m,const char *line,char *reply)
{
 char verb[32]="",id[64]="",rest[192]="";int used=0;(void)sscanf(line,"%31s %63s",verb,id);
 if(sscanf(line,"%*31s %*63s %n",&used)>=0&&used>0)snprintf(rest,sizeof rest,"%s",line+used);
 return automation_command(m,verb,id,rest,reply,4096);
}
static void automation_model_test(void)
{
 struct mp_automation a;
 assert(mp_automation_parse("service org.example.sync\n",&a)==-1);
 assert(!mp_automation_parse("format=1\nservice org.example.sync\nservice ../etc\nservice two words\nbogus\n"
                             "schedule org.example.tool 30 3 * * *\nschedule org.example.bad 61 3 * * *\n"
                             "schedule org.example.tool 0 4 * * *\nservice org.example.sync\n",&a));
 assert(a.service_count==1&&!strcmp(a.services[0],"org.example.sync"));
 assert(a.schedule_count==1&&!strcmp(a.schedules[0].expression,"30 3 * * *")); /* first line for an app wins */
 char text[512];assert(mp_automation_format(&a,text,sizeof text)>0);
 assert(!strcmp(text,"format=1\nservice org.example.sync\nschedule org.example.tool 30 3 * * *\n"));
 assert(mp_automation_format(&a,text,12)==-1);
 assert(!mp_automation_set_service(&a,"org.example.sync",0)&&!a.service_count&&!mp_automation_set_service(&a,"org.example.sync",0));
 assert(mp_automation_set_schedule(&a,"org.example.tool","* * *")==-1&&!mp_automation_set_schedule(&a,"org.example.tool","")&&!a.schedule_count);
 /* Due once per matching minute; missed minutes are not replayed. */
 assert(!mp_automation_set_schedule(&a,"org.example.tool","30 3 * * *"));struct tm t={.tm_hour=3,.tm_min=30,.tm_mday=2,.tm_mon=11,.tm_wday=3};
 assert(mp_automation_due(&a.schedules[0],100,&t)&&!mp_automation_due(&a.schedules[0],100,&t));
 t.tm_min=31;assert(!mp_automation_due(&a.schedules[0],101,&t));
 /* Clock set back: within 3 hours a passed minute does not run again; further back the schedule starts over. */
 {const long long day=24*60,b=29000000;t.tm_min=30;                          /* minutes since 1970, as on the device */
  assert(mp_automation_due(&a.schedules[0],b,&t));
  assert(!mp_automation_due(&a.schedules[0],b-60,&t));                       /* back 1 hour: already ran */
  assert(mp_automation_due(&a.schedules[0],b-11*day,&t)&&!mp_automation_due(&a.schedules[0],b-11*day,&t));
  assert(mp_automation_due(&a.schedules[0],b-10*day,&t));}                   /* and daily again from there */
}
static void automation_flow_test(void)
{
 automation_model_test();
 unlink(MP_AUTOMATION_FILE);setenv("TZ","UTC",1);tzset();
 struct mp_session *m=calloc(1,sizeof *m);assert(m);
 m->count=1;m->apps[0].descriptor.id="org.minpocket.launcher";
 m->packages_ready=1;m->packages.generation=1;m->bootstrap.initialized=1;m->bootstrap.general_ok=1;
 const char *ids[]={"org.example.sync","org.example.view","org.example.tool"};
 for(unsigned i=0;i<3;i++){struct mp_package *p=&m->packages.items[i];snprintf(p->id,sizeof p->id,"%s",ids[i]);snprintf(p->name,sizeof p->name,"Example %u",i);p->service=i!=1;p->command=i==2;}
 m->packages.count=3;
 automation_fixture_starts=0;time_t day=1796169600; /* 2026-12-02 00:00 UTC */
 automation_tick(m,day);assert(m->automation.loaded&&!automation_fixture_starts&&!automation_fixture_file());

 char reply[4096];
 /* Services: only installed service/command apps; enabling starts now and persists root-only. */
 assert(automation_fixture_command(m,"enable org.example.view",reply)==1&&!strncmp(reply,"ERR",3));
 assert(automation_fixture_command(m,"enable org.example.missing",reply)==1);
 assert(automation_fixture_command(m,"enable org.example.tool",reply)==1); /* a cli app is scheduled, not enabled */
 assert(!automation_fixture_command(m,"enable org.example.sync",reply)&&!strcmp(reply,"OK"));
 assert(automation_fixture_starts==1&&!strcmp(automation_fixture_last,"org.example.sync"));
 struct stat st;assert(!stat(MP_AUTOMATION_FILE,&st)&&(st.st_mode&0777)==0600);
 assert(!strcmp(automation_fixture_file(),"format=1\nservice org.example.sync\n"));
 /* After a restart (reload) or a catalog change, enabled services start once; a running one is left alone. */
 m->automation.loaded=0;m->packages.generation=2;automation_tick(m,day);assert(automation_fixture_starts==2);
 automation_tick(m,day+1);assert(automation_fixture_starts==2);
 m->count=2;m->apps[1].descriptor.id="org.example.sync";m->apps[1].pid=4100;
 m->packages.generation=3;automation_tick(m,day+2);assert(automation_fixture_starts==2);
 /* A service the owner stopped by hand stays stopped until enabled again. */
 m->apps[1].pid=0;m->apps[1].manual_stop=1;m->packages.generation=4;automation_tick(m,day+3);assert(automation_fixture_starts==2);
 /* Nothing starts before storage and the boot boundary are ready. */
 m->apps[1].manual_stop=0;m->bootstrap.general_ok=0;m->packages.generation=5;automation_tick(m,day+4);assert(automation_fixture_starts==2);
 m->bootstrap.general_ok=1;automation_tick(m,day+5);assert(automation_fixture_starts==3);

 /* Schedules: command/service apps only, valid five-field cron. */
 assert(automation_fixture_command(m,"schedule org.example.view 30 3 * * *",reply)==1);
 assert(automation_fixture_command(m,"schedule org.example.tool 61 3 * * *",reply)==1);
 assert(automation_fixture_command(m,"schedule org.example.tool",reply)==1);
 assert(!automation_fixture_command(m,"schedule org.example.tool 30 3 * * *",reply));
 assert(strstr(automation_fixture_file(),"schedule org.example.tool 30 3 * * *\n"));
 unsigned before=automation_fixture_starts;
 automation_tick(m,day+3*3600+29*60+59);assert(automation_fixture_starts==before);
 automation_tick(m,day+3*3600+30*60);assert(automation_fixture_starts==before+1&&!strcmp(automation_fixture_last,"org.example.tool"));
 automation_tick(m,day+3*3600+30*60+40);assert(automation_fixture_starts==before+1);     /* same minute */
 /* The next day the previous run is still active: skipped, not queued. */
 m->count=3;m->apps[2].descriptor.id="org.example.tool";m->apps[2].pid=4200;
 automation_tick(m,day+86400+3*3600+30*60);assert(automation_fixture_starts==before+1&&m->automation.skipped==1);
 m->apps[2].pid=0;automation_tick(m,day+86400+3*3600+31*60);assert(automation_fixture_starts==before+1); /* no catch-up */
 /* Device off across the run: nothing is replayed on the next tick. */
 automation_tick(m,day+3*86400+9*3600);assert(automation_fixture_starts==before+1&&m->automation.runs==1);

 /* Listing and removal. */
 assert(!automation_fixture_command(m,"automation",reply)&&!strcmp(reply,"format=1\nservice org.example.sync\nschedule org.example.tool 30 3 * * *\n"));
 assert(!automation_fixture_command(m,"unschedule org.example.tool",reply)&&!strstr(automation_fixture_file(),"schedule"));
 assert(automation_fixture_command(m,"start org.example.tool",reply)==-1); /* not an automation verb */

 /* Apps screen: a headless service opens the shared OS dialog; accepting turns it off and back on. */
 const struct mp_package *sync=&m->packages.items[0];
 automation_activate(m,sync);
 assert(install_dialog_active(m)&&!strcmp(m->install.dialog.state.info_title,"Example 0")&&strstr(m->install.dialog.state.info_body,"Starts automatically"));
 m->install.dialog.state.choice=1;install_decide(m,mp_ui_dialog_key(&m->install.dialog,MP_UI_WORKSPACE_ACCEPT,100));
 assert(!install_dialog_active(m)&&!mp_automation_service(&m->automation.config,"org.example.sync")&&!strcmp(automation_fixture_file(),"format=1\n"));
 before=automation_fixture_starts;automation_activate(m,sync);assert(strstr(m->install.dialog.state.info_body,"Turn on to run it now"));
 install_decide(m,mp_ui_dialog_key(&m->install.dialog,MP_UI_WORKSPACE_BACK,200));
 assert(!install_dialog_active(m)&&!mp_automation_service(&m->automation.config,"org.example.sync")&&automation_fixture_starts==before);
 automation_activate(m,sync);m->install.dialog.state.choice=1;install_decide(m,mp_ui_dialog_key(&m->install.dialog,MP_UI_WORKSPACE_ACCEPT,300));
 assert(mp_automation_service(&m->automation.config,"org.example.sync")&&automation_fixture_starts==before+1);

 /* A group- or world-writable file is not trusted: nothing is automatic. */
 assert(!chmod(MP_AUTOMATION_FILE,0666));m->automation.loaded=0;m->packages.generation=6;before=automation_fixture_starts;
 automation_tick(m,day+5*86400);assert(!m->automation.config.service_count&&automation_fixture_starts==before);
 free(m);unlink(MP_AUTOMATION_FILE);unsetenv("TZ");tzset();
 puts("Automation: owner-enabled services start after readiness and catalog changes, stay stopped after a manual stop, schedules run once per matching minute without overlap or replay, Apps on/off dialog, sessionctl commands, root-only file.");
}
