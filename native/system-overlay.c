/* SPDX-License-Identifier: GPL-2.0-only */
#include "system-overlay.h"
#include "display.h"
#include "task-view.h"
#include "sdk/include/minpocket-font.h"
#include <minpocket/ui/ui.h>
#include <dlfcn.h>
#include <stdarg.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 960, HEIGHT = 720 };

/* The UI 2 calls the overlay uses, resolved from the shared library (it is loaded only when first needed, so the
 * launcher's start does not pay for it). */
struct ui2 {
    bool (*has)(uint32_t);
    mp_ui *(*create)(const mp_ui_config *);
    void (*invalidate)(mp_ui *);
    int64_t (*step)(mp_ui *, mp_ui_declare_fn, void *, uint64_t);
    int (*render)(mp_ui *, const mp_ui_target *, mp_ui_rect *, int);
    int (*painted_bounds)(const mp_ui *, mp_ui_rect *);
    void (*open)(mp_ui *, const char *, unsigned, const mp_ui_style *);
    void (*close)(mp_ui *);
    void (*image)(mp_ui *, const char *, const mp_ui_image *, mp_ui_fit, const mp_ui_style *);
    bool (*toast_post)(mp_ui *, const char *, const mp_ui_toast *);
    unsigned (*toast_count)(const mp_ui *, const char *);
    void (*toast_stack)(mp_ui *, const char *, const mp_ui_toast_stack_props *);
    void (*hud)(mp_ui *, const char *, bool *, const mp_ui_hud_props *);
    /* M5, optional: without them the launcher keeps its own power dialog and switcher. */
    int (*stats)(const mp_ui *, mp_ui_stats *);
    int (*action_dialog)(mp_ui *, const char *, bool *, const mp_ui_action_dialog_props *);
    int (*task_switcher)(mp_ui *, const char *, bool *, unsigned *, const mp_ui_task *, unsigned,
                         const mp_ui_task_switcher_props *);
    /* M7, optional: reduced motion over games. */
    void (*reduced_motion)(mp_ui *, bool);
};

enum { TASKS = 8, ICON_MAX = 1024 };

/* A task icon as straight ARGB for UI 2: ARGB icons are used as they are, XRGB and RGBA ones converted once. */
struct icon_copy {
    const uint32_t *source;
    unsigned width, height, format;
    uint32_t *argb;
};

/* The power dialog or the task switcher, drawn into the launcher's own frame over a Backdrop of what was below. */
struct modal {
    mp_ui *ui;
    int kind; /* enum mp_system_modal */
    uint32_t signature;
    /* power */
    char message[128];
    int pending;
    /* switcher */
    mp_ui_task tasks[TASKS];
    char titles[TASKS][64], statuses[TASKS][64], accepts[TASKS][16];
    unsigned count, selected;
    struct icon_copy icons[TASKS];
    mp_ui_image images[TASKS];
    /* the screen below, upright */
    uint32_t *below;
    uint32_t below_generation;
    int captured;
    /* the launcher's two frame buffers and the step count when each last took a render, for the buffer age */
    struct {
        const uint32_t *pixels;
        uint32_t frames;
    } buffers[2];
    int reduced; /* the display fades the modal in (mp_system_overlay_modal_motion) */
    /* the first frame's costs, for the kernel log */
    unsigned capture_us, frames;
    uint64_t opened_ns;
};

struct mp_system_overlay {
    struct ui2 api;
    mp_ui *ui;
    uint32_t *pixels; /* WIDTH x HEIGHT, straight alpha; untouched pages stay unallocated */
    mp_ui_rect shown; /* bounds on the plane, empty when hidden */
    int dirty;        /* the plane needs the pixels again */
    int top, volume;
    int hud_kind, brightness, brightness_maximum; /* the Hud shows the last level that changed */
    bool hud_visible;
    bool over_game; /* reduced motion while a game owns the screen */
    struct modal modal;
};

