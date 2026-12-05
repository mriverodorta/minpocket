#include "../include/minpocket-document.h"
#include "../include/minpocket-theme.h"
#include "../include/minpocket-controls.h"
#include "../include/minpocket-appearance.h"
#include "../include/minpocket-layout.h"
// SPDX-License-Identifier: GPL-2.0-only
#include "internal.h"
#include "../../font.h"
#include "../../pixel.h"
#include "../../button-prompts.h"
#include "../../button-prompts-extended.h"
#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { WIDTH = 960, HEIGHT = 720, KEY_W = 63, KEY_H = 51, STEP = 69, DOCK_Y = 480 };
static const char *const layouts[4][3] = {
    {"qwertyuiop", "asdfghjkl", "zxcvbnm."},
    {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM."},
    {"789", "456", "1230"},
    {"!@#$%^&*()", "-_=+[]{}<>", "`~\\|;:'\",./?"}
};
static const char *const accents[26] = {
    ['a'-'a']="áàâäãåæ", ['c'-'a']="çćč", ['e'-'a']="éèêëē", ['i'-'a']="íìîïī",
    ['l'-'a']="ł", ['n'-'a']="ñń", ['o'-'a']="óòôöõøœ", ['s'-'a']="śš",
    ['u'-'a']="úùûüū", ['y'-'a']="ýÿ", ['z'-'a']="źżž"
};
static const char *const capitals[26] = {
    ['a'-'a']="ÁÀÂÄÃÅÆ", ['c'-'a']="ÇĆČ", ['e'-'a']="ÉÈÊËĒ", ['i'-'a']="ÍÌÎÏĪ",
    ['l'-'a']="Ł", ['n'-'a']="ÑŃ", ['o'-'a']="ÓÒÔÖÕØŒ", ['s'-'a']="ŚŠ",
    ['u'-'a']="ÚÙÛÜŪ", ['y'-'a']="ÝŸ", ['z'-'a']="ŹŻŽ"
};

static void erase(void *buffer, size_t bytes)
{
    volatile unsigned char *p = buffer;
    while (bytes--)
        *p++ = 0;
}

static unsigned next(const char *value, unsigned offset)
{
    if (value[offset])
        while (((unsigned char)value[++offset] & 0xc0) == 0x80) {}
    return offset;
}

static unsigned previous(const char *value, unsigned offset)
{
    if (offset)
        while (((unsigned char)value[--offset] & 0xc0) == 0x80 && offset) {}
    return offset;
}

static bool secret(const struct field *field)
{
    return field->type == MP_KEYBOARD_PASSWORD || field->type == MP_KEYBOARD_PIN;
}

static unsigned lower(unsigned a, unsigned b) { return a < b ? a : b; }
static unsigned higher(unsigned a, unsigned b) { return a > b ? a : b; }

static void clear_popups(mp_keyboard *k)
{
    k->predicted[0] = 0;
    k->suggestion = -1;
    k->picker = NULL;
    k->pending = 0;
    k->deadlines[MP_KB_A] = 0;
}

mp_keyboard *mp_keyboard_create(void)
{
    return calloc(1, sizeof(mp_keyboard));
}

void mp_keyboard_destroy(mp_keyboard *k)
{
    if (k) {
        if (k->unbind)
            k->unbind(k->binding);
        if(k->strided_frame){erase(k->strided_frame,WIDTH*HEIGHT*sizeof(uint32_t));free(k->strided_frame);}
        erase(k, sizeof *k);
        free(k);
    }
}

bool mp_keyboard_active(const mp_keyboard *k) { return k && k->count; }
bool mp_keyboard_attached(const mp_keyboard *k) { return k && k->binding; }

void mp_keyboard_suspend(mp_keyboard *k)
{
    if (!k)
        return;
    memset(k->held, 0, sizeof k->held);
    memset(k->deadlines, 0, sizeof k->deadlines);
    k->reveal = k->selecting = k->paste_pending = false;
    k->repeat = k->last_direction = -1;
    k->pending = 0;
}

static void field_layout(mp_keyboard *k)
{
    k->layout = k->fields[k->field].type == MP_KEYBOARD_PIN ? 2 : 0;
    k->row = k->col = 0;
    k->last_direction = -1;
    clear_popups(k);
}

static void close_keyboard(mp_keyboard *k)
{
    if(k->strided_frame){erase(k->strided_frame,WIDTH*HEIGHT*sizeof(uint32_t));free(k->strided_frame);k->strided_frame=NULL;}
    erase(k->fields, sizeof k->fields);
    erase(k->error, sizeof k->error);
    k->accept = NULL;
    k->notice = NULL;
    k->context = NULL;
    k->count = 0;
    mp_keyboard_suspend(k);
    clear_popups(k);
}

bool mp_keyboard_open(mp_keyboard *k, const struct mp_keyboard_field *fields, unsigned count,
                      const char *title, const char *confirm,
                      mp_keyboard_accept_fn accept, mp_keyboard_notice_fn notice, void *context)
{
    if (!k || k->count || !fields || !count || count > MP_KEYBOARD_FIELDS)
        return false;
    for (unsigned i = 0; i < count; i++) {
        const char *value = fields[i].value;
        if (value && (strlen(value) > MP_KEYBOARD_MAX ||
            (fields[i].type == MP_KEYBOARD_PIN && value[strspn(value, "0123456789")])))
            return false;
    }
    snprintf(k->title, sizeof k->title, "%s", title ? title : "PocketKeys");
    snprintf(k->confirm, sizeof k->confirm, "%s", confirm ? confirm : "Done");
    for (unsigned i = 0; i < count; i++) {
        struct field *f = &k->fields[i];
        snprintf(f->label, sizeof f->label, "%s", fields[i].label ? fields[i].label : "");
        snprintf(f->value, sizeof f->value, "%s", fields[i].value ? fields[i].value : "");
        f->type = fields[i].type;
        f->cursor = (unsigned)strlen(f->value);
        f->select_all = fields[i].select_all;
    }
    k->settings = mp_keyboard_settings_read();
    k->count = count;
    k->field = 0;
    k->help = -1;
    k->text_focus = false;
    k->accept = accept;
    k->notice = notice;
    k->context = context;
    field_layout(k);
    return true;
}

static void range(const mp_keyboard *k, unsigned *start, unsigned *end)
{
    const struct field *f = &k->fields[k->field];
    *start = *end = f->cursor;
    if (f->select_all) {
        *start = 0;
        *end = (unsigned)strlen(f->value);
    } else if (k->selecting) {
        *start = lower(k->anchor, f->cursor);
        *end = higher(k->anchor, f->cursor);
    }
}

static bool replace(mp_keyboard *k, unsigned start, unsigned end, const char *input)
{
    struct field *f = &k->fields[k->field];
    size_t length = strlen(input), current = strlen(f->value);
    if (current - (end - start) + length > MP_KEYBOARD_MAX)
        return false;
    if (f->type == MP_KEYBOARD_PIN && strspn(input, "0123456789") != length)
        return false;
    memmove(f->value + start + length, f->value + end, current - end + 1);
    memcpy(f->value + start, input, length);
    f->cursor = start + (unsigned)length;
    erase(f->value + strlen(f->value) + 1, MP_KEYBOARD_MAX - strlen(f->value));
    k->anchor = f->cursor;
    f->select_all = false;
    k->last_direction = -1;
    k->error[0] = 0;
    return true;
}

static void insert(mp_keyboard *k, const char *input)
{
    unsigned start, end;
    range(k, &start, &end);
    replace(k, start, end, input);
}

static bool word(char c) { return (unsigned char)c >= 128 || isalnum((unsigned char)c) || c == '_'; }

static unsigned word_edge(const char *value, unsigned offset, int direction)
{
    if (direction > 0) {
        while (value[offset] && word(value[offset])) offset = next(value, offset);
        while (value[offset] && !word(value[offset])) offset = next(value, offset);
    } else {
        while (offset && !word(value[previous(value, offset)])) offset = previous(value, offset);
        while (offset && word(value[previous(value, offset)])) offset = previous(value, offset);
    }
    return offset;
}

static void backspace(mp_keyboard *k)
{
    unsigned start, end;
    range(k, &start, &end);
    if (start == end)
        start = k->text_focus || k->selecting ? word_edge(k->fields[k->field].value, end, -1) :
                                               previous(k->fields[k->field].value, end);
    replace(k, start, end, "");
    clear_popups(k);
}

static void predict(mp_keyboard *k)
{
    const struct field *f = &k->fields[k->field];
    if (k->layout > 1 || secret(f) || !f->cursor)
        return;
    unsigned end = f->cursor, begin = end;
    while (begin && (unsigned char)f->value[begin - 1] < 128 &&
           ((f->value[begin - 1] >= 'a' && f->value[begin - 1] <= 'z') ||
            (f->value[begin - 1] >= 'A' && f->value[begin - 1] <= 'Z')))
        begin--;
    if (begin == end)
        return;
    static const char *const following[] = {
        "ntrp", "eair", "ohea", "eias", "rnsd", "orea", "heor", "eait", "notsa",
        "uoea", "eion", "eail", "eaoi", "gteds", "unrl", "lpre", "ueia", "eiao",
        "thei", "hieo", "nrst", "eia", "hioa", "tpie", "seoa", "eia"
    };
    static const struct { const char *prefix, *letters; } context[] = {
        {"a","nprst"}, {"ap","prlo"}, {"app","lreo"}, {"appl","eyia"},
        {"th","eair"}, {"the","irsm"}, {"in","gdat"}, {"re","sadt"},
        {"qu","ieao"}, {"min","ieud"}, {"pock","eist"}
    };
    int last = tolower((unsigned char)f->value[end - 1]);
    const char *ranking = following[last - 'a'];
    for (unsigned i = 0; i < sizeof context / sizeof *context; i++)
        if (strlen(context[i].prefix) == end - begin &&
            !strncasecmp(context[i].prefix, f->value + begin, end - begin))
            ranking = context[i].letters;
    unsigned count = 0;
    const char *sources[] = {ranking, "etaoinshrdlucmfwypvbgkjqxz"};
    for (unsigned i = 0; i < 2 && count < 4; i++)
        for (const char *p = sources[i]; *p && count < 4; p++)
            if (*p != last && !memchr(k->predicted, *p, count))
                k->predicted[count++] = *p;
    if (k->layout == 1)
        for (unsigned i = 0; i < count; i++)
            k->predicted[i] = (char)toupper((unsigned char)k->predicted[i]);
}

static void type(mp_keyboard *k, char letter)
{
    char value[] = {letter, 0};
    clear_popups(k);
    insert(k, value);
    if (isalpha((unsigned char)letter))
        predict(k);
}

static int key_x(unsigned layout, unsigned row, unsigned col)
{
    unsigned count=(unsigned)strlen(layouts[layout][row]);
    int width=layout==3?53:KEY_W;mp_ui_layout_item items[32];mp_ui_bounds boxes[32];
    if(count>32||col>=count)return -1;
    for(unsigned i=0;i<count;i++)items[i]=(mp_ui_layout_item){(unsigned)width,0,0};
    mp_ui_bounds bounds={layout==2?380:0,0,layout==2?(int)(count*(width+6)-6):WIDTH,KEY_H};
    if(mp_ui_layout_arrange(bounds,MP_UI_LAYOUT_ROW,6,layout==2?MP_UI_LAYOUT_START:MP_UI_LAYOUT_MIDDLE,MP_UI_LAYOUT_START,MP_UI_LAYOUT_FLOOR,items,count,boxes))return -1;
    return boxes[col].x;
}

static void move_key(mp_keyboard *k, int direction)
{
    unsigned length = (unsigned)strlen(layouts[k->layout][k->row]);
    if (direction <= MP_KB_RIGHT) {
        k->col = (k->col + (direction == MP_KB_LEFT ? length - 1 : 1)) % length;
        return;
    }
    int x = key_x(k->layout, k->row, k->col);
    k->row = (k->row + (direction == MP_KB_UP ? 2 : 1)) % 3;
    int nearest = INT_MAX;
    for (unsigned col = 0; layouts[k->layout][k->row][col]; col++) {
        int distance = abs(key_x(k->layout, k->row, col) - x);
        if (distance < nearest) {
            k->col = col;
            nearest = distance;
        }
    }
}

static void select_field(mp_keyboard *k, unsigned field)
{
    k->field = field;
    k->error[0] = 0;
    k->reveal = false;
    field_layout(k);
}

static void select_text(mp_keyboard *k)
{
    if (k->selecting)
        return;
    struct field *f = &k->fields[k->field];
    k->anchor = f->cursor;
    f->select_all = false;
    k->selecting = true;
    clear_popups(k);
}

static void direction(mp_keyboard *k, int key, bool repeated, uint64_t ms)
{
    if (k->help >= 0) {
        if (!repeated && key <= MP_KB_RIGHT)
            k->help = (k->help + (key == MP_KB_LEFT ? 4 : 1)) % 5;
        return;
    }
    if (k->held[MP_KB_L2])
        select_text(k);
    if (k->selecting || k->text_focus) {
        struct field *f = &k->fields[k->field];
        if (key <= MP_KB_RIGHT) {
            int step = key == MP_KB_LEFT ? -1 : 1;
            f->select_all = false;
            if (!repeated && !k->selecting && k->last_direction == key && ms - k->word_at <= 280) {
                f->cursor = word_edge(f->value, k->word_origin, step);
                k->last_direction = -1;
            } else {
                k->last_direction = !repeated && !k->selecting ? key : -1;
                k->word_at = ms;
                k->word_origin = f->cursor;
                f->cursor = step < 0 ? previous(f->value, f->cursor) : next(f->value, f->cursor);
            }
        } else if (!k->selecting && k->count > 1) {
            select_field(k, (k->field + (key == MP_KB_UP ? k->count - 1 : 1)) % k->count);
        }
        return;
    }
    if (k->picker) {
        unsigned total = 0;
        for (unsigned offset = 0; k->picker[offset]; offset = next(k->picker, offset))
            total++;
        if (key <= MP_KB_RIGHT)
            k->picker_index = (k->picker_index + (key == MP_KB_LEFT ? total - 1 : 1)) % total;
        return;
    }
    k->pending = 0;
    if (k->predicted[0] && !repeated &&
        (k->suggestion != key || ms - k->suggested_at > 280)) {
        k->suggestion = key;
        k->suggested_at = ms;
        return;
    }
    clear_popups(k);
    move_key(k, key);
}

static const char *alternatives(const mp_keyboard *k, char letter)
{
    if (k->layout > 1)
        return NULL;
    if (letter == '.')
        return ",?!:'-_";
    unsigned index = (unsigned)(tolower((unsigned char)letter) - 'a');
    return index < 26 ? (k->layout ? capitals[index] : accents[index]) : NULL;
}

void mp_keyboard_clipboard(mp_keyboard *k,mp_keyboard_clipboard_fn operation,void *context)
{
    if (k) {
        k->shared_clipboard=operation;
        k->clipboard_context=context;
        k->paste_pending=false;
    }
}

void mp_keyboard_paste(mp_keyboard *k,const char *text)
{
    if (!mp_keyboard_active(k)||!k->paste_pending)
        return;
    k->paste_pending=false;
    if (text&&*text&&replace(k,k->paste_start,k->paste_end,text)&&k->notice)
        k->notice(k->context,"Pasted");
}

static void clipboard(mp_keyboard *k, int key)
{
    struct field *f = &k->fields[k->field];
    unsigned start, end;
    range(k, &start, &end);
    if (key == MP_KB_B) {
        if (k->shared_clipboard) {
            k->paste_start=start;
            k->paste_end=end;
            k->paste_pending=!k->shared_clipboard(k->clipboard_context,NULL);
            return;
        }
        if (k->clipboard[0] && replace(k, start, end, k->clipboard) && k->notice)
            k->notice(k->context, "Pasted");
        return;
    }
    if (secret(f) || start == end)
        return;
    erase(k->clipboard, sizeof k->clipboard);
    memcpy(k->clipboard, f->value + start, end - start);
    k->clipboard[end - start] = 0;
    if (k->shared_clipboard&&k->shared_clipboard(k->clipboard_context,k->clipboard))
        return;
    if (key == MP_KB_Y)
        replace(k, start, end, "");
    if (k->notice)
        k->notice(k->context, key == MP_KB_Y ? "Cut" : "Copied");
}

static void confirm(mp_keyboard *k)
{
    if (k->field + 1 < k->count) {
        select_field(k, k->field + 1);
        return;
    }
    const char *values[MP_KEYBOARD_FIELDS];
    for (unsigned i = 0; i < k->count; i++)
        values[i] = k->fields[i].value;
    const char *message = k->accept ? k->accept(k->context, values, k->count) : NULL;
    if (message)
        snprintf(k->error, sizeof k->error, "%s", message);
    else
        close_keyboard(k);
}

static void release(mp_keyboard *k, int key)
{
    k->deadlines[key] = 0;
    if (key == MP_KB_A && k->pending) {
        char letter = k->pending;
        type(k, letter);
    } else if (key == MP_KB_L2) {
        struct field *f = &k->fields[k->field];
        if (k->selecting) {
            f->cursor = higher(k->anchor, f->cursor);
            k->selecting = k->text_focus = false;
            k->repeat = -1;
        } else if (!k->collapse && k->help < 0) {
            k->text_focus = !k->text_focus;
            clear_popups(k);
        }
    } else if (key == MP_KB_SELECT) {
        if (k->reveal)
            k->reveal = false;
        else if (k->help >= 0)
            k->help = -1;
        else
            k->help = k->selecting ? 2 : k->text_focus ? 1 :
                      k->picker || k->predicted[0] ? 3 : secret(&k->fields[k->field]) ? 4 : 0;
    }
    if (key == k->repeat)
        k->repeat = -1;
}

void mp_keyboard_input(mp_keyboard *k, enum mp_keyboard_key key, bool down, uint64_t ms)
{
    if (!k) return;
    key = (enum mp_keyboard_key)mp_keyboard_settings_key(&k->settings, key);
    if (!mp_keyboard_active(k) || (unsigned)key >= MP_KB_KEY_COUNT || k->held[key] == down)
        return;
    k->held[key] = down;
    if (!down) {
        release(k, key);
        return;
    }
    k->paste_pending=false;
    if (key <= MP_KB_DOWN) {
        if (k->repeat >= 0)
            k->deadlines[k->repeat] = 0;
        k->repeat = key;
        k->deadlines[key] = ms + mp_ui_controls_policy().delay_ms;
        direction(k, key, false, ms);
        return;
    }
    if (key == MP_KB_SELECT) {
        if (k->help < 0 && k->fields[k->field].type == MP_KEYBOARD_PASSWORD)
            k->deadlines[key] = ms + 300;
        return;
    }
    if (k->help >= 0) {
        if (key == MP_KB_B)
            k->help = -1;
        return;
    }
    struct field *f = &k->fields[k->field];
    if (k->held[MP_KB_L2] && (key == MP_KB_A || key == MP_KB_B || key == MP_KB_X || key == MP_KB_Y))
        select_text(k);
    switch (key) {
    case MP_KB_A:
        if (k->selecting) {
            clipboard(k, key);
        } else if (!k->text_focus && k->picker) {
            unsigned offset = 0;
            for (unsigned i = 0; i < k->picker_index; i++)
                offset = next(k->picker, offset);
            char value[5] = {0};
            memcpy(value, k->picker + offset, next(k->picker, offset) - offset);
            insert(k, value);
            clear_popups(k);
        } else if (!k->text_focus) {
            char letter = layouts[k->layout][k->row][k->col];
            if (k->suggestion >= 0) {
                letter = k->predicted[k->suggestion];
                for (unsigned row = 0; row < 3; row++) {
                    const char *found = strchr(layouts[k->layout][row], letter);
                    if (found) {
                        k->row = row;
                        k->col = (unsigned)(found - layouts[k->layout][row]);
                        break;
                    }
                }
                type(k, letter);
            } else if (alternatives(k, letter)) {
                k->pending = letter;
                k->deadlines[key] = ms + 400;
            } else {
                type(k, letter);
            }
        }
        break;
    case MP_KB_B:
        if (k->selecting) clipboard(k, key);
        else if (k->picker) clear_popups(k);
        else close_keyboard(k);
        break;
    case MP_KB_X:
        backspace(k);
        k->deadlines[key] = ms + 375;
        break;
    case MP_KB_Y:
        if (k->selecting) clipboard(k, key);
        break;
    case MP_KB_L:
    case MP_KB_R:
        if (!k->text_focus && !k->selecting && f->type != MP_KEYBOARD_PIN) {
            k->layout = (k->layout + (key == MP_KB_L ? 3 : 1)) % 4;
            k->row = k->col = 0;
            clear_popups(k);
        }
        break;
    case MP_KB_L2:
        k->collapse = f->select_all;
        f->select_all = false;
        if (k->collapse)
            f->cursor = (unsigned)strlen(f->value);
        k->deadlines[key] = ms + 300;
        break;
    case MP_KB_R2:
        if (!k->text_focus && !k->selecting && f->type != MP_KEYBOARD_PIN) {
            clear_popups(k);
            insert(k, " ");
        }
        break;
    case MP_KB_START: confirm(k); break;
    default: break;
    }
}

int mp_keyboard_wait(const mp_keyboard *k, uint64_t ms)
{
    if (!mp_keyboard_active(k))
        return -1;
    uint64_t earliest = UINT64_MAX;
    for (int key = 0; key < MP_KB_KEY_COUNT; key++)
        if (k->deadlines[key] && k->deadlines[key] < earliest)
            earliest = k->deadlines[key];
    return earliest == UINT64_MAX ? -1 : earliest <= ms ? 0 : (int)(earliest - ms);
}

bool mp_keyboard_tick(mp_keyboard *k, uint64_t ms)
{
    if (!mp_keyboard_active(k))
        return false;
    bool changed = false;
    for (int key = 0; key < MP_KB_KEY_COUNT; key++) {
        if (!k->deadlines[key] || k->deadlines[key] > ms)
            continue;
        k->deadlines[key] = 0;
        changed = true;
        if (key <= MP_KB_DOWN && key == k->repeat) {
            k->paste_pending=false;
            direction(k, key, true, ms);
            k->deadlines[key] = ms + mp_ui_controls_policy().interval_ms;
        } else if (key == MP_KB_X && k->help < 0) {
            k->paste_pending=false;
            backspace(k);
            k->deadlines[key] = ms + 65;
        } else if (key == MP_KB_A && k->pending) {
            const char *options = alternatives(k, k->pending);
            clear_popups(k);
            k->picker = options;
            k->picker_index = 0;
        } else if (key == MP_KB_L2 && k->help < 0) {
            select_text(k);
        } else if (key == MP_KB_SELECT && k->help < 0) {
            k->reveal = true;
        }
    }
    return changed;
}

#define base mp_theme_color(MP_TC_BACKGROUND)
#define recess mp_theme_color(MP_TC_FOCUS_TEXT)
#define key_color mp_theme_color(MP_TC_INPUT_BG)
#define ink mp_theme_color(MP_TC_TEXT)
#define muted mp_theme_color(MP_TC_MUTED)
#define border mp_theme_color(MP_TC_BORDER)
#define accent mp_theme_color(MP_TC_ACCENT)

static void rect(uint32_t *pixels, int x, int y, int width, int height, uint32_t color)
{
    int right = x + width < WIDTH ? x + width : WIDTH;
    int bottom = y + height < HEIGHT ? y + height : HEIGHT;
    for (int sy = y > 0 ? y : 0; sy < bottom; sy++)
        for (int sx = x > 0 ? x : 0; sx < right; sx++)
            pixels[sy * WIDTH + sx] = color;
}

static void dim(uint32_t *pixels, unsigned alpha)
{
    for (unsigned i = 0; i < WIDTH * HEIGHT; i++)
        pixels[i] = mp_pixel_blend(pixels[i], mp_theme_color(MP_TC_SCRIM), alpha);
}

static void box(uint32_t *p, int x, int y, int w, int h, uint32_t fill, uint32_t line)
{
    rect(p, x, y, w, h, line);
    rect(p, x + 1, y + 1, w - 2, h - 2, fill);
}

static void label(uint32_t *p, int x, int middle, unsigned size, uint32_t color, const char *value)
{
    struct mp_font_surface surface = {p, WIDTH, HEIGHT, 1, WIDTH};
    int top, bottom;
    mp_font_ink_bounds_px(value, size, &top, &bottom);
    mp_font_draw_px(&surface, x, middle - (top + bottom) / 2, size, value, color);
}

static void fit(uint32_t *p, int x, int y, unsigned size, unsigned width, uint32_t color, const char *value)
{
    char text[MP_KEYBOARD_MAX + 1];
    size_t bytes = strlen(value);
    if (bytes > MP_KEYBOARD_MAX)
        return;
    memcpy(text, value, bytes + 1);
    while (bytes && mp_font_width_px(text, size) > width) {
        bytes = previous(text, (unsigned)bytes);
        text[bytes] = 0;
    }
    label(p, x, y, size, color, text);
    erase(text, sizeof text);
}

static void glyph(uint32_t *p, int x, int y, const uint8_t *mask)
{
    struct mp_font_surface surface = {p, WIDTH, HEIGHT, 1, WIDTH};
    mp_button_glyph(&surface, x, y, mask, ink);
}

struct hint { const uint8_t *icon; const char *text; };
static void hints(uint32_t *p, const struct hint *items, unsigned count, int y)
{
    if(!mp_ui_button_hints())return;
    int width = 0;
    for (unsigned i = 0; i < count; i++)
        width += 44 + (int)mp_font_width_px(items[i].text, 15);
    int x = (WIDTH - width + 10) / 2;
    for (unsigned i = 0; i < count; i++) {
        glyph(p, x, y - 16, items[i].icon);
        label(p, x + 36, y, 15, ink, items[i].text);
        x += 44 + (int)mp_font_width_px(items[i].text, 15);
    }
}

static void key_face(uint32_t *p, int x, int y, int w, const char *value, bool active, bool dimmed)
{
    rect(p, x, y + KEY_H - 2, w, 2, recess);
    mp_ui_canvas canvas={p,WIDTH,HEIGHT,1,WIDTH};
    mp_ui_panel_paint(&canvas,(mp_ui_bounds){x,y,w,KEY_H-2},active?accent:dimmed?mp_theme_color(MP_TC_PANEL):key_color,mp_theme_metric(MP_TM_CORNER));
    int center = x + (w - (int)mp_font_width_px(value, 27)) / 2;
    label(p, center, y + 24, 27, active ? recess : dimmed ? mp_theme_color(MP_TC_DISABLED) : ink, value);
}

static void draw_field(const mp_keyboard *k, uint32_t *p)
{
    const struct field *f = &k->fields[k->field];
    char value[MP_KEYBOARD_MAX + 1];
    const unsigned count = (unsigned)strlen(f->value);
    unsigned cursor = f->cursor, start, end;
    range(k, &start, &end);
    if (secret(f) && !k->reveal) {
        unsigned length = 0, positions[MP_KEYBOARD_MAX + 1];
        for (unsigned i = 0; i < count; i = next(f->value, i)) {
            positions[i] = length;
            value[length++] = '*';
        }
        value[length] = 0;
        positions[count] = length;
        cursor = positions[cursor];
        start = positions[start];
        end = positions[end];
    } else {
        memcpy(value, f->value, count + 1);
    }

    box(p, 224, 119, 512, k->error[0] ? 181 : 154, base, border);
    rect(p, 224, 119, 3, k->error[0] ? 181 : 154, accent);
    fit(p, 242, 148, 23, 474, accent, k->title);
    fit(p, 242, 175, 15, 474, muted, f->label);
    box(p, 243, 194, 474, 57, recess, accent);

    unsigned first = 0, last = (unsigned)strlen(value);
    char saved = value[cursor];
    value[cursor] = 0;
    while (mp_font_width_px(value + first, 24) > 445)
        first = next(value, first);
    unsigned cursor_x = mp_font_width_px(value + first, 24);
    value[cursor] = saved;
    while (mp_font_width_px(value + first, 24) > 447) {
        last = previous(value, last);
        value[last] = 0;
    }
    start = lower(higher(first, start), last);
    end = lower(higher(first, end), last);
    if (start < end) {
        char stop = value[start];
        value[start] = 0;
        unsigned x = mp_font_width_px(value + first, 24);
        value[start] = stop;
        stop = value[end];
        value[end] = 0;
        unsigned right = mp_font_width_px(value + first, 24);
        value[end] = stop;
        rect(p, 254 + (int)x, 207, (int)(right - x), 30, mp_theme_color(MP_TC_SELECTED));
    } else {
        rect(p, 254 + (int)cursor_x, 207, 2, 30, accent);
    }
    label(p, 254, 222, 24, ink, value + first);
    if (k->error[0])
        fit(p, 243, 273, 15, 474, mp_theme_color(MP_TC_DANGER), k->error);
    erase(value, sizeof value);
}

static void draw_popups(const mp_keyboard *k, uint32_t *p)
{
    int x = key_x(k->layout, k->row, k->col), y = 497 + (int)k->row * 57;
    if (k->picker) {
        enum { CELL = 53 };
        unsigned count = 0;
        for (unsigned i = 0; k->picker[i]; i = next(k->picker, i))
            count++;
        int left = x + KEY_W / 2 - (int)count * CELL / 2;
        if (left < 126) left = 126;
        if (left + (int)count * CELL > 834) left = 834 - (int)count * CELL;
        box(p, left - 3, y - 57, (int)count * CELL + 6, 57, recess, border);
        unsigned offset = 0;
        for (unsigned i = 0; i < count; i++) {
            char value[5] = {0};
            unsigned end = next(k->picker, offset);
            memcpy(value, k->picker + offset, end - offset);
            offset = end;
            key_face(p, left + (int)i * CELL, y - 54, CELL - 3, value, i == k->picker_index, false);
        }
    } else if (k->predicted[0]) {
        /* The five keys retain the dock's normal dimensions. Keep the
         * cross clear of the footer and clamp it to the screen edges. */
        const int anchor = y < 548 ? y : 548;
        const int dx[] = {-STEP, STEP, 0, 0, 0}, dy[] = {0, 0, -57, 57, 0};
        box(p, x - 2, anchor - 59, KEY_W + 4, KEY_H + 118, recess, border);
        box(p, x - STEP - 2, anchor - 2, KEY_W + 2 * STEP + 4, KEY_H + 4, recess, border);
        for (int i = 0; i < 5; i++) {
            char value[] = {i == 4 ? layouts[k->layout][k->row][k->col] : k->predicted[i], 0};
            bool focused = i == (k->suggestion < 0 ? 4 : k->suggestion);
            key_face(p, x + dx[i], anchor + dy[i], KEY_W, value, focused, false);
        }
    }
}

struct help_line { const char *buttons, *action; };
struct help_page { const char *name; struct help_line items[8]; };
static const struct help_page help[] = {
    {"Keyboard focus", {{"D-pad","Move between keys. Hold to repeat."}, {"A","Type the focused character."},
        {"Hold A","Open accents or symbols on the period key."}, {"L / R","Cycle letters, numbers, and symbols."},
        {"R2","Insert a space. Keep the same key focused."}, {"X","Delete a character. Hold to repeat."},
        {"Start","Use the action shown in the legend."}, {"B","Cancel typing."}}},
    {"Text focus", {{"Tap L2","Switch between the keys and the text."}, {"Left / Right","Move the cursor one character."},
        {"Double-tap","Tap Left or Right twice to move one word."}, {"Up / Down","Move to another field."},
        {"X","Delete the previous word."}, {"Tap L2","When all text starts selected, move to the end."}}},
    {"Selection mode", {{"Hold L2","Enter selection mode."}, {"Left / Right","Extend or shrink the selection."},
        {"A / Y","Copy or cut the selected text."}, {"B","Paste from the keyboard clipboard."},
        {"X","Delete the selection or previous word."}, {"Release L2","Clear the selection and resume typing."},
        {"Password / PIN","Copy and cut are unavailable in these fields."}}},
    {"Suggestions and pickers", {{"D-pad","Highlight one of the letter suggestions."},
        {"Double-tap","Tap the same direction twice to move between keys."},
        {"Left / Right","Browse accents or symbols."}, {"A","Use the highlighted character."}, {"B","Close the picker."}}},
    {"Passwords and PINs", {{"Hold SEL","Reveal a password until you release SEL."},
        {"Tap SEL","Open help with the password masked."}, {"Password","Letter suggestions are unavailable."},
        {"PIN","Opens the number pad."}}}
};

static void configured_help(const mp_keyboard *k,const char *text,char out[160])
{
 size_t used=0;out[0]=0;
 while(*text&&used<159){
  const char *value=NULL;size_t length=0;
  static const char *const tokens[]={"X","Y","L","R","L2","R2","Start"};
  for(unsigned i=0;i<MP_KS_COUNT;i++){size_t n=strlen(tokens[i]);if(!strncmp(text,tokens[i],n)&&(!text[n]||text[n]==' '||text[n]=='.'||text[n]=='/')){value=mp_keyboard_shortcut_label(&k->settings,i);length=n;break;}}
  if(!value&&(*text=='A'||*text=='B')&&(!text[1]||text[1]==' '||text[1]=='.'||text[1]=='/')){value=*text=='A'?mp_ui_controls_confirm_label():mp_ui_controls_back_label();length=1;}
  if(value){size_t n=strlen(value);if(n>159-used)n=159-used;memcpy(out+used,value,n);used+=n;text+=length;}else out[used++]=*text++;
 }out[used]=0;
}

static void draw_help(const mp_keyboard *k, uint32_t *p)
{
    dim(p, 185);
    box(p, 86, 50, 788, 620, base, border);
    rect(p, 86, 50, 788, 2, accent);
    label(p, 110, 84, 25, accent, "PocketKeys help");
    label(p, 110, 142, 19, ink, help[k->help].name);
    char page[] = {(char)('1' + k->help), ' ', '/', ' ', '5', 0};
    label(p, 793, 86, 15, muted, page);
    rect(p, 110, 114, 740, 1, border);
    for (unsigned i = 0; i < 8 && help[k->help].items[i].buttons; i++) {
        const struct help_line *line = &help[k->help].items[i];
        int y = 169 + (int)i * 53;
        rect(p, 328, y, 1, 52, border);
        char buttons[160],action[160];configured_help(k,line->buttons,buttons);configured_help(k,line->action,action);
        label(p, 312 - (int)mp_font_width_px(buttons, 14), y + 26, 14, accent, buttons);
        fit(p, 344, y + 26, 14, 502, ink, action);
        if (i < 7 && help[k->help].items[i + 1].buttons)
            rect(p, 110, y + 52, 740, 1, border);
    }
    rect(p, 110, 607, 740, 1, border);
    glyph(p, 110, 620, mp_icon_font_mp1_button_left_outline);
    label(p, 148, 636, 15, ink, "Previous");
    glyph(p, 271, 620, mp_icon_font_mp1_button_right_outline);
    label(p, 309, 636, 15, ink, "Next");
    glyph(p, 748, 620, mp_ui_controls_back_glyph());
    label(p, 786, 636, 15, ink, "Close");
}

static void blur_keys(uint32_t *pixels)
{
    enum { X = 126, Y = 495, W = 708, H = 169 };
    uint32_t rows[3][W];
    memcpy(rows[0], pixels + (Y - 1) * WIDTH + X, sizeof rows[0]);
    memcpy(rows[1], pixels + Y * WIDTH + X, sizeof rows[1]);
    for (int y = 0; y < H; y++) {
        memcpy(rows[(y + 2) % 3], pixels + (Y + y + 1) * WIDTH + X, sizeof rows[0]);
        for (int x = 1; x < W - 1; x++) {
            unsigned r = 0, g = 0, b = 0;
            for (int row = 0; row < 3; row++)
                for (int dx = -1; dx <= 1; dx++) {
                    uint32_t color = rows[row][x + dx];
                    r += (color >> 16) & 255;
                    g += (color >> 8) & 255;
                    b += color & 255;
                }
            pixels[(Y + y) * WIDTH + X + x] = mp_pixel_blend(
                (r / 9 << 16) | (g / 9 << 8) | (b / 9), base, 65);
        }
    }
}

void mp_keyboard_draw(const mp_keyboard *k, uint32_t *p)
{
    if (!mp_keyboard_active(k))
        return;
    rect(p, 0, 656, WIDTH, HEIGHT - 656, base);
    dim(p, 77);
    draw_field(k, p);
    bool text_mode = k->text_focus || k->selecting;
    rect(p, 122, DOCK_Y, 716, HEIGHT - DOCK_Y, border);
    rect(p, 123, DOCK_Y + 2, 714, HEIGHT - DOCK_Y - 2, base);
    rect(p, 122, DOCK_Y, 716, 2, accent);
    for (unsigned row = 0; row < 3; row++)
        for (unsigned col = 0; layouts[k->layout][row][col]; col++) {
            char letter[] = {layouts[k->layout][row][col], 0};
            int x = key_x(k->layout, row, col);
            key_face(p, x, 497 + (int)row * 57, k->layout == 3 ? 53 : KEY_W, letter, !text_mode && k->row == row && k->col == col,
                     text_mode || k->picker);
        }
    if (text_mode)
        blur_keys(p);
    if (k->selecting) {
        struct hint options[5];
        unsigned n = 0;
        if (!secret(&k->fields[k->field])) {
            options[n++] = (struct hint){mp_ui_controls_confirm_glyph(), "Copy"};
            options[n++] = (struct hint){mp_keyboard_shortcut_glyph(&k->settings, MP_KS_CUT), "Cut"};
        }
        options[n++] = (struct hint){mp_ui_controls_back_glyph(), "Paste"};
        options[n++] = (struct hint){mp_keyboard_shortcut_glyph(&k->settings, MP_KS_DELETE), "Delete"};
        options[n++] = (struct hint){mp_icon_font_mp1_button_select_outline, "Help"};
        hints(p, options, n, 690);
    } else if (k->text_focus) {
        char legend[128];
        snprintf(legend,sizeof legend,"Left / Right Cursor    %s%s Delete word",k->count > 1 ? "Up / Down Field    " : "",mp_keyboard_shortcut_label(&k->settings,MP_KS_DELETE));
        label(p, (WIDTH - (int)mp_font_width_px(legend, 14)) / 2, 690, 14, ink, legend);
    } else if (k->picker) {
        const struct hint options[] = {{mp_ui_controls_confirm_glyph(),"Use character"},
            {mp_icon_font_mp1_button_select_outline,"Help"}, {mp_ui_controls_back_glyph(),"Close"}};
        hints(p, options, sizeof options / sizeof *options, 690);
    } else {
        const struct hint options[] = {
            {mp_ui_controls_confirm_glyph(), "Type"},
            {mp_keyboard_shortcut_glyph(&k->settings, MP_KS_SPACE), "Space"},
            {mp_keyboard_shortcut_glyph(&k->settings, MP_KS_DELETE), "Delete"},
            {mp_keyboard_shortcut_glyph(&k->settings, MP_KS_ACCEPT), k->field + 1 < k->count ? "Next" : k->confirm},
            {mp_icon_font_mp1_button_select_outline, "Help"},
            {mp_ui_controls_back_glyph(), "Cancel"}
        };
        if (k->fields[k->field].type == MP_KEYBOARD_PIN) {
            struct hint pin[] = {options[0], options[2], options[3], options[4], options[5]};
            hints(p, pin, sizeof pin / sizeof *pin, 690);
        } else {
            hints(p, options, sizeof options / sizeof *options, 690);
        }
    }
    draw_popups(k, p);
    if (k->help >= 0)
        draw_help(k, p);
}

int mp_keyboard_draw_strided(mp_keyboard *k,uint32_t *pixels,ptrdiff_t xs,ptrdiff_t ys)
{
 if(!mp_keyboard_active(k))return 0;
 if(!pixels||!xs||!ys)return -1;
 if(xs==1&&ys==WIDTH){mp_keyboard_draw(k,pixels);return 0;}
 if(!k->strided_frame)k->strided_frame=malloc(WIDTH*HEIGHT*sizeof(uint32_t));
 if(!k->strided_frame)return -1;
 for(unsigned y=0;y<HEIGHT;y++)for(unsigned x=0;x<WIDTH;x++)k->strided_frame[y*WIDTH+x]=pixels[(ptrdiff_t)x*xs+(ptrdiff_t)y*ys];
 mp_keyboard_draw(k,k->strided_frame);
 for(unsigned y=0;y<HEIGHT;y++)for(unsigned x=0;x<WIDTH;x++)pixels[(ptrdiff_t)x*xs+(ptrdiff_t)y*ys]=k->strided_frame[y*WIDTH+x];
 return 0;
}
