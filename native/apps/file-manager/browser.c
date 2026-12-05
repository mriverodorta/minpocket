// SPDX-License-Identifier: GPL-2.0-only
#ifdef __linux__
#define _GNU_SOURCE
#endif
#define _DARWIN_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunknown-pragmas"
#include "../../sdk/include/minpocket-controls.h"
#include "../../sdk/include/minpocket-document.h"
#include "../../sdk/include/minpocket-ui.h"
#pragma GCC diagnostic pop
#include "../../button-prompts.h"
#include "../../pixel.h"
#include "browser.h"
#define mp_icon_font_folder fm_folder_icon
#include "icons.h"
#undef mp_icon_font_folder
#include "../../sdk/ui/directory.h"
#include "../../button-prompts-extended.h"
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

enum {
    BROWSER_INSET = 10, BROWSER_GAP = 8, PANE_GAP = 10, PANE_SECTION_GAP = 6,
    TITLE_FONT = 28, PATH_FONT = 16, SUMMARY_FONT = 15, TEXT_LINE_INSET = 6,
    PANE_HEADER_HEIGHT = 48, FOOTER_HEIGHT = 30, ROW_HEIGHT = 39,
    PANE_WIDTH = (FM_WIDTH - 2 * BROWSER_INSET - PANE_GAP) / 2,
    LIST_HEIGHT = FM_HEIGHT - 2 * BROWSER_INSET - 3 * BROWSER_GAP -
        TITLE_FONT - PATH_FONT - SUMMARY_FONT - 3 * TEXT_LINE_INSET -
        FOOTER_HEIGHT - PANE_HEADER_HEIGHT - 2 * PANE_SECTION_GAP,
    ROWS = LIST_HEIGHT / ROW_HEIGHT,
    ROW_LEFT = 10, ROW_RIGHT = 20, COLUMN_GAP = 8, SIZE_COLUMN_WIDTH = 92,
    NAME_WIDTH = PANE_WIDTH - ROW_LEFT - ROW_RIGHT - MP_PIXELARTICON_FONT_SIZE -
        SIZE_COLUMN_WIDTH - 2 * COLUMN_GAP,
    NAME_FONT = 17, NAME_SCROLL_STEP = 28,
    SCROLLBAR_WIDTH = 2, THUMB_MIN = 18,
};
enum overlay { NONE, STORAGE, ACTIONS, DETAILS, EXIT, COPY };

struct pane {
    struct mp_directory tree;
    size_t first;
    unsigned name_scroll;
    char sizes[ROWS][24], display[ROWS][256], heading[256], summary[80];
};

struct fm_browser {
    uint64_t style_generation;
    const char *roots[3];
    struct pane panes[2];
    unsigned active, overlay, choice;
    bool copy_active;
    char notice[96], path[256], detail_size[40], detail[256];
    mp_ui_document *document;
    int layout_failed;
    fm_copy_fn copy;
    void *copy_context;
    int (*storage)(void *,enum fm_storage_op);
    void *storage_context;
    mp_keyboard *keyboard;
    mp_keyboard_notice_fn keyboard_notice;
    void *notice_context;
    char rename_source[256], rename_label[276];
};

static struct pane *current(struct fm_browser *b)
{
    return &b->panes[b->active];
}

static void warn(struct fm_browser *b, const char *message)
{
    snprintf(b->notice, sizeof b->notice, "%s", message);
}

static void update_scroll(struct pane *p)
{
    size_t last_first = p->tree.count > ROWS ? p->tree.count - ROWS : 0;
    if (p->first > last_first)
        p->first = last_first;
    if (p->tree.cursor < p->first)
        p->first = p->tree.cursor;
    else if (p->tree.cursor - p->first >= ROWS)
        p->first = p->tree.cursor - ROWS + 1;
}

static size_t copy_label(char *out, size_t capacity, const char *text)
{
    size_t length = 0;
    for (; text[length] && length + 1 < capacity; length++)
        out[length] = (unsigned char)text[length] < 32 ? '?' : text[length];
    out[length] = 0;
    return length;
}

static void scroll_name(struct pane *p, bool right)
{
    if (!p->tree.count)
        return;
    char name[sizeof p->display[0]];
    copy_label(name, sizeof name, p->tree.entries[p->tree.cursor].name);
    unsigned width = mp_font_width_px(name, NAME_FONT);
    if (width <= NAME_WIDTH)
        return;

    unsigned limit = width - NAME_WIDTH;
    if (right) {
        unsigned next = p->name_scroll + NAME_SCROLL_STEP;
        p->name_scroll = next < limit ? next : limit;
    } else {
        p->name_scroll = p->name_scroll > NAME_SCROLL_STEP ? p->name_scroll - NAME_SCROLL_STEP : 0;
    }
}