static void declare(mp_ui *ui, void *user)
{
    struct mp_system_overlay *o = user;
    mp_ui_style root = {.size = sizeof root, .dir = MP_UI_DIR_COL, .w = MP_UI_GROW(1), .h = MP_UI_GROW(1)};
    o->api.open(ui, "system", 0, &root);
    o->api.toast_stack(ui, "toasts", &(mp_ui_toast_stack_props){.size = sizeof(mp_ui_toast_stack_props), .top = o->top});
    o->api.hud(ui, "volume", &o->hud_visible,
               o->hud_kind == MP_UI_HUD_BRIGHTNESS
                   ? &(mp_ui_hud_props){.size = sizeof(mp_ui_hud_props), .kind = MP_UI_HUD_BRIGHTNESS,
                                        .value = o->brightness, .minimum = 0, .maximum = o->brightness_maximum}
                   : &(mp_ui_hud_props){.size = sizeof(mp_ui_hud_props), .kind = MP_UI_HUD_VOLUME, .value = o->volume,
                                        .minimum = 0, .maximum = 100});
    o->api.close(ui);
}

struct mp_system_overlay *mp_system_overlay_load(uint64_t now_ms)
{
    void *library = dlopen("libminpocket-ui.so.2", RTLD_NOW | RTLD_LOCAL);
    if (!library)
        return NULL;
    struct mp_system_overlay *o = calloc(1, sizeof *o);
    if (!o)
        goto fail;
    void *symbol;
#define RESOLVE(field, name)                                                                                            \
    if (!(symbol = dlsym(library, name)))                                                                              \
        goto fail;                                                                                                     \
    memcpy(&o->api.field, &symbol, sizeof symbol)
    RESOLVE(has, "mp_ui_has");
    RESOLVE(create, "mp_ui_create");
    RESOLVE(invalidate, "mp_ui_invalidate");
    RESOLVE(step, "mp_ui_step");
    RESOLVE(render, "mp_ui_render");
    RESOLVE(painted_bounds, "mp_ui_painted_bounds");
    RESOLVE(open, "mp_ui_open");
    RESOLVE(close, "mp_ui_close");
    RESOLVE(toast_post, "mp_ui_toast_post");
    RESOLVE(toast_count, "mp_ui_toast_count");
    RESOLVE(toast_stack, "mp_ui_toast_stack");
    RESOLVE(hud, "mp_ui_hud");
#undef RESOLVE
    if ((symbol = dlsym(library, "mp_ui_stats_get")))
        memcpy(&o->api.stats, &symbol, sizeof symbol);
    if ((symbol = dlsym(library, "mp_ui_image_element")))
        memcpy(&o->api.image, &symbol, sizeof symbol);
    if ((symbol = dlsym(library, "mp_ui_action_dialog")))
        memcpy(&o->api.action_dialog, &symbol, sizeof symbol);
    if ((symbol = dlsym(library, "mp_ui_task_switcher")))
        memcpy(&o->api.task_switcher, &symbol, sizeof symbol);
    if ((symbol = dlsym(library, "mp_ui_set_reduced_motion")))
        memcpy(&o->api.reduced_motion, &symbol, sizeof symbol);
    if (!o->api.has(MP_UI_FEATURE_OVERLAYS))
        goto fail;
    if (!(o->pixels = calloc((size_t)WIDTH * HEIGHT, sizeof *o->pixels)) ||
        !(o->ui = o->api.create(&(mp_ui_config){.size = sizeof(mp_ui_config), .width = WIDTH, .height = HEIGHT})))
        goto fail;
    o->api.step(o->ui, declare, o, now_ms * 1000u); /* an empty first frame: what follows fades and slides in */
    return o; /* the library stays loaded for the launcher's lifetime */
fail:
    if (o)
        free(o->pixels);
    free(o);
    dlclose(library);
    return NULL;
}

void mp_system_overlay_toast(struct mp_system_overlay *o, unsigned type, const char *message, const uint8_t *icon)
{
    if (!o || !message)
        return;
    /* enum mp_notification_type and mp_ui_toast_type list the same five types in the same order. */
    o->api.toast_post(o->ui, "toasts", &(mp_ui_toast){.size = sizeof(mp_ui_toast),
                                                     .type = type <= MP_UI_TOAST_ERROR ? (uint8_t)type : MP_UI_TOAST_NEUTRAL,
                                                     .message = message, .icon = icon});
}

