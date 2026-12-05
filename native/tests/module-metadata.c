/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "apps/platform/module-metadata.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static const char record[] = "{\"path\":\"modules/menu.so\",\"bytes\":3,\"sha256\":\"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\"}";
static json_object *manifest(void)
{
    json_object *m = json_object_new_object(), *modules = json_object_new_object();
    json_object_object_add(modules, "menu-xmb", json_tokener_parse(record));
    json_object_object_add(m, "modules", modules);
    return m;
}
static void reject(json_object *m)
{
    assert(mp_module_metadata(m, NULL, NULL) < 0 && errno == EINVAL);
    json_object_put(m);
}
int main(void)
{
    assert(geteuid() == 0);
    struct mp_module_record out;
    json_object *m = manifest(), *modules = NULL, *r = NULL;
    assert(!mp_module_metadata(m, "menu-xmb", &out));
    assert(!strcmp(out.path, "modules/menu.so") && out.bytes == 3);
    assert(mp_module_metadata(m, "absent", &out) < 0 && errno == ENOENT);
    assert(mp_module_metadata(m, "menu-xmb", NULL) < 0 && errno == EINVAL);
    json_object_put(m);
    m = json_object_new_object();
    assert(!mp_module_metadata(m, NULL, NULL));
    assert(mp_module_metadata(m, "menu-xmb", &out) < 0 && errno == ENOENT);
    json_object_put(m);
    const char *wrong[] = {"null", "[]", "true", "{}", "1", "\"bad\""};
    for (unsigned i = 0; i < sizeof wrong / sizeof *wrong; ++i) {
        m = json_object_new_object();
        json_object_object_add(m, "modules", json_tokener_parse(wrong[i]));
        reject(m);
    }
    const char *fields[] = {"path", "bytes", "sha256"};
    for (unsigned i = 0; i < 3; ++i) {
        m = manifest(); json_object_object_get_ex(m, "modules", &modules);
        json_object_object_get_ex(modules, "menu-xmb", &r);
        json_object_object_del(r, fields[i]); reject(m);
        m = manifest(); json_object_object_get_ex(m, "modules", &modules);
        json_object_object_get_ex(modules, "menu-xmb", &r);
        json_object_object_add(r, fields[i], json_object_new_boolean(1)); reject(m);
    }
    const char *bad_paths[] = {"../bad", "/absolute", "a//b", "./bad", "a/../b", ""};
    for (unsigned i = 0; i < sizeof bad_paths / sizeof *bad_paths; ++i) {
        m = manifest(); json_object_object_get_ex(m, "modules", &modules);
        json_object_object_get_ex(modules, "menu-xmb", &r);
        json_object_object_add(r, "path", json_object_new_string(bad_paths[i])); reject(m);
    }
    m = manifest(); json_object_object_get_ex(m, "modules", &modules);
    json_object_object_get_ex(modules, "menu-xmb", &r);
    json_object_object_add(r, "unexpected", json_object_new_int(1)); reject(m);
    m = manifest(); json_object_object_get_ex(m, "modules", &modules);
    json_object_object_get_ex(modules, "menu-xmb", &r);
    json_object_object_add(r, "path", json_object_new_string_len("a\0b", 3)); reject(m);
    int64_t sizes[] = {-1, 0, MP_MODULE_LIMIT + 1LL, INT64_MAX};
    for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; ++i) {
        m = manifest(); json_object_object_get_ex(m, "modules", &modules);
        json_object_object_get_ex(modules, "menu-xmb", &r);
        json_object_object_add(r, "bytes", json_object_new_int64(sizes[i])); reject(m);
    }
    m = manifest(); json_object_object_get_ex(m, "modules", &modules);
    json_object_object_add(modules, "second", json_tokener_parse(record)); reject(m);
    m = manifest(); json_object_object_get_ex(m, "modules", &modules);
    json_object_object_add(modules, "../bad", json_tokener_parse(record)); reject(m);
    m = manifest(); json_object_object_get_ex(m, "modules", &modules);
    for (unsigned i = 1; i < 17; ++i) {
        char key[32], path[64]; snprintf(key, sizeof key, "module-%u", i);
        snprintf(path, sizeof path, "modules/menu-%u.so", i);
        r = json_tokener_parse(record);
        json_object_object_add(r, "path", json_object_new_string(path));
        json_object_object_add(modules, key, r);
    }
    reject(m);
    char temp[] = "/tmp/minpocket-module-metadata-XXXXXX"; assert(mkdtemp(temp));
    int root = open(temp, O_RDONLY | O_DIRECTORY | O_CLOEXEC); assert(root >= 0);
    assert(!mkdirat(root, "modules", 0755));
    int dir = openat(root, "modules", O_RDONLY | O_DIRECTORY | O_CLOEXEC); assert(dir >= 0);
    int fd = openat(dir, "menu.so", O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    assert(fd >= 0 && write(fd, "abc", 3) == 3); close(fd);
    m = manifest(); assert(!mp_module_validate_files(root, m));
    assert(!unlinkat(dir, "menu.so", 0));
    assert(mp_module_validate_files(root, m) < 0 && errno == ENOENT);
    json_object_put(m); close(dir); assert(!unlinkat(root, "modules", AT_REMOVEDIR));
    close(root); assert(!rmdir(temp));
    puts("Module metadata: optional schema, count/type/path/hash/size limits, duplicate paths, embedded NUL and actual file validation passed.");
    return 0;
}