enum { VOLUME_PRIMARY, VOLUME_SD2, VOLUME_GAMES };
static const char *volume_name(unsigned index)
{
    return index == VOLUME_GAMES ? "Games card" : index == VOLUME_SD2 ? "Second SD card" : "Primary storage";
}

static bool games_present(const struct fm_browser *b)
{
    struct stat st;
    return b->roots[VOLUME_GAMES] && !stat(b->roots[VOLUME_GAMES], &st) && S_ISDIR(st.st_mode);
}

static bool games_readonly(const struct fm_browser *b)
{
    struct statvfs fs;
    return games_present(b) && !statvfs(b->roots[VOLUME_GAMES], &fs) && (fs.f_flag & ST_RDONLY);
}

/* The SDK treats every non-primary volume root as a system container (true for SD2, whose root
 * holds one folder per mounted volume). The games card root is a real folder: check it directly. */
static bool destination_writable(const struct fm_browser *b, const struct pane *p)
{
    if (p->tree.volume != VOLUME_GAMES)
        return mp_ui_directory_writable(&p->tree);
    int fd = mp_ui_directory_fd(&p->tree);
    struct statvfs fs;
    return fd >= 0 && !games_readonly(b) && !fstatvfs(fd, &fs) && !(fs.f_flag & ST_RDONLY) &&
           !faccessat(fd, ".", W_OK | X_OK, 0);
}

/* Places entries in menu order. Storage actions appear only with a system storage handler. */
enum place { PLACE_PRIMARY, PLACE_GAMES, PLACE_SD2, PLACE_GAMES_WRITABLE, PLACE_GAMES_READONLY,
             PLACE_SD2_MOUNT, PLACE_SD2_EJECT };
static unsigned places(const struct fm_browser *b, enum place out[7])
{
    unsigned count = 0;
    bool games = games_present(b);
    out[count++] = PLACE_PRIMARY;
    if (games) out[count++] = PLACE_GAMES;
    out[count++] = PLACE_SD2;
    if (b->storage) {
        if (games) out[count++] = games_readonly(b) ? PLACE_GAMES_WRITABLE : PLACE_GAMES_READONLY;
        out[count++] = PLACE_SD2_MOUNT;
        out[count++] = PLACE_SD2_EJECT;
    }
    return count;
}

static int open_volume(struct fm_browser *b,struct pane *p,unsigned index)
{
    if(mp_ui_directory_open(&p->tree,b->roots[index],index)){
        warn(b,index==VOLUME_GAMES?"The games card is unavailable.":index?"SD2 is unavailable.":"Primary storage is unavailable.");
        return -1;
    }
    p->first = 0;
    p->name_scroll = 0;
    update_scroll(p);
    warn(b,p->tree.limited?"Showing up to 65,536 entries.":"");
    return 0;
}

void fm_storage_handler(struct fm_browser *b,int (*request)(void *,enum fm_storage_op),void *context)
{
    b->storage=request;
    b->storage_context=context;
}

void fm_storage_result(struct fm_browser *b,enum fm_storage_op op,int error)
{
    int games=op==FM_GAMES_WRITABLE||op==FM_GAMES_READONLY;
    if(error==EBUSY)warn(b,games?"The games card is busy. Wait for transfers.":"SD2 is busy. Close files or wait for transfers.");
    else if(error)warn(b,strerror(error));
    else warn(b,op==FM_GAMES_WRITABLE?"Games card is writable until File Manager exits.":
                op==FM_GAMES_READONLY?"Games card is read-only.":
                op==FM_SD2_EJECT?"SD2 is safe to remove.":"SD2 mounted.");
    if(games&&!error)
        for(unsigned i=0;i<2;i++)
            if(b->panes[i].tree.volume==VOLUME_GAMES&&b->panes[i].tree.depth)
                (void)mp_ui_directory_refresh(&b->panes[i].tree);
}

static void cursor(struct pane *p,size_t index)
{
    size_t before = p->tree.cursor;
    mp_ui_directory_select(&p->tree,index);
    if (before != p->tree.cursor)
        p->name_scroll = 0;
    update_scroll(p);
}

static void parent(struct fm_browser *b)
{
    struct pane *p=current(b);
    if(p->tree.depth<2){b->overlay=EXIT;return;}
    if(mp_ui_directory_parent(&p->tree)){
        warn(b,"Could not read the parent folder.");
        return;
    }
    p->first = 0;
    p->name_scroll = 0;
    update_scroll(p);
    warn(b,p->tree.limited?"Showing up to 65,536 entries.":"");
}