void mp_system_overlay_volume(struct mp_system_overlay *o, int volume)
{
    if (!o)
        return;
    o->volume = volume;
    o->hud_kind = MP_UI_HUD_VOLUME;
    o->hud_visible = true;
    o->api.invalidate(o->ui);
}

void mp_system_overlay_brightness(struct mp_system_overlay *o, int level, int maximum)
{
    if (!o || maximum < 1)
        return;
    o->brightness = level;
    o->brightness_maximum = maximum;
    o->hud_kind = MP_UI_HUD_BRIGHTNESS;
    o->hud_visible = true;
    o->api.invalidate(o->ui);
}

void mp_system_overlay_top(struct mp_system_overlay *o, int top)
{
    if (!o || top == o->top)
        return;
    o->top = top;
    o->api.invalidate(o->ui);
}

void mp_system_overlay_game(struct mp_system_overlay *o, int game)
{
    if (!o || !o->api.reduced_motion || (game != 0) == o->over_game)
        return;
    o->over_game = game != 0;
    o->api.reduced_motion(o->ui, o->over_game);
    o->api.invalidate(o->ui);
}

int mp_system_overlay_visible(const struct mp_system_overlay *o)
{
    return o && (o->shown.w > 0 || o->hud_visible || o->api.toast_count(o->ui, "toasts"));
}

/* Copies the shown part of the straight-alpha buffer onto the plane surface as premultiplied ARGB. */
static void paint(const struct mp_font_surface *surface, void *context)
{
    const struct mp_system_overlay *o = context;
    for (unsigned y = 0; y < surface->height; ++y) {
        const uint32_t *row = o->pixels + (size_t)(o->shown.y + (int)y) * WIDTH + o->shown.x;
        for (unsigned x = 0; x < surface->width; ++x) {
            uint32_t p = row[x], a = p >> 24, out = 0;
            if (a == 255)
                out = p;
            else if (a)
                out = a << 24 | (((p >> 16 & 0xffu) * a + 127) / 255) << 16 | (((p >> 8 & 0xffu) * a + 127) / 255) << 8 |
                      ((p & 0xffu) * a + 127) / 255;
            surface->pixels[(ptrdiff_t)y * surface->y_stride + (ptrdiff_t)x * surface->x_stride] = out;
        }
    }
}

unsigned mp_system_overlay_update(struct mp_system_overlay *o, struct mp1_display *display, uint64_t now_ms)
{
    if (!o)
        return UINT32_MAX;
    uint64_t now_us = now_ms * 1000u;
    int64_t due = o->api.step(o->ui, declare, o, now_us);
    mp_ui_target target = {.size = sizeof target, .pixels = o->pixels, .width = WIDTH, .height = HEIGHT,
                           .stride = WIDTH, .age = 1, .flags = MP_UI_TARGET_TRANSPARENT};
    if (o->api.render(o->ui, &target, NULL, 0) > 0)
        o->dirty = 1;
    mp_ui_rect bounds = {0, 0, 0, 0};
    o->api.painted_bounds(o->ui, &bounds);
    int result = 0;
    if (bounds.w <= 0 || bounds.h <= 0) {
        if (o->shown.w > 0 || mp1_display_overlay_visible(display, MP1_OVERLAY_SYSTEM))
            result = mp1_display_overlay_hide(display, MP1_OVERLAY_SYSTEM);
        if (!result)
            o->shown = (mp_ui_rect){0, 0, 0, 0}, o->dirty = 0;
    } else if (o->dirty || memcmp(&bounds, &o->shown, sizeof bounds) ||
               !mp1_display_overlay_visible(display, MP1_OVERLAY_SYSTEM)) {
        mp_ui_rect previous = o->shown;
        o->shown = bounds;
        result = mp1_display_overlay_show(display, MP1_OVERLAY_SYSTEM, bounds.x, bounds.y, (unsigned)bounds.w,
                                          (unsigned)bounds.h, MP1_OVERLAY_ALPHA, paint, o);
        if (result)
            o->shown = previous;
        else
            o->dirty = 0;
    }
    if (result)
        return 8; /* the plane is busy (a flip is pending): try again shortly */
    if (due == MP_UI_IDLE)
        return UINT32_MAX;
    return due <= 0 ? 0 : (unsigned)((due + 999) / 1000);
}

