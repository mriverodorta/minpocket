/* SPDX-License-Identifier: GPL-2.0-only */
/* Settings supplies actions and fields. The session/SDK owns keyboard input. */
struct network_editor {
 struct mp_network_settings *service;
 unsigned page,offset,profile,manual_parent,selected[MP_NET_VIEW_COUNT],scroll[MP_NET_VIEW_COUNT];
 int security,keyboard_action,ip_dirty,await_ip;
 char ssid[MP_NET_SSID],message[144];struct mp_net_ip ip;
 uint64_t next_refresh,confirm_deadline;
};
static struct network_editor network_editor={.security=MP_NET_PSK};
static const struct mp_net_snapshot *network_data(void){return mp_network_settings_snapshot(network_editor.service);}
static void network_editor_reset(void)
{if(network_editor.service&&mp_network_settings_fd(network_editor.service)<0){mp_network_settings_close(network_editor.service);network_editor.service=NULL;}network_editor.page=MP_NET_VIEW_MAIN;network_editor.offset=0;network_editor.confirm_deadline=0;memset(network_editor.selected,0,sizeof network_editor.selected);memset(network_editor.scroll,0,sizeof network_editor.scroll);}
static void network_page(unsigned page)
{
 if(page>=MP_NET_VIEW_COUNT)return;
 network_editor.selected[network_editor.page]=settings_view.selected[MP_SV_NETWORK][0];network_editor.scroll[network_editor.page]=settings_view.scroll[MP_SV_NETWORK][0];network_editor.page=page;
 settings_view.selected[MP_SV_NETWORK][0]=network_editor.selected[page];settings_view.scroll[MP_SV_NETWORK][0]=network_editor.scroll[page];settings_view.repeat_active=0;network_editor.message[0]=0;
}
static int network_request(struct mp_net_request request)
{
 if(mp_network_settings_request(network_editor.service,&request)){snprintf(network_editor.message,sizeof network_editor.message,"Network settings are busy. Try again shortly.");return -1;}network_editor.message[0]=0;return 0;
}
static const char *network_accept(void *context,const char *const *values,unsigned count)
{
 struct network_editor *editor=context;struct mp_net_request request={0};
 switch(editor->keyboard_action){
 case MP_SV_NET_SSID:{const char *error=mp_network_validate_join(values[0],"",MP_NET_OPEN);if(error)return error;snprintf(editor->ssid,sizeof editor->ssid,"%s",values[0]);return NULL;}
 case MP_SV_NET_JOIN:case MP_SV_NET_SAVE:{const char *error=mp_network_validate_join(values[0],count>1?values[1]:"",editor->security);if(error)return error;request.operation=editor->keyboard_action==MP_SV_NET_SAVE?MP_NET_SAVE:MP_NET_JOIN;request.security=editor->security;snprintf(request.ssid,sizeof request.ssid,"%s",values[0]);if(count>1)snprintf(request.password,sizeof request.password,"%s",values[1]);int rc=network_request(request);volatile char *wipe=(volatile char *)request.password;for(size_t i=0;i<sizeof request.password;i++)wipe[i]=0;return rc?"Network settings are busy. Try again.":NULL;}
 case MP_SV_NET_HOSTNAME:if(!mp_network_hostname_valid(values[0]))return "Use 1 to 63 lowercase letters, digits or hyphens.";request.operation=MP_NET_HOSTNAME;snprintf(request.hostname,sizeof request.hostname,"%s",values[0]);return network_request(request)?"Network settings are busy.":NULL;
 case MP_SV_NET_IP_EDIT:{
  for(unsigned i=0;i<count;i++)if(strlen(values[i])>15)return "IPv4 address fields cannot exceed 15 characters.";
  struct mp_net_ip ip=editor->ip;unsigned at=0;if(ip.manual){snprintf(ip.address,sizeof ip.address,"%s",values[at++]);char *end;long prefix=strtol(values[at++],&end,10);if(*end||prefix<1||prefix>30)return "Subnet prefix must be 1 to 30.";ip.prefix=(int)prefix;snprintf(ip.gateway,sizeof ip.gateway,"%s",values[at++]);}
  if(ip.dns_manual){snprintf(ip.dns1,sizeof ip.dns1,"%s",values[at++]);snprintf(ip.dns2,sizeof ip.dns2,"%s",values[at++]);}
  const char *error=mp_network_validate_ip(&ip);if(error)return error;editor->ip=ip;editor->ip_dirty=1;return NULL;
 }
 default:return "This field is no longer active.";
 }
}
static void network_keyboard(int action)
{
 const struct mp_net_snapshot *data=network_data();if(!data)return;
 struct mp_keyboard_field fields[5];unsigned count=0;const char *title="Network",*confirm="Save";char prefix[16];network_editor.keyboard_action=action;
 if(action==MP_SV_NET_SSID){fields[count++]=(struct mp_keyboard_field){"Network name",network_editor.ssid,MP_KEYBOARD_TEXT,1};title="Network name";}
 else if(action==MP_SV_NET_JOIN||action==MP_SV_NET_SAVE){fields[count++]=(struct mp_keyboard_field){"Network name",network_editor.ssid,MP_KEYBOARD_TEXT,0};if(network_editor.security==MP_NET_PSK)fields[count++]=(struct mp_keyboard_field){"Password","",MP_KEYBOARD_PASSWORD,0};title=action==MP_SV_NET_SAVE?"Save Wi-Fi network":"Connect to Wi-Fi";confirm=action==MP_SV_NET_SAVE?"Save":"Connect";}
 else if(action==MP_SV_NET_HOSTNAME){fields[count++]=(struct mp_keyboard_field){"Device name",data->hostname,MP_KEYBOARD_TEXT,1};title="Device name";}
 else if(action==MP_SV_NET_IP_EDIT){struct mp_net_ip *ip=&network_editor.ip;if(ip->manual){snprintf(prefix,sizeof prefix,"%d",ip->prefix);fields[count++]=(struct mp_keyboard_field){"IPv4 address",ip->address,MP_KEYBOARD_TEXT,1};fields[count++]=(struct mp_keyboard_field){"Subnet prefix (1-30)",prefix,MP_KEYBOARD_TEXT,1};fields[count++]=(struct mp_keyboard_field){"Gateway (optional)",ip->gateway,MP_KEYBOARD_TEXT,1};}if(ip->dns_manual){fields[count++]=(struct mp_keyboard_field){"Primary DNS",ip->dns1,MP_KEYBOARD_TEXT,1};fields[count++]=(struct mp_keyboard_field){"Secondary DNS (optional)",ip->dns2,MP_KEYBOARD_TEXT,1};}title="IP and DNS addresses";}
 if(!count||mp_session_text_entry(session,fields,count,title,confirm,network_accept,&network_editor))snprintf(network_editor.message,sizeof network_editor.message,"The shared keyboard is unavailable.");
}
static void network_ip_defaults(void)
{
 const struct mp_net_snapshot *data=network_data();if(!data)return;
 network_editor.ip=data->ip;if(!network_editor.ip.manual&&data->active_prefix>0)network_editor.ip.prefix=data->active_prefix;if(!*network_editor.ip.address)snprintf(network_editor.ip.address,sizeof network_editor.ip.address,"%.15s",data->address);
 if(!*network_editor.ip.gateway)snprintf(network_editor.ip.gateway,sizeof network_editor.ip.gateway,"%s",data->gateway);
 if(!*network_editor.ip.dns1){char servers[96];snprintf(servers,sizeof servers,"%s",data->dns);char *save,*dns=strtok_r(servers,", ",&save);if(dns)snprintf(network_editor.ip.dns1,sizeof network_editor.ip.dns1,"%.15s",dns);dns=strtok_r(NULL,", ",&save);if(dns)snprintf(network_editor.ip.dns2,sizeof network_editor.ip.dns2,"%.15s",dns);}
 network_editor.ip_dirty=0;
}
static int network_action(struct mp_sv_event event)
{
 if(event.action<MP_SV_NET_AVAILABLE||event.action>MP_SV_NET_SAVED0+MP_NET_PAGE_SIZE)return 0;
 const struct mp_net_snapshot *data=network_data();struct mp_net_request request={.index=(int)network_editor.profile};
 if(event.action>=MP_SV_NET_AP0&&event.action<MP_SV_NET_AP0+MP_NET_PAGE_SIZE){unsigned index=network_editor.offset+event.action-MP_SV_NET_AP0;if(!data||index>=data->ap_count)return 1;
  for(unsigned i=0;i<data->saved_count;i++)if(!strcmp(data->saved[i].ssid,data->aps[index].ssid)){request.operation=MP_NET_CONNECT;request.index=(int)i;network_request(request);return 1;}
  snprintf(network_editor.ssid,sizeof network_editor.ssid,"%s",data->aps[index].ssid);network_editor.security=data->aps[index].security;network_editor.manual_parent=MP_NET_VIEW_AVAILABLE;network_page(MP_NET_VIEW_MANUAL);network_keyboard(MP_SV_NET_JOIN);return 1;
 }
 if(event.action>=MP_SV_NET_SAVED0&&event.action<MP_SV_NET_SAVED0+MP_NET_PAGE_SIZE){network_editor.profile=network_editor.offset+event.action-MP_SV_NET_SAVED0;network_page(MP_NET_VIEW_PROFILE);return 1;}
 switch(event.action){
 case MP_SV_NET_AVAILABLE:network_editor.offset=0;network_page(MP_NET_VIEW_AVAILABLE);request.operation=MP_NET_SCAN;network_request(request);break;
 case MP_SV_NET_SAVED:network_editor.offset=0;network_page(MP_NET_VIEW_SAVED);break;
 case MP_SV_NET_DETAILS:network_page(MP_NET_VIEW_DETAILS);break;
 case MP_SV_NET_DIAGNOSTICS_OPEN:network_page(MP_NET_VIEW_DIAGNOSTICS);break;
 case MP_SV_NET_DIAGNOSTICS_RUN:request.operation=MP_NET_DIAGNOSTICS;network_request(request);break;
 case MP_SV_NET_HOSTNAME:case MP_SV_NET_SSID:case MP_SV_NET_JOIN:case MP_SV_NET_SAVE:case MP_SV_NET_IP_EDIT:network_keyboard(event.action);break;
 case MP_SV_NET_SCAN:request.operation=MP_NET_SCAN;network_request(request);break;
 case MP_SV_NET_NEXT:network_editor.offset+=MP_NET_PAGE_SIZE;settings_view.selected[MP_SV_NETWORK][0]=settings_view.scroll[MP_SV_NETWORK][0]=0;break;
 case MP_SV_NET_PREVIOUS:network_editor.offset=network_editor.offset>=MP_NET_PAGE_SIZE?network_editor.offset-MP_NET_PAGE_SIZE:0;settings_view.selected[MP_SV_NETWORK][0]=settings_view.scroll[MP_SV_NETWORK][0]=0;break;
 case MP_SV_NET_MANUAL:network_editor.manual_parent=network_editor.page;network_editor.ssid[0]=0;network_editor.security=MP_NET_PSK;network_page(MP_NET_VIEW_MANUAL);break;
 case MP_SV_NET_SECURITY:network_editor.security=event.value;break;
 case MP_SV_NET_PASSWORD:if(data&&network_editor.profile<data->saved_count){snprintf(network_editor.ssid,sizeof network_editor.ssid,"%s",data->saved[network_editor.profile].ssid);network_editor.security=MP_NET_PSK;network_keyboard(MP_SV_NET_JOIN);}break;
 case MP_SV_NET_CONNECT:request.operation=MP_NET_CONNECT;network_request(request);break;
 case MP_SV_NET_AUTOMATIC:case MP_SV_NET_PRIORITY:request.operation=event.action==MP_SV_NET_AUTOMATIC?MP_NET_AUTOMATIC:MP_NET_PRIORITY;request.value=event.value;network_request(request);break;
 case MP_SV_NET_FORGET:request.operation=MP_NET_FORGET;if(!network_request(request))network_page(MP_NET_VIEW_SAVED);break;
 case MP_SV_NET_BACK:
  if(data&&data->busy){request.operation=MP_NET_CANCEL;network_request(request);}
  network_page(network_editor.page==MP_NET_VIEW_PROFILE?MP_NET_VIEW_SAVED:network_editor.page==MP_NET_VIEW_DIAGNOSTICS?MP_NET_VIEW_DETAILS:network_editor.page==MP_NET_VIEW_MANUAL?network_editor.manual_parent:MP_NET_VIEW_MAIN);break;
 case MP_SV_NET_IP_OPEN:network_ip_defaults();network_page(MP_NET_VIEW_IP);break;
 case MP_SV_NET_IP_MODE:network_editor.ip.manual=event.value;if(event.value)network_editor.ip.dns_manual=1;network_editor.ip_dirty=1;break;
 case MP_SV_NET_DNS_MODE:if(network_editor.ip.manual&&!event.value)snprintf(network_editor.message,sizeof network_editor.message,"Static addresses require manual DNS servers.");else{network_editor.ip.dns_manual=event.value;network_editor.ip_dirty=1;}break;
 case MP_SV_NET_IP_APPLY:{const char *error=mp_network_validate_ip(&network_editor.ip);if(error)snprintf(network_editor.message,sizeof network_editor.message,"%s",error);else{request.operation=MP_NET_IP_APPLY;request.ip=network_editor.ip;if(!network_request(request))network_editor.await_ip=1;}break;}
 case MP_SV_NET_IP_KEEP:case MP_SV_NET_IP_REVERT:request.operation=event.action==MP_SV_NET_IP_KEEP?MP_NET_IP_KEEP:MP_NET_IP_REVERT;network_request(request);network_editor.confirm_deadline=0;network_editor.ip_dirty=0;break;
 default:break;
 }
 return 1;
}
static int network_editor_tick(int visible,uint64_t now)
{
 int changed=0;if(visible&&!network_editor.service){network_editor.service=mp_network_settings_open();if(network_editor.service){struct mp_net_request request={.operation=MP_NET_REFRESH};(void)mp_network_settings_request(network_editor.service,&request);network_editor.next_refresh=now+2000;changed=1;}}
 if(!network_editor.service)return changed;
 if(mp_network_settings_poll(network_editor.service)){
  changed=1;const struct mp_net_snapshot *data=network_data();
  if(!network_editor.ip_dirty&&(data->last_operation==MP_NET_IP_KEEP||data->last_operation==MP_NET_IP_REVERT))network_editor.ip=data->ip;
  if(!data->last_result&&data->last_operation==MP_NET_SAVE&&network_editor.page==MP_NET_VIEW_MANUAL)network_page(MP_NET_VIEW_SAVED);
  if(!data->last_result&&data->last_operation==MP_NET_JOIN&&network_editor.page==MP_NET_VIEW_MANUAL)network_page(MP_NET_VIEW_DETAILS);
  if(network_editor.await_ip&&data->last_operation==MP_NET_IP_APPLY){network_editor.await_ip=0;if(data->ip_pending&&!data->error[0]){mp_ui_workspace_preview(&settings_view,"Keep these network settings?",0,1,MP_SV_NET_IP_REVERT,MP_SV_NET_IP_KEEP,now);network_editor.confirm_deadline=now+8000;}}
  if(network_editor.confirm_deadline&&data->error[0]&&!data->ip_pending){settings_view.modal=MP_SV_NO_MODAL;network_editor.confirm_deadline=0;}
 }
 if(network_editor.confirm_deadline&&now>=network_editor.confirm_deadline){settings_view.modal=MP_SV_NO_MODAL;network_editor.confirm_deadline=0;network_action((struct mp_sv_event){MP_SV_NET_IP_REVERT,0});changed=1;}
 const struct mp_net_snapshot *data=network_data();if(visible&&now>=network_editor.next_refresh&&!data->busy&&!mp_session_text_active(session)){struct mp_net_request request={.operation=MP_NET_REFRESH};(void)mp_network_settings_request(network_editor.service,&request);network_editor.next_refresh=now+2000;}
 return changed;
}