static void enter(struct fm_browser *b)
{
    struct pane *p=current(b);
    if(!p->tree.count)return;
    if(p->tree.entries[p->tree.cursor].kind!=MP_DIR_FOLDER){b->overlay=DETAILS;return;}
    if(mp_ui_directory_enter(&p->tree)){
        warn(b,errno==ENAMETOOLONG?"Folder nesting limit reached.":"Could not open this folder.");
        return;
    }
    p->first = 0;
    p->name_scroll = 0;
    update_scroll(p);
    warn(b,p->tree.limited?"Showing up to 65,536 entries.":"");
}

static size_t marked(const struct pane *p)
{
    size_t count = 0;
    for (size_t i = 0; i < p->tree.count; i++)
        count += p->tree.entries[i].marked;
    return count;
}

void fm_copy_handler(struct fm_browser *b, fm_copy_fn copy, void *context)
{
    b->copy = copy;
    b->copy_context = context;
}

bool fm_exit_dialog_open(const struct fm_browser *b)
{
    return b->overlay == EXIT;
}

bool fm_set_copy_active(struct fm_browser *b, bool active)
{
    bool changed = b->copy_active != active;
    b->copy_active = active;
    return changed;
}

static int start_copy(struct fm_browser *b)
{
    struct pane *p = current(b), *target = &b->panes[b->active ^ 1];
    struct fm_copy_request request = {0};
    if (!b->copy || !p->tree.depth || !target->tree.depth || !destination_writable(b, target))
        return -1;
    request.source = p->tree.descriptors[p->tree.depth - 1];
    request.target = target->tree.descriptors[target->tree.depth - 1];
    size_t count = marked(p);
    for (size_t i = 0; i < p->tree.count; i++) {
        if (!(count ? p->tree.entries[i].marked : i == p->tree.cursor))
            continue;
        if (request.count == FM_COPY_LIMIT || p->tree.entries[i].kind == MP_DIR_OTHER) {
            warn(b, "Select up to 32 files or folders.");
            return -1;
        }
        memcpy(request.names[request.count++], p->tree.entries[i].name,
               sizeof request.names[0]);
    }
    return request.count ? b->copy(b->copy_context, &request) : -1;
}

enum action_item { ACTION_COPY, ACTION_DETAILS, ACTION_RENAME, ACTION_REFRESH };

static unsigned action_items(const struct fm_browser *b, const struct pane *p, enum action_item *items)
{
    unsigned count = 0;
    if (p->tree.count) {
        if (b->copy)
            items[count++] = ACTION_COPY;
        items[count++] = ACTION_DETAILS;
        if (destination_writable(b, p) && b->keyboard)
            items[count++] = ACTION_RENAME;
    }
    items[count++] = ACTION_REFRESH;
    return count;
}

mp_keyboard *fm_keyboard(struct fm_browser *b) { return b->keyboard; }

void fm_keyboard_notices(struct fm_browser *b, mp_keyboard_notice_fn notice, void *context)
{
    b->keyboard_notice = notice;
    b->notice_context = context;
}

static void keyboard_notice(void *context, const char *message)
{
    struct fm_browser *b = context;
    if (b->keyboard_notice)
        b->keyboard_notice(b->notice_context, message);
}

static const char *rename_entry(void *context, const char *const *values, unsigned count)
{
    (void)count;
    struct fm_browser *b = context;
    struct pane *p = current(b);
    const char *name = values[0];
    if (!*name || !strcmp(name, ".") || !strcmp(name, "..") || strchr(name, '/'))
        return "Enter a name without a slash.";
    if (!strcmp(name, b->rename_source))
        return NULL;

    int fd = p->tree.descriptors[p->tree.depth - 1];
#ifdef __linux__
    int status = renameat2(fd, b->rename_source, fd, name, RENAME_NOREPLACE);
#elif defined(__APPLE__)
    int status = renameatx_np(fd, b->rename_source, fd, name, RENAME_EXCL);
#else
    int status = -1;
    errno = ENOTSUP;
#endif
    if (status) {
        if (errno == EEXIST || errno == ENOTEMPTY)
            return "That name already exists.";
        if (errno == EROFS || errno == EACCES || errno == EPERM)
            return "This location does not allow renaming.";
        if (errno == ENAMETOOLONG)
            return "The name is too long for this location.";
        return "Could not rename this item.";
    }

    struct pane *other = &b->panes[b->active ^ 1];
    for (unsigned i = 1; i < other->tree.depth; i++) {
        struct stat a, target;
        if (!strcmp(other->tree.names[i], b->rename_source) &&
            !fstat(fd, &a) && !fstat(other->tree.descriptors[i - 1], &target) &&
            a.st_dev == target.st_dev && a.st_ino == target.st_ino)
            snprintf(other->tree.names[i], sizeof other->tree.names[i], "%s", name);
    }
    if (other->tree.depth) {
        struct stat a, target;
        int other_fd = other->tree.descriptors[other->tree.depth - 1];
        if (!fstat(fd, &a) && !fstat(other_fd, &target) &&
            a.st_dev == target.st_dev && a.st_ino == target.st_ino) {
            size_t position = other->tree.cursor;
            if (!mp_ui_directory_refresh(&other->tree))
                cursor(other, position);
        }
    }
    p->name_scroll = 0;
    if (mp_ui_directory_refresh(&p->tree)) {
        warn(b, "Renamed. Refresh to update the list.");
    } else {
        for (size_t i = 0; i < p->tree.count; i++)
            if (!strcmp(p->tree.entries[i].name, name)) {
                cursor(p, i);
                break;
            }
    }
    return NULL;
}

