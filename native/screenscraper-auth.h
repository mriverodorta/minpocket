/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SCREENSCRAPER_AUTH_H
#define MP_SCREENSCRAPER_AUTH_H
#include <stdbool.h>

/* User account credentials are supplied separately by the future API client. */
struct mp_ss_app_auth {
    char id[256];
    char password[256];
};

/* Decode on demand, never during launcher startup. False in unprovisioned builds.
 * A distributed binary cannot keep these values secret from its owner.
 * Never log this struct or URLs containing authentication query parameters. */
bool mp_ss_app_auth_read(struct mp_ss_app_auth *out);
void mp_ss_app_auth_clear(struct mp_ss_app_auth *auth);
#endif
