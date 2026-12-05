/* SPDX-License-Identifier: GPL-2.0-only */
/* Developer keys on Data are trusted only when root-owned and private (native/services.c). Run as root (builder). */
#define DATA "/tmp/minpocket-services-fixture"
#define main services_main
#include "../services.c"
#undef main
#include <assert.h>

static void put(const char *name, const char *text, uid_t uid, mode_t mode)
{
    char path[256];
    snprintf(path, sizeof path, KEYS "/%s", name);
    FILE *f = fopen(path, "w");
    assert(f && fputs(text, f) >= 0 && !fclose(f));
    assert(!chown(path, uid, uid) && !chmod(path, mode));
}

static int ssh_ok(void)
{
    int dir = open_keys();
    if (dir < 0)
        return 0;
    static char buffer[KEY_LIMIT];
    ssize_t n = read_key(dir, "authorized_keys", buffer, sizeof buffer);
    close(dir);
    return n > 0 && key_list_valid(buffer);
}

int main(void)
{
    assert(!geteuid());
    (void)system("rm -rf " DATA);
    assert(!mkdir(DATA, 0770) && !chown(DATA, 2000, 2000));
    assert(!ssh_ok());                                             /* no folder */
    assert(!mkdir(KEYS, 0700));
    put("authorized_keys", "ssh-ed25519 AAAAfixture\n", 0, 0600);
    assert(ssh_ok());                                              /* root:root 0700 / 0600 */
    assert(!chmod(KEYS, 0750) && !ssh_ok() && !chmod(KEYS, 0700)); /* group access on the folder */
    assert(!chown(KEYS, 2000, 2000) && !ssh_ok() && !chown(KEYS, 0, 0)); /* app-owned folder */
    put("authorized_keys", "ssh-ed25519 AAAAfixture\n", 2000, 0600);
    assert(!ssh_ok());                                             /* app-owned file */
    put("authorized_keys", "ssh-ed25519 AAAAfixture\n", 0, 0640);
    assert(!ssh_ok());                                             /* group-readable file */
    put("authorized_keys", "ssh-ed25519 AAAAfixture\n", 0, 0600);
    assert(!link(KEYS "/authorized_keys", DATA "/alias") && !ssh_ok()); /* second hard link */
    assert(!unlink(DATA "/alias") && ssh_ok());
    assert(!rename(KEYS "/authorized_keys", DATA "/real") && !symlink(DATA "/real", KEYS "/authorized_keys"));
    assert(!ssh_ok());                                             /* symlinked file */
    assert(!unlink(KEYS "/authorized_keys") && !rename(DATA "/real", KEYS "/authorized_keys") && ssh_ok());
    assert(!rename(KEYS, DATA "/keys") && !symlink(DATA "/keys", KEYS) && !ssh_ok()); /* symlinked folder */
    assert(!unlink(KEYS) && !rename(DATA "/keys", KEYS) && ssh_ok());
    put("authorized_keys", "ssh-ed25519 \001bad\n", 0, 0600);
    assert(!ssh_ok());                                             /* control characters */
    put("authorized_keys", "\n\n", 0, 0600);
    assert(!ssh_ok());                                             /* no key line */
    (void)system("rm -rf " DATA);
    puts("Developer keys: root-only folder and files required; app-owned, shared, linked and malformed keys rejected.");
    return 0;
}