static void open_rename(struct fm_browser *b, const struct mp_dir_entry *entry)
{
    snprintf(b->rename_source, sizeof b->rename_source, "%s", entry->name);
    snprintf(b->rename_label, sizeof b->rename_label, "Current name: %s", entry->name);
    struct mp_keyboard_field field = {b->rename_label, entry->name, MP_KEYBOARD_FILENAME, true};
    if (mp_keyboard_open(b->keyboard, &field, 1, entry->kind == MP_DIR_FOLDER ? "Rename folder" : "Rename file",
                         "Save", rename_entry, keyboard_notice, b))
        b->overlay = NONE;
}

int fm_key(struct fm_browser *b, enum fm_action key)
{
    struct pane *p = current(b);
    if (mp_keyboard_active(b->keyboard))
        return 0;
    if (key == FM_EXIT) {
        b->overlay = EXIT;
        return 0;
    }
    if (b->overlay) {
        if (key == FM_BACK || (key == FM_STORAGE && b->overlay == STORAGE)) {
            b->overlay = NONE;
            return 0;
        }
        if (b->overlay == EXIT)
            return key == FM_OPEN;
        if (b->overlay == DETAILS || b->overlay == COPY) {
            if (key == FM_OPEN) {
                if (b->overlay == COPY) {
                    b->notice[0] = 0;
                    if (!start_copy(b))
                        warn(b, "Copy sent to File Transfers.");
                    else if (!b->notice[0])
                        warn(b, "Could not queue this copy.");
                }
                b->overlay = NONE;
            }
            return 0;
        }
        enum action_item items[4];
        enum place place_items[7];
        unsigned count = b->overlay == STORAGE ? places(b, place_items) : action_items(b, p, items);
        if (key == FM_UP || key == FM_DOWN)
            b->choice = (b->choice + (key == FM_DOWN ? 1 : count - 1)) % count;
        if (key != FM_OPEN)
            return 0;
        if (b->overlay == STORAGE) {
            enum place place = place_items[b->choice];
            if (place == PLACE_PRIMARY || place == PLACE_GAMES || place == PLACE_SD2) {
                unsigned volume = place == PLACE_GAMES ? VOLUME_GAMES : place == PLACE_SD2 ? VOLUME_SD2 : VOLUME_PRIMARY;
                if (!open_volume(b, p, volume))
                    b->overlay = NONE;
            } else {
                enum fm_storage_op op = place == PLACE_GAMES_WRITABLE ? FM_GAMES_WRITABLE :
                                        place == PLACE_GAMES_READONLY ? FM_GAMES_READONLY :
                                        place == PLACE_SD2_EJECT ? FM_SD2_EJECT : FM_SD2_MOUNT;
                if(op==FM_SD2_EJECT)
                    for(unsigned i=0;i<2;i++)
                        if(b->panes[i].tree.volume==VOLUME_SD2&&open_volume(b,&b->panes[i],VOLUME_PRIMARY))return 0;
                if(b->storage(b->storage_context,op))warn(b,"Could not send storage request.");
                else warn(b,op==FM_GAMES_WRITABLE?"Making the games card writable...":
                            op==FM_GAMES_READONLY?"Making the games card read-only...":
                            op==FM_SD2_EJECT?"Unmounting SD2...":"Mounting SD2...");
                b->overlay = NONE;
            }
        } else if (items[b->choice] == ACTION_COPY) {
            struct pane *other = &b->panes[b->active ^ 1];
            if (other->tree.depth && other->tree.volume == VOLUME_GAMES && games_readonly(b))
                warn(b, "The games card is read-only. Choose Make games card writable in Places.");
            else if (!other->tree.depth || !destination_writable(b, other))
                warn(b, "Choose a writable destination in the other pane.");
            else
                b->overlay = COPY;
        } else if (items[b->choice] == ACTION_DETAILS) {
            b->overlay = DETAILS;
        } else if (items[b->choice] == ACTION_RENAME) {
            open_rename(b, &p->tree.entries[p->tree.cursor]);
        } else {
            size_t previous = p->tree.cursor;
            int fresh = p->tree.depth ? mp_ui_directory_refresh(&p->tree)
                                 : open_volume(b, p, p->tree.volume);
            if (fresh)
                warn(b, "Could not refresh this folder.");
            p->name_scroll = 0;
            cursor(p, previous);
            b->overlay = NONE;
        }
        return 0;
    }

    switch (key) {
    case FM_BACK: parent(b); break;
    case FM_OPEN: enter(b); break;
    case FM_UP: cursor(p, p->tree.cursor ? p->tree.cursor - 1 : 0); break;
    case FM_DOWN: cursor(p, p->tree.cursor + 1); break;
    case FM_NAME_LEFT: scroll_name(p, false); break;
    case FM_NAME_RIGHT: scroll_name(p, true); break;
    case FM_PREVIOUS:
        p->first = p->first >= ROWS ? p->first - ROWS : 0;
        cursor(p, p->tree.cursor >= ROWS ? p->tree.cursor - ROWS : 0);
        break;
    case FM_NEXT:
        p->first += ROWS;
        cursor(p, p->tree.cursor + ROWS);
        break;
    case FM_STORAGE: {
        enum place items[7];
        unsigned count = places(b, items);
        enum place want = p->tree.volume == VOLUME_GAMES ? PLACE_GAMES : p->tree.volume == VOLUME_SD2 ? PLACE_SD2 : PLACE_PRIMARY;
        b->overlay = STORAGE;
        b->choice = 0;
        for (unsigned i = 0; i < count; i++)
            if (items[i] == want)
                b->choice = i;
        break;
    }
    case FM_ACTIONS: b->overlay = ACTIONS; b->choice = 0; b->notice[0] = 0; break;
    case FM_LEFT_PANE:
    case FM_RIGHT_PANE:
        if (b->active != (unsigned)(key == FM_RIGHT_PANE))
            p->name_scroll = 0;
        b->active = key == FM_RIGHT_PANE;
        break;
    case FM_MARK:
        if (p->tree.count) {
            p->tree.entries[p->tree.cursor].marked ^= 1;
            cursor(p, p->tree.cursor + 1);
        }
        break;
    case FM_EXIT: break;
    }
    return 0;
}

