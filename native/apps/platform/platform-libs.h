/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_PLATFORM_LIBS_H
#define MP_PLATFORM_LIBS_H
/* Libraries loaded on demand (owner decision 2026-12-01: appctl is one apt-style command whose
 * subcommands load only what they use). Include this header instead of linking the library: every
 * call below resolves through dlopen() at its first use, and its pointer type is taken from the
 * library's own declaration with __typeof__, so the compiler still checks each call.
 * A library that cannot be loaded fails only the command that needs it. */
#include <archive.h>
#include <archive_entry.h>
#include <mbedtls/sha256.h>

#define MP_LIBARCHIVE_SONAME "libarchive.so.13"
#define MP_MBEDCRYPTO_SONAME "libmbedcrypto.so.16"

#define MP_ARCHIVE_SYMBOLS(X) \
 X(archive_entry_filetype) X(archive_entry_hardlink) X(archive_entry_is_encrypted) \
 X(archive_entry_pathname) X(archive_entry_perm) X(archive_entry_set_gid) X(archive_entry_set_pathname) \
 X(archive_entry_set_perm) X(archive_entry_set_uid) X(archive_entry_size) X(archive_entry_symlink) \
 X(archive_error_string) X(archive_read_data_block) X(archive_read_data_skip) X(archive_read_free) \
 X(archive_read_new) X(archive_read_next_header) X(archive_read_open_filename) \
 X(archive_read_support_filter_none) X(archive_read_support_format_zip) X(archive_write_data_block) \
 X(archive_write_disk_new) X(archive_write_disk_set_options) X(archive_write_finish_entry) \
 X(archive_write_free) X(archive_write_header)
#define MP_CRYPTO_SYMBOLS(X) \
 X(mbedtls_sha256) X(mbedtls_sha256_init) X(mbedtls_sha256_starts) X(mbedtls_sha256_update) \
 X(mbedtls_sha256_finish) X(mbedtls_sha256_free)

#define MP_LIB_MEMBER(name) __typeof__(name) *name;
struct mp_archive_api {MP_ARCHIVE_SYMBOLS(MP_LIB_MEMBER)};
struct mp_crypto_api {MP_CRYPTO_SYMBOLS(MP_LIB_MEMBER)};
#undef MP_LIB_MEMBER
/* Load on first use; on failure print the reason and exit(1) like every other appctl failure. */
const struct mp_archive_api *mp_archive_api(void);
const struct mp_crypto_api *mp_crypto_api(void);

#ifndef MP_PLATFORM_LIBS_IMPLEMENTATION
#define archive_entry_filetype (mp_archive_api()->archive_entry_filetype)
#define archive_entry_hardlink (mp_archive_api()->archive_entry_hardlink)
#define archive_entry_is_encrypted (mp_archive_api()->archive_entry_is_encrypted)
#define archive_entry_pathname (mp_archive_api()->archive_entry_pathname)
#define archive_entry_perm (mp_archive_api()->archive_entry_perm)
#define archive_entry_set_gid (mp_archive_api()->archive_entry_set_gid)
#define archive_entry_set_pathname (mp_archive_api()->archive_entry_set_pathname)
#define archive_entry_set_perm (mp_archive_api()->archive_entry_set_perm)
#define archive_entry_set_uid (mp_archive_api()->archive_entry_set_uid)
#define archive_entry_size (mp_archive_api()->archive_entry_size)
#define archive_entry_symlink (mp_archive_api()->archive_entry_symlink)
#define archive_error_string (mp_archive_api()->archive_error_string)
#define archive_read_data_block (mp_archive_api()->archive_read_data_block)
#define archive_read_data_skip (mp_archive_api()->archive_read_data_skip)
#define archive_read_free (mp_archive_api()->archive_read_free)
#define archive_read_new (mp_archive_api()->archive_read_new)
#define archive_read_next_header (mp_archive_api()->archive_read_next_header)
#define archive_read_open_filename (mp_archive_api()->archive_read_open_filename)
#define archive_read_support_filter_none (mp_archive_api()->archive_read_support_filter_none)
#define archive_read_support_format_zip (mp_archive_api()->archive_read_support_format_zip)
#define archive_write_data_block (mp_archive_api()->archive_write_data_block)
#define archive_write_disk_new (mp_archive_api()->archive_write_disk_new)
#define archive_write_disk_set_options (mp_archive_api()->archive_write_disk_set_options)
#define archive_write_finish_entry (mp_archive_api()->archive_write_finish_entry)
#define archive_write_free (mp_archive_api()->archive_write_free)
#define archive_write_header (mp_archive_api()->archive_write_header)
#define mbedtls_sha256 (mp_crypto_api()->mbedtls_sha256)
#define mbedtls_sha256_init (mp_crypto_api()->mbedtls_sha256_init)
#define mbedtls_sha256_starts (mp_crypto_api()->mbedtls_sha256_starts)
#define mbedtls_sha256_update (mp_crypto_api()->mbedtls_sha256_update)
#define mbedtls_sha256_finish (mp_crypto_api()->mbedtls_sha256_finish)
#define mbedtls_sha256_free (mp_crypto_api()->mbedtls_sha256_free)
#endif
#endif
