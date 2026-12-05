/* SPDX-License-Identifier: GPL-2.0-only */
/* Generic lifecycle only. The package owns core and configuration policy. */
#ifndef MP_RESIDENT_SHUTDOWN_STOP
#define MP_RESIDENT_SHUTDOWN_STOP 1
#endif
static int resident_send_fds(int fd,struct mp_packet *p,size_t bytes,const int fds[3])
{
 char control[CMSG_SPACE(3*sizeof(int))]={0};
 struct iovec iov={p,bytes};
 struct msghdr msg={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control,.msg_controllen=sizeof control};
 struct cmsghdr *c=CMSG_FIRSTHDR(&msg);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(3*sizeof(int));memcpy(CMSG_DATA(c),fds,3*sizeof(int));
 p->magic=MP_SESSION_MAGIC;p->version=MP_SESSION_VERSION;
 return sendmsg(fd,&msg,MSG_DONTWAIT|MSG_NOSIGNAL)==(ssize_t)bytes?0:-1;
}
static int resident_activate(struct mp_session *m,unsigned slot,const char *rom)
{
 struct app *a=&m->apps[slot];
 if(!a->resident||a->control_fd<0||a->resident_active||m->direct_slot||!emulator_available(m,slot))return -EBUSY;
 if(rom){int file=mp_library_open_rom(MP_DATA_ROOT,MP_SD2_ROOT,rom);if(file<0)return -ENOENT;close(file);}
 size_t length=rom?strlen(rom):0;if(length>=sizeof a->game_rom)return -EINVAL;
 int pair[2];if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0,pair))return -1;
 int volume=-1,drm=-1;
 if(m->direct_av.open&&!direct_devices(1))drm=m->direct_av.open(m->direct_av.context,&volume);
 if(drm<0||volume<0){if(drm>=0)m->direct_av.close(m->direct_av.context);direct_devices(0);close(pair[0]);close(pair[1]);return -1;}
 struct mp_packet request={.type=MP_APP_RESIDENT_ACTIVATE,.serial=++a->resident_serial,.c=(int)length};
 char *data=(char *)&request+offsetof(struct mp_packet,text);
 if(length)memcpy(data,rom,length);
 data[length]=0;
 int fds[]={pair[1],drm,volume};
 app_setting(slot,"cpu.max","max 100000");
 resident_process_priority(slot,1);
 if(resident_send_fds(a->control_fd,&request,offsetof(struct mp_packet,text)+length+1,fds)){
  m->direct_av.close(m->direct_av.context);direct_devices(0);close(pair[0]);close(pair[1]);return -1;
 }
 if(m->portrait_slot==slot)m->portrait_slot=0;
 close(pair[1]);a->fd=pair[0];a->display=1;a->ready=0;a->resident_active=1;
 a->resident_deadline=mp_session_now_ms()+10000;a->heartbeat=mp_session_now_ms();a->frame_pending=0;a->percent=-1;
 snprintf(a->game_rom,sizeof a->game_rom,"%s",rom?rom:"");m->direct_slot=slot;
 if(focus(m,slot)){terminate(m,slot,1);return -1;}
 journal(m,a->descriptor.id,"resident worker requested");m->dirty=1;return 0;
}
static void resident_idle(struct mp_session *m,unsigned slot,int result)
{
 struct app *a=&m->apps[slot];
 if(m->foreground==slot)focus(m,0);
 if(m->direct_slot==slot){m->direct_av.close(m->direct_av.context);m->direct_slot=0;direct_devices(0);}
 if(a->fd>=0)close(a->fd);
 a->fd=-1;a->resident_active=0;a->resident_deadline=0;
 a->display=0;a->ready=1;a->frame_pending=0;a->percent=-1;a->freeze_after=0;a->game_rom[0]=0;
 a->state=MP_APP_BACKGROUND;a->exit_status=result;a->stop_requested=0;a->stop_deadline=0;
 if(a->power_quit){a->power_quit=0;m->power_waiting&=~(1u<<slot);} /* T106: the game quit before shutdown */
 app_setting(slot,"cgroup.freeze","0");resources(m,slot);audio_policy(m);m->dirty=1;
#if MP_RESIDENT_SHUTDOWN_STOP
 /* Power preparation already committed the checkpoint. Wait for the gameplay
  * child to finish normally before retiring the now-idle resident host. Normal
  * Home returns and sleep keep the host; child reaping still gates storage. */
 if(a->manual_stop&&m->power_action==MP_POWER_SHUTDOWN){
  mp_shutdown_trace("resident_shutdown_stop",slot,result);
  terminate(m,slot,0);
 }else
#endif
 {journal(m,a->descriptor.id,"resident worker ended; host in standby");retire_stale_residents(m);}
}
static void resident_poll(struct mp_session *m,unsigned slot,uint64_t now)
{
 struct app *a=&m->apps[slot];if(!a->resident||a->control_fd<0)return;
 for(unsigned count=0;count<4;count++){
  struct mp_packet p;ssize_t n=recv(a->control_fd,&p,sizeof p,MSG_DONTWAIT|MSG_TRUNC);
  if(n<0)break;
  if(!n){terminate(m,slot,1);break;}
  if(n!=(ssize_t)MP_PACKET_HEADER||p.magic!=MP_SESSION_MAGIC||p.version!=MP_SESSION_VERSION){++m->protocol_errors;terminate(m,slot,1);break;}
  if(p.type==MP_APP_RESIDENT_READY){
   if(p.b<0||p.b>16){++m->protocol_errors;terminate(m,slot,1);break;}
   if(p.a){a->resident_disabled=1;a->launch_error=20;a->launch_errno=p.a;terminate(m,slot,1);break;}
   a->resident_ready=1;a->resident_cores=(unsigned)p.b;
   if(!a->resident_active)a->ready=1;
   m->dirty=1;
  }else if(p.type==MP_APP_RESIDENT_FINISHED&&p.serial==a->resident_serial&&a->resident_active){if(p.a==126||p.a==127){a->resident_disabled=1;terminate(m,slot,1);}else resident_idle(m,slot,p.a);}
  else if(p.type!=MP_APP_EVENT){++m->protocol_errors;terminate(m,slot,1);break;}
 }
 if(a->resident_active&&a->resident_deadline&&now>=a->resident_deadline&&!a->ready)terminate(m,slot,1);
}