static Clay_String string(const char *text)
{
    return (Clay_String){.length = (int32_t)strlen(text), .chars = text};
}

static void fit(char *out, size_t capacity, const char *text, unsigned width, unsigned height)
{
    size_t length = copy_label(out, capacity, text);
    if (mp_font_width_px(out, height) <= width && !text[length])
        return;
    while (length) {
        length--;
        while (length && ((unsigned char)out[length] & 0xc0) == 0x80)
            length--;
        if (length + 4 <= capacity) {
            memcpy(out + length, "...", 4);
            if (mp_font_width_px(out, height) <= width)
                return;
        }
    }
    out[0] = 0;
}

struct fm_browser *fm_open(const char *primary, const char *secondary, const char *games)
{
    struct fm_browser *b = calloc(1, sizeof *b);
    if (!b)
        return NULL;
    b->keyboard = mp_keyboard_create();
    b->roots[0] = primary;
    b->roots[1] = secondary;
    b->roots[2] = games;
    b->document=mp_ui_document_create(288,256);
    if(!b->document){fm_close(b);return NULL;}
    open_volume(b, &b->panes[0], 0);
    open_volume(b, &b->panes[1], 0);
    return b;
}

void fm_close(struct fm_browser *b)
{
    if (!b)
        return;
    for (unsigned i = 0; i < 2; i++) {
        struct pane *p = &b->panes[i];
        mp_ui_directory_close(&p->tree);
    }
    mp_keyboard_destroy(b->keyboard);
    mp_ui_document_destroy(b->document);
    free(b);
}

#define background mp_ui_clay_color(MP_TC_BACKGROUND)
#define panel mp_ui_clay_color(MP_TC_PANEL)
#define stripe mp_ui_clay_color(MP_TC_STRIPE)
#define divider mp_ui_clay_color(MP_TC_BORDER)
#define text mp_ui_clay_color(MP_TC_TEXT)
#define muted mp_ui_clay_color(MP_TC_MUTED)
#define cyan mp_ui_clay_color(MP_TC_ACCENT)
#define selected mp_ui_clay_color(MP_TC_SELECTED)

static void label(const char *value, uint16_t height, Clay_Color color)
{
    CLAY_TEXT(string(value), CLAY_TEXT_CONFIG({.fontSize = height, .textColor = color,
                                                .wrapMode = CLAY_TEXT_WRAP_NONE}));
}

