/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_UI_DIRECTORY_H
#define MP_UI_DIRECTORY_H
#include <stddef.h>
#include <stdint.h>

enum { MP_DIR_MAX_DEPTH=48 };
enum mp_dir_kind { MP_DIR_FOLDER, MP_DIR_FILE, MP_DIR_OTHER };

struct mp_dir_entry {
    char name[256];
    uint64_t size;
    unsigned marked;
    enum mp_dir_kind kind;
};

struct mp_directory {
    unsigned volume,depth,limited;
    int descriptors[MP_DIR_MAX_DEPTH];
    char names[MP_DIR_MAX_DEPTH][256];
    struct mp_dir_entry *entries;
    size_t count,cursor;
};

void mp_ui_directory_close(struct mp_directory *);
int mp_ui_directory_open(struct mp_directory *,const char *root,unsigned volume);
int mp_ui_directory_refresh(struct mp_directory *);
int mp_ui_directory_enter(struct mp_directory *);
int mp_ui_directory_parent(struct mp_directory *);
int mp_ui_directory_fd(const struct mp_directory *);
int mp_ui_directory_writable(const struct mp_directory *);
void mp_ui_directory_select(struct mp_directory *,size_t index);
#endif