/* ---- Power dialog and task switcher (T124 M5) ---- */

static uint64_t monotonic_ns(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
}

static uint32_t hash(uint32_t h, const void *data, size_t size)
{
    const unsigned char *bytes = data;
    for (size_t i = 0; i < size; ++i)
        h = (h ^ bytes[i]) * 16777619u;
    return h;
}

static uint32_t hash_text(uint32_t h, const char *text)
{
    return text ? hash(h, text, strlen(text) + 1) : hash(h, "", 1) ^ 1u;
}

static void declare_modal(mp_ui *ui, void *user)
{
    struct mp_system_overlay *o = user;
    struct modal *m = &o->modal;
    mp_ui_style root = {.size = sizeof root, .dir = MP_UI_DIR_COL, .w = MP_UI_GROW(1), .h = MP_UI_GROW(1)};
    o->api.open(ui, "modal", 0, &root);
    if (m->kind != MP_SYSTEM_MODAL_NONE && m->captured) {
        /* The screen below, sharp, as the page: the dialog's layer (with the Backdrop) fades in over it. */
        mp_ui_image below = {.size = sizeof below, .pixels = m->below, .width = WIDTH, .height = HEIGHT,
                             .generation = m->below_generation};
        mp_ui_style page = {.size = sizeof page, .w = MP_UI_GROW(1), .h = MP_UI_GROW(1)};
        o->api.image(ui, "below", &below, MP_UI_FIT_STRETCH, &page);
        mp_ui_backdrop_props backdrop = {.size = sizeof backdrop, .source = &below};
        bool open = true;
        if (m->kind == MP_SYSTEM_MODAL_POWER)
            o->api.action_dialog(ui, "power", &open,
                                 &(mp_ui_action_dialog_props){.size = sizeof(mp_ui_action_dialog_props),
                                                              .title = "Power", .message = m->message,
                                                              .accept = "Power off", .alternate = "Restart",
                                                              .back = "Cancel", .pending = m->pending != 0,
                                                              .backdrop = &backdrop});
        else
            o->api.task_switcher(ui, "switcher", &open, &m->selected, m->tasks, m->count,
                                 &(mp_ui_task_switcher_props){.size = sizeof(mp_ui_task_switcher_props),
                                                              .title = "Open applications", .accept = "Switch",
                                                              .close = "Close", .stop = "Stop job",
                                                              .force = "Force close", .back = "Back",
                                                              .backdrop = &backdrop});
    }
    o->api.close(ui);
}

/* The modal engine, created on first use with an empty first frame (so the first dialog fades in). */
static struct modal *modal_engine(struct mp_system_overlay *o, uint64_t now_ms)
{
    if (!o || !o->api.action_dialog || !o->api.task_switcher || !o->api.image)
        return NULL;
    struct modal *m = &o->modal;
    if (!m->ui) {
        if (!(m->ui = o->api.create(&(mp_ui_config){.size = sizeof(mp_ui_config), .width = WIDTH, .height = HEIGHT})))
            return NULL;
        o->api.step(m->ui, declare_modal, o, now_ms * 1000u);
    }
    return m;
}

static int modal_set(struct modal *m, int kind, uint32_t signature, struct mp_system_overlay *o)
{
    if (m->kind != kind) {
        m->kind = kind;
        m->captured = 0; /* a new modal blurs the screen below again */
        m->frames = 0;
        m->opened_ns = monotonic_ns();
    } else if (m->signature == signature)
        return 0;
    m->signature = signature;
    o->api.invalidate(m->ui);
    return 1;
}