static void size_text(char *buffer, size_t capacity, const struct mp_dir_entry *entry)
{
    uint64_t size = entry->size;
    if (entry->kind != MP_DIR_FILE)
        snprintf(buffer, capacity, "-");
    else if (size >= 1024u * 1024u * 1024u)
        snprintf(buffer, capacity, "%" PRIu64 " GiB", size >> 30);
    else if (size >= 1024u * 1024u)
        snprintf(buffer, capacity, "%" PRIu64 " MiB", size >> 20);
    else if (size >= 1024)
        snprintf(buffer, capacity, "%" PRIu64 " KiB", size >> 10);
    else
        snprintf(buffer, capacity, "%" PRIu64 " B", size);
}

static void icon(const uint8_t *bitmap, Clay_Color color)
{
    bitmap=mp_style_resolve_icon(bitmap);
    CLAY({.layout = {.sizing = {CLAY_SIZING_FIXED(MP_PIXELARTICON_FONT_SIZE),
                                CLAY_SIZING_FIXED(MP_PIXELARTICON_FONT_SIZE)}},
          .backgroundColor = color, .custom = {.customData = (void *)bitmap}}) {}
}

#define green mp_ui_clay_color(MP_TC_SUCCESS)

static void row(struct pane *p, unsigned offset, int focused)
{
    size_t index = p->first + offset;
    const struct mp_dir_entry *entry = &p->tree.entries[index];
    int cursor = index == p->tree.cursor;
    unsigned name_scroll = focused && cursor ? p->name_scroll : 0;
    if (name_scroll)
        copy_label(p->display[offset], sizeof p->display[offset], entry->name);
    else
        fit(p->display[offset], sizeof p->display[offset], entry->name, NAME_WIDTH, NAME_FONT);
    size_text(p->sizes[offset], sizeof p->sizes[offset], entry);
    CLAY({.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(ROW_HEIGHT)},
            .padding = {ROW_LEFT,ROW_RIGHT,0,0}, .childGap = COLUMN_GAP, .childAlignment = {.y=CLAY_ALIGN_Y_CENTER}},
          .backgroundColor = cursor ? focused ? selected : divider : index % 2 ? stripe : panel,
          .border = {.color=cyan, .width={.left=cursor && focused ? 2 : 0}}}) {
        if (entry->marked) {
            CLAY({.layout={.sizing={CLAY_SIZING_FIXED(32),CLAY_SIZING_FIT(0)},
                           .childAlignment={.x=CLAY_ALIGN_X_CENTER}}}) {
                label("+", 17, green);
            }
        } else {
            icon(entry->kind == MP_DIR_FOLDER ? fm_folder_icon : mp_icon_font_file,
                 cursor && focused ? cyan : muted);
        }
        CLAY({.layout = {.sizing = {CLAY_SIZING_FIXED(NAME_WIDTH), CLAY_SIZING_FIXED(ROW_HEIGHT)},
                          .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
              .clip = {.horizontal = name_scroll != 0, .childOffset = {-(float)name_scroll, 0}}}) {
            label(p->display[offset], NAME_FONT, entry->marked ? green : text);
        }
        CLAY({.layout = {.sizing = {CLAY_SIZING_FIXED(SIZE_COLUMN_WIDTH), CLAY_SIZING_FIT(0)},
                          .childAlignment = {.x = CLAY_ALIGN_X_RIGHT}}}) {
            if (entry->kind == MP_DIR_FILE)
                label(p->sizes[offset], 15, muted);
        }
    }
}

static void scrollbar(const struct pane *p)
{
    if (p->tree.count <= ROWS)
        return;

    unsigned thumb = LIST_HEIGHT * ROWS / p->tree.count;
    if (thumb < THUMB_MIN)
        thumb = THUMB_MIN;
    unsigned offset = (LIST_HEIGHT - thumb) * p->first / (p->tree.count - ROWS);

    CLAY({.layout={.sizing={CLAY_SIZING_FIXED(SCROLLBAR_WIDTH),CLAY_SIZING_FIXED(LIST_HEIGHT)},
                   .padding={.top=(uint16_t)offset},.layoutDirection=CLAY_TOP_TO_BOTTOM},
          .floating={.attachPoints={CLAY_ATTACH_POINT_RIGHT_TOP,CLAY_ATTACH_POINT_RIGHT_TOP},
                     .attachTo=CLAY_ATTACH_TO_PARENT},
          .backgroundColor=divider}) {
        CLAY({.layout={.sizing={CLAY_SIZING_FIXED(SCROLLBAR_WIDTH),CLAY_SIZING_FIXED(thumb)}},
              .backgroundColor=muted}) {}
    }
}

