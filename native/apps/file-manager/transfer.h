// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_FILE_TRANSFER_H
#define MP_FILE_TRANSFER_H
#include "browser.h"
#define FM_COPY_EVENT "org.minpocket.file-manager.copy"
#define FM_TRANSFER_ID "org.minpocket.file-transfers"
struct transfer_message {
    unsigned count;
    char names[FM_COPY_LIMIT][256];
};
int fm_send_copy(void *client, const struct fm_copy_request *request);
int fm_transfer_listener(void);
int fm_transfer_mark_active(void);
bool fm_transfer_active(void);
int fm_transfer_receive(int connection, int fds[2], struct transfer_message *);
#endif
