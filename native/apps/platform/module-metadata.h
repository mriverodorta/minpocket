/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_PLATFORM_MODULE_METADATA_H
#define MP_PLATFORM_MODULE_METADATA_H
#include "module-file.h"
#include <json-c/json.h>

struct mp_module_record {
    const char *path, *sha256;
    uint64_t bytes;
};

/* Validate the entire declaration even when the caller requests one key.
 * Strict JSON reading and duplicate-key rejection remain the caller's job. */
static int mp_module_metadata(json_object *manifest, const char *requested,
                              struct mp_module_record *out)
{
    json_object *modules = NULL;
    int found = 0;
    if (!manifest || !json_object_is_type(manifest, json_type_object) ||
        (requested && (!mp_module_key_valid(requested) || !out)))
        goto invalid;
    if (!json_object_object_get_ex(manifest, "modules", &modules)) {
        if (!requested) return 0;
        errno = ENOENT; return -1;
    }
    if (!modules || !json_object_is_type(modules, json_type_object) ||
        json_object_object_length(modules) < 1 ||
        (unsigned)json_object_object_length(modules) > MP_MODULE_COUNT)
        goto invalid;
    const char *paths[MP_MODULE_COUNT];
    unsigned count = 0;
    json_object_object_foreach(modules, key, value) {
        json_object *path = NULL, *bytes = NULL, *sha = NULL;
        if (!mp_module_key_valid(key) || !value ||
            !json_object_is_type(value, json_type_object) ||
            json_object_object_length(value) != 3 ||
            !json_object_object_get_ex(value, "path", &path) ||
            !json_object_object_get_ex(value, "bytes", &bytes) ||
            !json_object_object_get_ex(value, "sha256", &sha) ||
            !json_object_is_type(path, json_type_string) ||
            !json_object_is_type(bytes, json_type_int) ||
            !json_object_is_type(sha, json_type_string))
            goto invalid;
        const char *name = json_object_get_string(path), *digest = json_object_get_string(sha);
        int64_t size = json_object_get_int64(bytes);
        if ((size_t)json_object_get_string_len(path) != strlen(name) ||
            (size_t)json_object_get_string_len(sha) != strlen(digest) ||
            !mp_module_path_valid(name) || !mp_module_digest_valid(digest) ||
            size < 1 || (uint64_t)size > MP_MODULE_LIMIT)
            goto invalid;
        for (unsigned i = 0; i < count; ++i)
            if (!strcmp(paths[i], name)) goto invalid;
        paths[count++] = name;
        if (requested && !strcmp(requested, key)) {
            *out = (struct mp_module_record){name, digest, (uint64_t)size};
            found = 1;
        }
    }
    if (requested && !found) { errno = ENOENT; return -1; }
    return 0;
invalid:
    errno = EINVAL;
    return -1;
}

/* Installation-time verification. The runtime repeats verification into the
 * exact descriptor to be executed, rather than trusting a prior path check. */
static int mp_module_validate_files(int rootfd, json_object *manifest)
{
    if (mp_module_metadata(manifest, NULL, NULL)) return -1;
    json_object *modules = NULL;
    if (!json_object_object_get_ex(manifest, "modules", &modules)) return 0;
    json_object_object_foreach(modules, key, value) {
        (void)value;
        struct mp_module_record record;
        if (mp_module_metadata(manifest, key, &record)) return -1;
        int fd = mp_module_seal_at(rootfd, record.path, record.bytes, record.sha256);
        if (fd < 0) return -1;
        close(fd);
    }
    return 0;
}
#endif