static void pane(struct pane *p, unsigned index, unsigned active)
{
    int focused = index == active;
    const char *title = p->tree.depth > 1 ? p->tree.names[p->tree.depth - 1] :
                        volume_name(p->tree.volume);
    fit(p->heading, sizeof p->heading, title, PANE_WIDTH - 65, 20);
    size_t marks = marked(p);
    struct statvfs fs;
    char space[32] = "";
    if (p->tree.depth && !fstatvfs(p->tree.descriptors[p->tree.depth - 1], &fs)) {
        struct mp_dir_entry free_space = {.size=(uint64_t)fs.f_bavail * fs.f_frsize,.kind=MP_DIR_FILE};
        size_text(space, sizeof space, &free_space);
    }
    if (marks) snprintf(p->summary, sizeof p->summary, "%zu / %zu marked", marks, p->tree.count);
    else snprintf(p->summary, sizeof p->summary, "%zu %s", p->tree.count, p->tree.count == 1 ? "item" : "items");
    if (*space) {
        size_t length = strlen(p->summary);
        snprintf(p->summary + length, sizeof p->summary - length, "   %s free", space);
    }

    CLAY({.layout={.sizing={CLAY_SIZING_FIXED(PANE_WIDTH),CLAY_SIZING_GROW(0)},
                   .layoutDirection=CLAY_TOP_TO_BOTTOM,.childGap=PANE_SECTION_GAP}}) {
        CLAY({.layout={.sizing={CLAY_SIZING_GROW(0),CLAY_SIZING_FIXED(PANE_HEADER_HEIGHT)},
                       .padding={10,12,0,0},.childGap=8,.childAlignment={.y=CLAY_ALIGN_Y_CENTER}},
              .backgroundColor=focused ? selected : panel}) {
            icon(index ? mp_icon_font_mp1_button_r1_outline : mp_icon_font_mp1_button_l1_outline,
                 focused ? cyan : muted);
            label(p->heading, 20, focused ? cyan : muted);
        }
        CLAY({.layout={.sizing={CLAY_SIZING_GROW(0),CLAY_SIZING_GROW(0)},
                       .layoutDirection=CLAY_TOP_TO_BOTTOM}, .backgroundColor=panel}) {
            if (!p->tree.count) {
                CLAY({.layout={.sizing={CLAY_SIZING_GROW(0),CLAY_SIZING_GROW(0)},
                               .childAlignment={CLAY_ALIGN_X_CENTER,CLAY_ALIGN_Y_CENTER}}}) {
                    label(p->tree.depth ? "This folder is empty." : "Storage is unavailable.", 17, muted);
                }
            }
            for (unsigned j = 0; j < ROWS && p->first + j < p->tree.count; j++)
                row(p, j, focused);
            scrollbar(p);
        }
        label(p->summary, SUMMARY_FONT, muted);
    }
}

static void footer_item(const uint8_t *glyph, const char *name)
{
    CLAY({.layout = {.childAlignment = {.y=CLAY_ALIGN_Y_CENTER}, .childGap=5}}) {
        icon(glyph, muted);
        label(name, 15, text);
    }
}

/* Application state supplies content to the SDK modal component. */
static void overlay(struct fm_browser *b, const mp_ui_canvas *canvas)
{
    if (!b->overlay) return;
    struct pane *p=current(b);
    mp_ui_choice choices[7]; unsigned count=0;
    mp_ui_dialog_config c={.kind=MP_UI_WORKSPACE_INFO_MODAL,.accept_action=1,.cancel_action=2};
    char detail[160];
    if(b->overlay==STORAGE){
        c.title="Places";
        static const char *const names[]={"Primary storage","Games card","Second SD card",
            "Make games card writable","Make games card read-only","Mount SD2","Eject SD2"};
        enum place items[7];count=places(b,items);
        for(unsigned i=0;i<count;i++)choices[i]=(mp_ui_choice){names[items[i]],(int)i};
    }else if(b->overlay==ACTIONS){
        c.title="Actions";
        static const char *const names[]={"Copy to other pane","View details","Rename","Refresh folder"};
        enum action_item items[4];count=action_items(b,p,items);
        for(unsigned i=0;i<count;i++)choices[i]=(mp_ui_choice){names[items[i]],(int)i};
    }else if(b->overlay==EXIT||b->overlay==COPY){
        int exit=b->overlay==EXIT;c.kind=MP_UI_WORKSPACE_CONFIRM_MODAL;
        c.title=exit?"Exit File Manager?":"Copy to other pane?";c.accept=exit?"Exit":"Copy";
        c.message=exit?(b->copy_active?"Return to the launcher. Active copies continue in File Transfers.":"Return to the launcher."):"File Transfers asks about name conflicts. Track or cancel the copy there.";
    }else if(b->overlay==DETAILS&&p->tree.count){
        const struct mp_dir_entry *entry=&p->tree.entries[p->tree.cursor];
        c.title="Details";
        if(entry->kind==MP_DIR_FILE)snprintf(detail,sizeof detail,"%.100s / %" PRIu64 " bytes",entry->name,entry->size);
        else snprintf(detail,sizeof detail,"%.120s / %s",entry->name,entry->kind==MP_DIR_FOLDER?"Folder":"Special entry");
        c.message=detail;
    }else return;
    if(c.kind==MP_UI_WORKSPACE_CONFIRM_MODAL){
        mp_ui_action_dialog action={.title=c.title,.message=c.message,.accept=c.accept,.back="Cancel"};
        mp_ui_surface surface={canvas->pixels,canvas->width,canvas->height,(unsigned)canvas->y_stride};
        mp_ui_theme theme=mp_ui_default_theme();mp_ui_action_dialog_draw(&action,&surface,&theme);return;
    }
    if(count){c.kind=MP_UI_WORKSPACE_CHOICE_MODAL;c.choices=choices;c.choice_count=count;c.value=(int)b->choice;}
    mp_ui_dialog dialog;
    if(!mp_ui_dialog_open(&dialog,&c))mp_ui_dialog_draw(&dialog,NULL,canvas);
}