int mp_system_overlay_power(struct mp_system_overlay *o, const char *message, int pending, uint64_t now_ms)
{
    struct modal *m = modal_engine(o, now_ms);
    if (!m)
        return -1;
    if (!message)
        message = "Choose a power action.";
    uint32_t signature = hash_text(hash(2166136261u, &pending, sizeof pending), message);
    if (m->kind != MP_SYSTEM_MODAL_POWER || m->signature != signature) {
        snprintf(m->message, sizeof m->message, "%s", message);
        m->pending = pending;
    }
    return modal_set(m, MP_SYSTEM_MODAL_POWER, signature, o);
}

static uint32_t next_icon_generation = 1;

/* Straight ARGB for UI 2; NULL when there is no usable icon (the switcher then shows the initial). */
static const uint32_t *icon_argb(struct icon_copy *copy, const struct mp_task_view *task, uint32_t *generation)
{
    if (!task->icon || !task->icon_width || !task->icon_height || task->icon_width > ICON_MAX ||
        task->icon_height > ICON_MAX)
        return NULL;
    if (task->icon_format == MP_TASK_ICON_ARGB) {
        *generation = 1;
        return task->icon;
    }
    if (copy->argb && copy->source == task->icon && copy->width == task->icon_width &&
        copy->height == task->icon_height && copy->format == task->icon_format)
        return copy->argb;
    free(copy->argb);
    size_t area = (size_t)task->icon_width * task->icon_height;
    *copy = (struct icon_copy){0};
    if (!(copy->argb = malloc(area * sizeof *copy->argb)))
        return NULL;
    for (size_t i = 0; i < area; ++i) {
        uint32_t p = task->icon[i];
        copy->argb[i] = task->icon_format == MP_TASK_ICON_RGBA ? p << 24 | p >> 8 : p | 0xff000000u;
    }
    copy->source = task->icon, copy->width = task->icon_width, copy->height = task->icon_height;
    copy->format = task->icon_format;
    *generation = ++next_icon_generation;
    return copy->argb;
}

int mp_system_overlay_switcher(struct mp_system_overlay *o, const struct mp_task_view *tasks, unsigned count,
                               unsigned selected, uint64_t now_ms)
{
    struct modal *m = modal_engine(o, now_ms);
    if (!m || !tasks || !count)
        return -1;
    if (count > TASKS)
        count = TASKS;
    uint32_t signature = hash(hash(2166136261u, &count, sizeof count), &selected, sizeof selected);
    for (unsigned i = 0; i < count; ++i) {
        const struct mp_task_view *t = &tasks[i];
        unsigned flags = t->closable | t->can_stop << 1 | t->can_force << 2;
        signature = hash_text(hash_text(hash_text(signature, t->title), t->status), t->accept);
        signature = hash(hash(signature, &t->icon, sizeof t->icon), &flags, sizeof flags);
    }
    if (m->kind == MP_SYSTEM_MODAL_SWITCHER && m->signature == signature)
        return 0;
    m->count = count;
    m->selected = selected < count ? selected : 0;
    for (unsigned i = 0; i < count; ++i) {
        const struct mp_task_view *t = &tasks[i];
        snprintf(m->titles[i], sizeof m->titles[i], "%s", t->title ? t->title : "");
        snprintf(m->statuses[i], sizeof m->statuses[i], "%s", t->status ? t->status : "");
        snprintf(m->accepts[i], sizeof m->accepts[i], "%s", t->accept ? t->accept : "");
        uint32_t generation = 1;
        const uint32_t *argb = icon_argb(&m->icons[i], t, &generation);
        m->images[i] = (mp_ui_image){.size = sizeof(mp_ui_image), .pixels = argb, .width = (int)t->icon_width,
                                     .height = (int)t->icon_height, .generation = generation};
        m->tasks[i] = (mp_ui_task){.size = sizeof(mp_ui_task), .title = m->titles[i],
                                   .status = t->status ? m->statuses[i] : NULL,
                                   .icon = argb ? &m->images[i] : NULL,
                                   .accept = t->accept ? m->accepts[i] : NULL,
                                   .flags = (uint8_t)((t->closable ? MP_UI_TASK_CLOSABLE : 0) |
                                                      (t->can_stop ? MP_UI_TASK_STOPPABLE : 0) |
                                                      (t->can_force ? MP_UI_TASK_FORCEABLE : 0))};
    }
    return modal_set(m, MP_SYSTEM_MODAL_SWITCHER, signature, o);
}

