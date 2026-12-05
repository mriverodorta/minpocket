/* SPDX-License-Identifier: GPL-2.0-only */
#include "settings-view.h"
#include <stdio.h>
#include <string.h>
static const mp_ui_choice security_choices[]={{"Open",MP_NET_OPEN},{"WPA / WPA2 Personal",MP_NET_PSK}};
static const mp_ui_choice priorities[]={{"0",0},{"1",1},{"2",2},{"3",3},{"4",4},{"5",5},{"6",6},{"7",7},{"8",8},{"9",9},{"10",10}};
static const mp_ui_choice modes[]={{"Automatic",0},{"Manual",1}};
static struct mp_sv_row *row(struct mp_sv_row *r,unsigned *n,const char *label,const char *text,const char *info,enum mp_ui_setting_kind kind,unsigned action)
{if(*n>=MP_SV_ROWS)return &r[MP_SV_ROWS-1];struct mp_sv_row *out=&r[(*n)++];*out=(struct mp_sv_row){.label=label,.info=info,.kind=kind,.action=action};snprintf(out->text,sizeof out->text,"%s",text?text:"");return out;}
unsigned mp_sv_network_rows(int advanced,const struct mp_sv_snapshot *s,struct mp_sv_row r[MP_SV_ROWS])
{
 if(advanced)return 0;
 unsigned n=0;struct mp_sv_row *v;const struct mp_net_snapshot *net=s->network;int ready=net&&net->ready,busy=net&&net->busy;int action=ready&&!busy;char text[96];
#define READ(label,text,info) row(r,&n,label,text,info,MP_SV_READ,0)
#define OPEN(label,text,info,id) row(r,&n,label,text,info,action?MP_SV_OPEN:MP_SV_READ,id)
 switch(s->network_page){
 case MP_NET_VIEW_MAIN:
  v=row(r,&n,"Wi-Fi","","Enable or disable the wireless connection.",s->network_available?MP_SV_SWITCH:MP_SV_READ,MP_SV_WIFI);v->value=s->wifi;
  row(r,&n,"Available networks",s->wifi?(net&&net->ssid[0]?net->ssid:"Search"):"Wi-Fi off","Scan nearby networks or enter a network name manually.",s->wifi&&!busy?MP_SV_OPEN:MP_SV_READ,MP_SV_NET_AVAILABLE);
  OPEN("Saved networks","Manage","Connect automatically, set priority, change a password or forget a saved network.",MP_SV_NET_SAVED);
  OPEN("Connection details",s->address,"View measured connection details and run diagnostics.",MP_SV_NET_DETAILS);
  OPEN("Device name",ready?net->hostname:"Loading","Use lowercase letters, digits and hyphens. The name is saved across restarts.",MP_SV_NET_HOSTNAME);
  OPEN("IP and DNS",ready&&net->ip.manual?"Manual":"Automatic","Configure IPv4 addressing and DNS. Unconfirmed changes revert automatically.",MP_SV_NET_IP_OPEN);
  v=row(r,&n,"SSH","","Allow authenticated SSH access using the existing identity.",s->network_available?MP_SV_SWITCH:MP_SV_READ,MP_SV_SSH);v->value=s->ssh;
  v=row(r,&n,"Wi-Fi sleep","","Allows radio power saving while idle. Turn off to keep Wi-Fi awake.",s->wifi_sleep_available?MP_SV_SWITCH:MP_SV_READ,MP_SV_WIFI_SLEEP);v->value=s->wifi_sleep;break;
 case MP_NET_VIEW_AVAILABLE:case MP_NET_VIEW_SAVED:{
  int scan_page=s->network_page==MP_NET_VIEW_AVAILABLE;
  if(scan_page)row(r,&n,"Scan again",busy?"Scanning":"Search","Refresh nearby networks. Duplicate access points share one network entry.",s->wifi&&!busy?MP_SV_OPEN:MP_SV_READ,MP_SV_NET_SCAN);
  OPEN("Add network manually","Enter name","Enter a visible or hidden network name and choose its security.",MP_SV_NET_MANUAL);
  unsigned count=ready?(scan_page?net->ap_count:net->saved_count):0,offset=s->network_offset;
  if(offset>=count)offset=0;
  for(unsigned i=offset;i<count&&i<offset+MP_NET_PAGE_SIZE;i++){
   const struct mp_net_network *item=scan_page?&net->aps[i]:&net->saved[i];
   if(scan_page)snprintf(text,sizeof text,"%s  %d dBm",item->security==MP_NET_OPEN?"Open":item->security==MP_NET_PSK?"Secured":"Unsupported",item->signal);
   else snprintf(text,sizeof text,"%s",ready&&net->associated&&!strcmp(net->ssid,item->ssid)?"Connected":item->automatic?"Automatic":"Manual");
   v=row(r,&n,item->ssid,text,scan_page&&item->security==MP_NET_UNSUPPORTED?"WEP, enterprise and WPA3-only connections are not supported yet.":scan_page?"Select this network to connect. Saved passwords stay hidden.":"Manage this saved network.",action&&(!scan_page||item->security!=MP_NET_UNSUPPORTED)?MP_SV_OPEN:MP_SV_READ,(scan_page?MP_SV_NET_AP0:MP_SV_NET_SAVED0)+i-offset);v->value=(int)i;
  }
  if(!count)READ(scan_page?"Nearby networks":"Saved networks",busy?"Scanning":scan_page?"None found":"None saved",scan_page?"Scan again or add a hidden network manually.":"A successful connection saves its network here.");
  if(offset)OPEN("Previous networks","Previous",NULL,MP_SV_NET_PREVIOUS);
  if(offset+MP_NET_PAGE_SIZE<count)OPEN("More networks","Next",NULL,MP_SV_NET_NEXT);
  break;
 }
 case MP_NET_VIEW_MANUAL:
  OPEN("Network name",s->network_ssid[0]?s->network_ssid:"Enter name","Network names are case sensitive and can contain up to 32 bytes.",MP_SV_NET_SSID);
  v=row(r,&n,"Security",s->network_security==MP_NET_OPEN?"Open":"WPA / WPA2 Personal","Choose Open only for a network without a password.",MP_SV_CHOICE,MP_SV_NET_SECURITY);v->value=s->network_security;v->choices=security_choices;v->choice_count=2;
  if(s->network_security==MP_NET_PSK)OPEN("Password","Enter to connect","The shared keyboard masks the password. Hold SEL to reveal it temporarily.",MP_SV_NET_JOIN);
  OPEN("Connect","Connect","Review the network name and enter its password through the shared keyboard.",MP_SV_NET_JOIN);
  OPEN("Save network","Save without connecting","Save this profile for later. The current connection stays active.",MP_SV_NET_SAVE);break;
 case MP_NET_VIEW_PROFILE:
  if(!ready||s->network_profile>=net->saved_count){READ("Saved network","Unavailable",NULL);break;}
  const struct mp_net_network *profile=&net->saved[s->network_profile];
  row(r,&n,"Connect",net->associated&&!strcmp(net->ssid,profile->ssid)?"Connected":"Connect","Connect using this saved network's settings.",action&&s->wifi?MP_SV_OPEN:MP_SV_READ,MP_SV_NET_CONNECT);
  v=row(r,&n,"Connect automatically","","Allow this network to connect automatically when available.",action?MP_SV_SWITCH:MP_SV_READ,MP_SV_NET_AUTOMATIC);v->value=profile->automatic;
  v=row(r,&n,"Priority","","Higher values are preferred when several saved networks are available.",action?MP_SV_CHOICE:MP_SV_READ,MP_SV_NET_PRIORITY);v->value=profile->priority<0?0:profile->priority>10?10:profile->priority;v->minimum=0;v->maximum=10;v->step=1;v->choices=priorities;v->choice_count=11;snprintf(v->text,sizeof v->text,"%d",v->value);
  if(profile->security==MP_NET_PSK)OPEN("Change password","Enter password","Enter a new password and reconnect. The previous profile remains if connection fails.",MP_SV_NET_PASSWORD);
  v=row(r,&n,"Forget network","Forget","Remove this saved network and its password. The current connection may end.",action?MP_UI_SETTING_CONFIRM:MP_SV_READ,MP_SV_NET_FORGET);v->confirm_title="Forget this network?";v->confirm_message="Remove its saved settings and password. Its connection may end.";v->confirm_accept="Forget";break;
 case MP_NET_VIEW_DETAILS:
  READ("Connection",ready?net->state:"Loading",NULL);READ("Network",ready&&net->ssid[0]?net->ssid:"Not connected",NULL);READ("Security",ready&&net->security[0]?net->security:"Unavailable",NULL);
  if(ready&&net->associated){snprintf(text,sizeof text,"%d dBm",net->signal);READ("Signal",text,"Signal strength is measured from the associated access point.");}
  READ("IP address",ready&&net->address[0]?net->address:"No address","An assigned address does not prove Internet access.");READ("Gateway",ready&&net->gateway[0]?net->gateway:"None",NULL);READ("DNS",ready&&net->dns[0]?net->dns:"None",ready&&net->dns[0]?net->dns:NULL);READ("Device name",ready?net->hostname:"Loading",ready?net->hostname:NULL);
  OPEN("Connection diagnostics","Open","Check association, gateway, DNS and Internet reachability separately.",MP_SV_NET_DIAGNOSTICS_OPEN);break;
 case MP_NET_VIEW_DIAGNOSTICS:
  OPEN("Run checks",busy?"Checking":"Run checks","Checks the configured gateway and DNS. Internet testing contacts Google's HTTP 204 connectivity endpoint.",MP_SV_NET_DIAGNOSTICS_RUN);
  READ("Radio",ready?net->diagnostic_radio:"Not checked",NULL);READ("Gateway",ready?net->diagnostic_gateway:"Not checked","Checks for an ARP response from the configured gateway.");READ("DNS",ready?net->diagnostic_dns:"Not checked","Resolves example.com using your configured DNS servers.");READ("Internet",ready?net->diagnostic_internet:"Not checked","Only an actual HTTP 204 response passes this check. Wi-Fi association alone does not.");break;
 case MP_NET_VIEW_IP:{
  const struct mp_net_ip *ip=&s->network_ip;
  v=row(r,&n,"IPv4 addressing",ip->manual?"Manual":"Automatic","Automatic uses DHCP. Manual uses the address, subnet prefix and gateway below.",MP_SV_CHOICE,MP_SV_NET_IP_MODE);v->value=ip->manual;v->choices=modes;v->choice_count=2;
  if(ip->manual){READ("Address",*ip->address?ip->address:"Not set",NULL);snprintf(text,sizeof text,"/%d",ip->prefix);READ("Subnet prefix",text,NULL);READ("Gateway",*ip->gateway?ip->gateway:"None",NULL);}
  v=row(r,&n,"DNS",ip->dns_manual?"Manual":"Automatic","Manual DNS also works with DHCP addressing. Static addresses require manual DNS.",MP_SV_CHOICE,MP_SV_NET_DNS_MODE);v->value=ip->dns_manual;v->choices=modes;v->choice_count=2;
  if(ip->dns_manual){READ("Primary DNS",*ip->dns1?ip->dns1:"Not set",NULL);READ("Secondary DNS",*ip->dns2?ip->dns2:"None",NULL);}
  if(ip->manual||ip->dns_manual)OPEN("Edit addresses","Edit","Enter addresses together. Nothing changes until you apply and confirm.",MP_SV_NET_IP_EDIT);
  OPEN("Apply network settings","Apply","Unconfirmed changes revert automatically. Your previous configuration stays recoverable.",MP_SV_NET_IP_APPLY);break;
 }
 default:break;
 }
 return n;
#undef READ
#undef OPEN
}
const char *mp_sv_network_title(const struct mp_sv_snapshot *s)
{
 static const char *const titles[]={NULL,"Available networks","Add network","Saved networks",NULL,"Connection details","IP and DNS","Connection diagnostics"};
 if(s->network_page==MP_NET_VIEW_PROFILE&&s->network&&s->network_profile<s->network->saved_count)return s->network->saved[s->network_profile].ssid;
 return s->network_page<sizeof titles/sizeof *titles?titles[s->network_page]:NULL;
}
