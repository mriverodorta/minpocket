/* SPDX-License-Identifier: GPL-2.0-only */
#include "screenscraper-auth.h"
#include <stddef.h>
#ifdef MP_SCREENSCRAPER_APP_AUTH
#include "screenscraper-build-auth.inc"
_Static_assert(sizeof mp_ss_id_data <= 256, "Application identifier is too long");
_Static_assert(sizeof mp_ss_password_data <= 256, "Application password is too long");
_Static_assert(sizeof mp_ss_id_data == sizeof mp_ss_id_pad, "Invalid identifier data");
_Static_assert(sizeof mp_ss_password_data == sizeof mp_ss_password_pad, "Invalid password data");
#endif

void mp_ss_app_auth_clear(struct mp_ss_app_auth *auth)
{
    if (!auth) return;
    volatile unsigned char *p = (volatile unsigned char *)auth;
    for (size_t i = 0; i < sizeof *auth; i++) p[i] = 0;
}

bool mp_ss_app_auth_read(struct mp_ss_app_auth *out)
{
    if (!out) return false;
    mp_ss_app_auth_clear(out);
#ifdef MP_SCREENSCRAPER_APP_AUTH
    for (size_t i = 0; i < sizeof mp_ss_id_data; i++)
        out->id[i] = (char)(mp_ss_id_data[i] ^ mp_ss_id_pad[i]);
    for (size_t i = 0; i < sizeof mp_ss_password_data; i++)
        out->password[i] = (char)(mp_ss_password_data[i] ^ mp_ss_password_pad[i]);
    return true;
#else
    return false;
#endif
}
