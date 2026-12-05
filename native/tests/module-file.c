/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "apps/platform/module-file.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include "module-consumer.h"

static const char digest[] = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
static void denied(int root, const char *path, uint64_t bytes, const char *sha, int error)
{
    int fd = mp_module_seal_at(root, path, bytes, sha);
    assert(fd == -1 && errno == error);
}
int main(void)
{
    assert(geteuid() == 0); /* Synthetic root-owned fixtures inside Linux container. */
    assert(mp_module_key_valid("menu-xmb") && !mp_module_key_valid("../menu"));
    assert(!mp_module_key_valid("") && !mp_module_key_valid(".."));
    char temp[] = "/tmp/minpocket-module-test-XXXXXX";
    assert(mkdtemp(temp));
    int root = open(temp, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    assert(root >= 0 && !mkdirat(root, "modules", 0755));
    int dir = openat(root, "modules", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    assert(dir >= 0);
    int source = openat(dir, "menu.so", O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    assert(source >= 0 && write(source, "abc", 3) == 3);
    int sealed = mp_module_seal_at(root, "modules/menu.so", 3, digest);
    assert(sealed >= 0);
    assert(fcntl(sealed, F_GET_SEALS) == (F_SEAL_SEAL | F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK));
    module_consumer_check(sealed);
    assert(pwrite(sealed, "x", 1, 0) < 0 && errno == EPERM);
    assert(ftruncate(sealed, 2) < 0 && errno == EPERM);
    assert(ftruncate(sealed, 4) < 0 && errno == EPERM);
    assert(mmap(NULL, 4096, PROT_WRITE, MAP_SHARED, sealed, 0) == MAP_FAILED && errno == EPERM);
    assert(pwrite(source, "bad", 3, 0) == 3);
    char data[4] = {0};
    assert(pread(sealed, data, 3, 0) == 3 && !strcmp(data, "abc"));
    denied(root, "modules/menu.so", 3, digest, EBADMSG);
    assert(pwrite(source, "abc", 3, 0) == 3);
    denied(root, "modules/menu.so", 2, digest, EINVAL);
    denied(root, "modules/menu.so", 0, digest, EINVAL);
    denied(root, "modules/menu.so", MP_MODULE_LIMIT + 1ULL, digest, EINVAL);
    denied(root, "../menu.so", 3, digest, EINVAL);
    denied(root, "/modules/menu.so", 3, digest, EINVAL);
    denied(root, "modules//menu.so", 3, digest, EINVAL);
    denied(root, "modules/./menu.so", 3, digest, EINVAL);
    denied(root, "modules/menu.so", 3, "BAD", EINVAL);
    denied(root, "modules/missing.so", 3, digest, ENOENT);
    assert(!symlinkat("menu.so", dir, "link.so"));
    denied(root, "modules/link.so", 3, digest, ELOOP);
    assert(!symlinkat("modules", root, "linked-dir"));
    assert(mp_module_seal_at(root, "linked-dir/menu.so", 3, digest) == -1);
    assert(!mkfifoat(dir, "pipe.so", 0600));
    denied(root, "modules/pipe.so", 3, digest, EACCES);
    denied(root, "modules", 3, digest, EACCES);
    assert(!fchmod(source, 0664));
    denied(root, "modules/menu.so", 3, digest, EACCES);
    assert(!fchmod(source, 0644) && !fchown(source, 2000, 2000));
    denied(root, "modules/menu.so", 3, digest, EACCES);
    assert(!fchown(source, 0, 0) && !fchmod(dir, 0775));
    denied(root, "modules/menu.so", 3, digest, EACCES);
    assert(!fchmod(dir, 0755) && !fchmod(root, 0777));
    denied(root, "modules/menu.so", 3, digest, EACCES);
    assert(!fchmod(root, 0700));
    assert(!linkat(dir, "menu.so", dir, "alias.so", 0));
    denied(root, "modules/menu.so", 3, digest, EINVAL);
    assert(!unlinkat(dir, "alias.so", 0));
    close(sealed); close(source);
    assert(!unlinkat(dir, "menu.so", 0) && !unlinkat(dir, "link.so", 0));
    assert(!unlinkat(dir, "pipe.so", 0) && !unlinkat(root, "linked-dir", 0));
    close(dir);
    assert(!unlinkat(root, "modules", AT_REMOVEDIR));
    close(root); assert(!rmdir(temp));
    puts("Module bytes: bounded root-owned paths, SHA256, exact sealed copy, mutation and type/size/ownership failures passed.");
    return 0;
}