int mp_system_overlay_modal_close(struct mp_system_overlay *o)
{
    if (!o || !o->modal.ui || o->modal.kind == MP_SYSTEM_MODAL_NONE)
        return 0;
    o->modal.kind = MP_SYSTEM_MODAL_NONE;
    o->modal.captured = 0;
    o->api.invalidate(o->modal.ui);
    return 1;
}

void mp_system_overlay_modal_recapture(struct mp_system_overlay *o)
{
    if (o && o->modal.ui && o->modal.kind != MP_SYSTEM_MODAL_NONE && o->modal.captured) {
        o->modal.captured = 0;
        o->api.invalidate(o->modal.ui);
    }
}

int mp_system_overlay_modal_motion(struct mp_system_overlay *o, int reduced)
{
    if (!o || !o->modal.ui || !o->api.reduced_motion)
        return -1;
    o->api.reduced_motion(o->modal.ui, reduced != 0);
    o->modal.reduced = reduced != 0;
    return 0;
}

int mp_system_overlay_modal_needs_below(const struct mp_system_overlay *o)
{
    return o && o->modal.ui && o->modal.kind != MP_SYSTEM_MODAL_NONE && !o->modal.captured;
}

static unsigned wait_ms(int64_t due)
{
    if (due == MP_UI_IDLE)
        return UINT32_MAX;
    return due <= 0 ? 0 : (unsigned)((due + 999) / 1000);
}

static void modal_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
static void modal_log(const char *format, ...)
{
    char line[200];
    va_list args;
    va_start(args, format);
    int n = vsnprintf(line, sizeof line, format, args);
    va_end(args);
    int fd = n < 0 ? -1 : open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
    if (fd >= 0) {
        (void)dprintf(fd, "<6>minpocket-launcher: modal: %s\n", line);
        close(fd);
    }
}

int mp_system_overlay_modal_capture(struct mp_system_overlay *o, const uint32_t *pixels, unsigned pitch)
{
    struct modal *m = o ? &o->modal : NULL;
    if (!m || !m->ui || m->kind == MP_SYSTEM_MODAL_NONE || !pixels || pitch < HEIGHT * sizeof *pixels)
        return -1;
    unsigned stride = pitch / sizeof *pixels;
    uint64_t started = monotonic_ns();
    if (!m->below && !(m->below = malloc((size_t)WIDTH * HEIGHT * sizeof *m->below)))
        return -1;
    /* The frame as stored on the portrait panel: buffer row r holds logical column WIDTH - 1 - r. Rows are read in
     * order (the scanout buffers are uncached), 16 at a time into a cached band, then written 16 pixels at a time. */
    static uint32_t band[16 * HEIGHT];
    for (unsigned r0 = 0; r0 < WIDTH; r0 += 16) {
        for (unsigned i = 0; i < 16; ++i)
            memcpy(band + i * HEIGHT, pixels + (size_t)(r0 + i) * stride, HEIGHT * sizeof *pixels);
        for (unsigned y = 0; y < HEIGHT; ++y) {
            uint32_t *out = m->below + (size_t)y * WIDTH + (WIDTH - 16 - r0);
            for (unsigned i = 0; i < 16; ++i)
                out[15 - i] = band[i * HEIGHT + y] | 0xff000000u;
        }
    }
    m->captured = 1;
    ++m->below_generation;
    memset(m->buffers, 0, sizeof m->buffers); /* unknown contents: repaint everything once in each buffer */
    m->capture_us = (unsigned)((monotonic_ns() - started) / 1000);
    o->api.invalidate(m->ui);
    return 0;
}

static unsigned modal_paint(struct mp_system_overlay *o, uint32_t *pixels, unsigned pitch, uint64_t now_ms,
                            int settle);
