// SPDX-License-Identifier: GPL-2.0-only
#ifndef FM_COPY_FILES_H
#define FM_COPY_FILES_H
#include "transfer.h"
#include <stdatomic.h>
enum copy_choice { COPY_WAIT, COPY_SKIP, COPY_REPLACE, COPY_MERGE, COPY_CANCEL };
struct copy_state {
    enum copy_choice (*conflict)(void *, const char *, int);
    void *context;
    atomic_uint percent;
    atomic_bool cancel;
    unsigned completed, skipped, renamed; /* renamed: names changed for exFAT/FAT targets */
};
int copy_files(const struct transfer_message *, const int folders[2], struct copy_state *);
#endif