static void make_path(struct fm_browser *b)
{
    struct pane *p = current(b);
    char full[MP_DIR_MAX_DEPTH * 259];
    size_t used = (size_t)snprintf(full, sizeof full, "%s%s", volume_name(p->tree.volume),
                                   p->tree.volume == VOLUME_GAMES && games_readonly(b) ? " (read-only)" : "");
    for (unsigned i = 1; i < p->tree.depth; i++)
        used += (size_t)snprintf(full + used, sizeof full - used, " / %s", p->tree.names[i]);
    const char *visible = full;
    while (mp_font_width_px(visible, 16) > 825) {
        const char *next = strstr(visible, " / ");
        if (!next)
            break;
        visible = next + 3;
    }
    if (visible == full) {
        fit(b->path, sizeof b->path, full, 880, 16);
    } else {
        memcpy(b->path, "... / ", 6);
        fit(b->path + 6, sizeof b->path - 6, visible, 825, 16);
    }
}

static void layout(struct fm_browser *b)
{
    make_path(b);
    CLAY({.layout={.sizing={CLAY_SIZING_GROW(0),CLAY_SIZING_GROW(0)},
                   .padding=CLAY_PADDING_ALL(BROWSER_INSET),.layoutDirection=CLAY_TOP_TO_BOTTOM,.childGap=BROWSER_GAP},
          .backgroundColor=background}) {
        label("File Manager", TITLE_FONT, cyan);
        CLAY({.layout={.sizing={CLAY_SIZING_GROW(0),CLAY_SIZING_GROW(0)},.childGap=PANE_GAP}}) {
            pane(&b->panes[0], 0, b->active);
            pane(&b->panes[1], 1, b->active);
        }
        label(b->notice[0] && !b->overlay ? b->notice : b->path, PATH_FONT, muted);
        CLAY({.layout={.sizing={CLAY_SIZING_GROW(0),CLAY_SIZING_FIXED(FOOTER_HEIGHT)},
                       .childAlignment={CLAY_ALIGN_X_RIGHT,CLAY_ALIGN_Y_CENTER},.childGap=15}}) {
            if (b->overlay == STORAGE) {
                footer_item(mp_ui_controls_back_glyph(), "Close");
                footer_item(mp_ui_controls_confirm_glyph(), "Open");
            } else {
                footer_item(mp_icon_font_mp1_button_select_outline, "Places");
                footer_item(mp_icon_font_mp1_button_x_outline, "Mark");
                footer_item(mp_icon_font_mp1_button_y_outline, "Actions");
                footer_item(mp_icon_font_mp1_button_start_outline, "Exit");
                footer_item(mp_ui_controls_back_glyph(), current(b)->tree.depth > 1 ? "Parent" : "Back");
                footer_item(mp_ui_controls_confirm_glyph(), "Open");
            }
        }

    }

}

int fm_render(struct fm_browser *b, uint32_t *pixels)
{
    if(mp_ui_document_begin(b->document,FM_WIDTH,FM_HEIGHT))return -1;
    b->layout_failed=0;layout(b);
    mp_ui_canvas canvas={pixels,FM_WIDTH,FM_HEIGHT,1,FM_WIDTH};
    if(mp_ui_document_end(b->document,&canvas,mp_ui_document_mask,NULL)||b->layout_failed)return -1;
    overlay(b,&canvas);
    if (!mp_keyboard_attached(b->keyboard))
        mp_keyboard_draw(b->keyboard, pixels);
    return 0;
}
