/* SPDX-License-Identifier: GPL-2.0-only */
#define main event_monitor_main
#include "../dev-wifi-events.c"
#undef main
#include <assert.h>
int main(void)
{
 char connected[]="<3>CTRL-EVENT-CONNECTED - Connection completed";
 char disconnected[]="<3>CTRL-EVENT-DISCONNECTED bssid=fixture reason=4 locally_generated=1";
 char unrelated[]="<3>CTRL-EVENT-SCAN-RESULTS";
 char embedded[]="<3>CTRL-EVENT-SSID-TEMP-DISABLED ssid=CTRL-EVENT-CONNECTED ";
 char malformed[]="<3CTRL-EVENT-CONNECTED ";
 assert(!strcmp(station_event(connected),"station-connected"));
 assert(!strcmp(station_event(disconnected),"station-disconnected"));
 assert(!station_event(unrelated)&&!station_event(embedded)&&!station_event(malformed));
 puts("Wi-Fi event monitor: connected/disconnected events and unrelated/malformed event rejection passed.");return 0;
}
