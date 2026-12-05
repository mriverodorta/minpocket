/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_NETWORK_SETTINGS_H
#define MP_NETWORK_SETTINGS_H
#include <stdint.h>
#include <stddef.h>
enum {MP_NET_MAX=48,MP_NET_PAGE_SIZE=12,MP_NET_SSID=33};
enum mp_net_security {MP_NET_OPEN,MP_NET_PSK,MP_NET_UNSUPPORTED};
enum mp_net_operation {MP_NET_REFRESH=1,MP_NET_SCAN,MP_NET_CONNECT,MP_NET_JOIN,MP_NET_AUTOMATIC,MP_NET_PRIORITY,MP_NET_FORGET,MP_NET_HOSTNAME,MP_NET_DIAGNOSTICS,MP_NET_IP_APPLY,MP_NET_IP_KEEP,MP_NET_IP_REVERT,MP_NET_CANCEL,MP_NET_SAVE};
struct mp_net_network {char ssid[MP_NET_SSID];int security,signal,automatic,priority;};
struct mp_net_ip {int manual,prefix,dns_manual;char address[16],gateway[16],dns1[16],dns2[16];};
struct mp_net_snapshot {
 unsigned revision,ap_count,saved_count;int ready,busy,associated,signal,active_prefix,ip_pending,last_operation,last_result;
 char state[48],ssid[MP_NET_SSID],address[32],gateway[16],dns[96],hostname[64],security[48],error[144];
 char diagnostic_radio[64],diagnostic_gateway[64],diagnostic_dns[64],diagnostic_internet[64];
 struct mp_net_ip ip;
 struct mp_net_network aps[MP_NET_MAX],saved[MP_NET_MAX];
};
struct mp_net_request {int operation,index,value,security;char ssid[MP_NET_SSID],password[65],hostname[64];struct mp_net_ip ip;};
struct mp_network_settings;
struct mp_network_settings *mp_network_settings_open(void);
void mp_network_settings_close(struct mp_network_settings *);
int mp_network_settings_fd(const struct mp_network_settings *);
int mp_network_settings_poll(struct mp_network_settings *);
int mp_network_settings_request(struct mp_network_settings *,const struct mp_net_request *);
const struct mp_net_snapshot *mp_network_settings_snapshot(const struct mp_network_settings *);
const char *mp_network_validate_join(const char *,const char *,int);
const char *mp_network_validate_ip(const struct mp_net_ip *);
int mp_network_hostname_valid(const char *);
/* Pure parsers are shared with synthetic checks; no system state changes. */
unsigned mp_network_parse_scan(char *,struct mp_net_network *,unsigned);
#endif
