// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_DEV_NETWORK_H
#define MP_DEV_NETWORK_H

#include <netinet/in.h>

struct mp1_dev_network {
    int available;
    int wifi;
    int ssh;
    int ssh_running;
    int wifi_sleep_available,wifi_sleep,wifi_sleep_applied;
    char ssh_error[160],wifi_sleep_error[160];
    char address[INET_ADDRSTRLEN];
};

void mp1_dev_network_read(struct mp1_dev_network *network);
int mp1_dev_network_set(int ssh, int enabled);
int mp1_dev_network_sleep_set(int enabled);
int mp1_dev_network_ready(void);
int mp1_dev_network_link(int ready);
int mp1_dev_network_suspend(void);
void mp1_dev_network_wake(void);

#endif