unsigned mp_system_overlay_modal_paint(struct mp_system_overlay *o, uint32_t *pixels, unsigned pitch,
                                       uint64_t now_ms)
{
    return modal_paint(o, pixels, pitch, now_ms, 1);
}

unsigned mp_system_overlay_modal_paint_first(struct mp_system_overlay *o, uint32_t *pixels, unsigned pitch,
                                             uint64_t now_ms)
{
    return modal_paint(o, pixels, pitch, now_ms, 0);
}

static unsigned modal_paint(struct mp_system_overlay *o, uint32_t *pixels, unsigned pitch, uint64_t now_ms,
                            int settle)
{
    struct modal *m = o ? &o->modal : NULL;
    if (!m || !m->ui || m->kind == MP_SYSTEM_MODAL_NONE || !m->captured || !pixels || pitch < HEIGHT * sizeof *pixels)
        return UINT32_MAX;
    unsigned stride = pitch / sizeof *pixels;
    uint64_t stepped = monotonic_ns();
    uint64_t now_us = now_ms * 1000u;
    int64_t due = o->api.step(m->ui, declare_modal, o, now_us);
    /* Faded in by the display: the Backdrop's blur step follows at once, so this frame is the finished one; the
     * first frame (the dialog over the sharp screen, mp_system_overlay_modal_paint_first) is on the fading plane. */
    for (int i = 0; settle && m->reduced && i < 3 && due != MP_UI_IDLE && due <= 2000; ++i)
        now_us += due > 0 ? (uint64_t)due : 1u, due = o->api.step(m->ui, declare_modal, o, now_us);
    uint64_t rendered = monotonic_ns();
    /* Buffer age in steps, so a change after the fade repaints only its damage; 0 (everything) when unknown. */
    mp_ui_stats stats = {.size = sizeof stats};
    unsigned age = 0, slot = 0;
    if (o->api.stats && !o->api.stats(m->ui, &stats)) {
        slot = m->buffers[0].pixels == pixels ? 0 : m->buffers[1].pixels == pixels ? 1 : !m->buffers[0].pixels ? 0 : 1;
        if (m->buffers[slot].pixels == pixels && stats.frames > m->buffers[slot].frames)
            age = stats.frames - m->buffers[slot].frames;
    }
    mp_ui_target target = {.size = sizeof target, .pixels = pixels, .width = HEIGHT, .height = WIDTH,
                           .stride = (int)stride, .age = age, .orientation = MP_UI_ORIENT_270};
    if (o->api.render(m->ui, &target, NULL, 0) >= 0 && o->api.stats)
        m->buffers[slot].pixels = pixels, m->buffers[slot].frames = stats.frames;
    uint64_t done = monotonic_ns();
    if (m->frames++ < 2) /* the first frame, and the second (the blur) */
        modal_log("%s frame %u: capture %u us, step %llu us, render %llu us, %llu us after it opened",
                  m->kind == MP_SYSTEM_MODAL_POWER ? "power" : "switcher", m->frames, m->frames == 1 ? m->capture_us : 0,
                  (unsigned long long)(rendered - stepped) / 1000, (unsigned long long)(done - rendered) / 1000,
                  (unsigned long long)(done - m->opened_ns) / 1000);
    return wait_ms(due);
}

unsigned mp_system_overlay_modal_idle(struct mp_system_overlay *o, uint64_t now_ms)
{
    struct modal *m = o ? &o->modal : NULL;
    if (!m || !m->ui || m->kind != MP_SYSTEM_MODAL_NONE)
        return UINT32_MAX;
    unsigned wait = wait_ms(o->api.step(m->ui, declare_modal, o, now_ms * 1000u));
    if (wait == UINT32_MAX && m->below) {
        /* Closed and the Backdrop released: give back the copy of the screen and the converted icons too. */
        free(m->below);
        m->below = NULL;
        for (unsigned i = 0; i < TASKS; ++i) {
            free(m->icons[i].argb);
            m->icons[i] = (struct icon_copy){0};
        }
    }
    return wait;
}
