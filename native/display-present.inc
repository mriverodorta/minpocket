/* SPDX-License-Identifier: GPL-2.0-only */
/* Present mailbox server (session/direct-present.h; T124 option 3 test, 2026-12-06). While a direct-AV game owns the
 * display, the game hands each frame's framebuffer to this thread, which commits it together with any staged system
 * surface (toast, Hud) in one atomic commit on the game's DRM file. The launcher then never commits on its own while
 * the game presents, so a system surface costs the game no frame. /run/minpocket-direct-present-off disables it for
 * the next game (A/B tests); the game then flips by itself as before. */
#include <linux/futex.h>
#include <sys/syscall.h>

struct mp1_present {
    pthread_mutex_t mutex;
    pthread_t thread;
    struct mp1_display *display;
    struct mp_direct_present *box;
    int fd, stop;
    uint32_t primary, primary_fb;
    uint64_t last_request_ns, taken_ns;
    /* The next system-surface update, committed with the next game frame. */
    int staged, show;
    unsigned slot, buffer;
    uint32_t plane, props[MP1_PLANE_PROPS];
    uint64_t values[MP1_PLANE_PROPS];
    unsigned staged_failures;
    unsigned long requests, with_surface, failures, alone;
};

static long present_futex(uint32_t *word, int op, uint32_t value, const struct timespec *timeout)
{
    return syscall(SYS_futex, word, op, value, timeout, NULL, 0);
}

static int present_add_surface(struct mp1_present *p, drmModeAtomicReq *request)
{
    for (unsigned i = 0; i < MP1_PLANE_PROPS; ++i)
        if (!p->props[i] ? i != MP1_PLANE_ALPHA : drmModeAtomicAddProperty(request, p->plane, p->props[i], p->values[i]) < 0)
            return -1;
    return 0;
}

/* After a commit took the staged surface: its buffer is the front one now. Mutex held. */
static void present_surface_taken(struct mp1_present *p)
{
    struct mp1_overlay *overlay = &p->display->overlay[p->slot];
    if (p->show)
        overlay->front = p->buffer;
    p->staged = 0, p->staged_failures = 0;
    p->taken_ns = mp1_boot_ns();
}

static int present_commit(struct mp1_present *p, uint32_t fb, uint64_t user_data)
{
    int result = -1, surface = 0;
    for (int attempt = 0; attempt < 2 && result; ++attempt) {
        drmModeAtomicReq *request = drmModeAtomicAlloc();
        if (!request)
            return -ENOMEM;
        surface = attempt == 0 && p->staged;
        if (drmModeAtomicAddProperty(request, p->primary, p->primary_fb, fb) < 0 ||
            (surface && present_add_surface(p, request))) {
            drmModeAtomicFree(request);
            if (surface)
                continue;
            return -EINVAL;
        }
        result = drmModeAtomicCommit(p->fd, request, DRM_MODE_ATOMIC_NONBLOCK | DRM_MODE_PAGE_FLIP_EVENT,
                                     (void *)(uintptr_t)user_data) ? -errno : 0;
        drmModeAtomicFree(request);
        if (result == -EBUSY)
            break; /* the game's previous frame is still pending: the surface would not help */
        if (result && surface && ++p->staged_failures >= 8)
            p->staged = 0; /* the plane does not take it: drop the update rather than retry it every frame */
    }
    if (!result && surface)
        present_surface_taken(p), ++p->with_surface;
    return result;
}

/* A staged surface while the game shows no new frames (paused): commit it alone. Mutex held. */
static void present_commit_alone(struct mp1_present *p)
{
    drmModeAtomicReq *request = drmModeAtomicAlloc();
    if (!request)
        return;
    if (!present_add_surface(p, request) && !drmModeAtomicCommit(p->fd, request, DRM_MODE_ATOMIC_NONBLOCK, NULL))
        present_surface_taken(p), ++p->alone;
    else if (++p->staged_failures >= 8)
        p->staged = 0;
    drmModeAtomicFree(request);
}

static void *present_worker(void *arg)
{
    struct mp1_present *p = arg;
    (void)pthread_setname_np(pthread_self(), "mp-kms-present");
    struct sched_param priority = {.sched_priority = 1};
    (void)pthread_setschedparam(pthread_self(), SCHED_FIFO, &priority);
    struct mp_direct_present *box = p->box;
    __atomic_store_n(&box->version, MP_DIRECT_PRESENT_VERSION, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&p->stop, __ATOMIC_ACQUIRE)) {
        uint32_t request = __atomic_load_n(&box->request, __ATOMIC_ACQUIRE);
        if (request == __atomic_load_n(&box->done, __ATOMIC_RELAXED)) {
            pthread_mutex_lock(&p->mutex);
            int staged = p->staged;
            uint64_t idle = mp1_boot_ns() - p->last_request_ns;
            if (staged && idle >= 34000000ull)
                present_commit_alone(p), staged = p->staged;
            pthread_mutex_unlock(&p->mutex);
            struct timespec timeout = {0, staged ? 34000000L : 100000000L};
            present_futex(&box->request, FUTEX_WAIT, request, &timeout);
            continue;
        }
        pthread_mutex_lock(&p->mutex);
        int result = present_commit(p, box->fb, box->user_data);
        __atomic_store_n(&p->last_request_ns, mp1_boot_ns(), __ATOMIC_RELAXED);
        ++p->requests;
        if (result)
            ++p->failures;
        pthread_mutex_unlock(&p->mutex);
        box->result = result;
        __atomic_store_n(&box->done, request, __ATOMIC_RELEASE);
        present_futex(&box->done, FUTEX_WAKE, INT32_MAX, NULL);
    }
    __atomic_store_n(&box->version, 0, __ATOMIC_RELEASE);
    return NULL;
}

/* The primary plane of the display's CRTC and its FB_ID property, on the game's file. */
static int present_primary(int fd, unsigned crtc_index, uint32_t *plane_id, uint32_t *fb_prop)
{
    drmModePlaneRes *planes = drmModeGetPlaneResources(fd);
    for (unsigned i = 0; planes && i < planes->count_planes && !*plane_id; ++i) {
        drmModePlane *plane = drmModeGetPlane(fd, planes->planes[i]);
        if (!plane || !(plane->possible_crtcs & (1u << crtc_index))) {
            drmModeFreePlane(plane);
            continue;
        }
        drmModeObjectProperties *props = drmModeObjectGetProperties(fd, plane->plane_id, DRM_MODE_OBJECT_PLANE);
        int primary = 0;
        uint32_t fb = 0;
        for (unsigned j = 0; props && j < props->count_props; ++j) {
            drmModePropertyRes *prop = drmModeGetProperty(fd, props->props[j]);
            if (prop && !strcmp(prop->name, "type"))
                primary = props->prop_values[j] == DRM_PLANE_TYPE_PRIMARY;
            if (prop && !strcmp(prop->name, "FB_ID"))
                fb = prop->prop_id;
            drmModeFreeProperty(prop);
        }
        drmModeFreeObjectProperties(props);
        if (primary && fb)
            *plane_id = plane->plane_id, *fb_prop = fb;
        drmModeFreePlane(plane);
    }
    drmModeFreePlaneResources(planes);
    return *plane_id ? 0 : -1;
}

static void present_start(struct mp1_display *display, void *shared)
{
    if (display->present || !access("/run/minpocket-direct-present-off", F_OK))
        return;
    struct mp1_present *p = calloc(1, sizeof *p);
    if (!p)
        return;
    p->display = display;
    p->fd = display->game_fd;
    p->box = (struct mp_direct_present *)((char *)shared + MP_DIRECT_PRESENT_OFFSET);
    if (drmSetClientCap(p->fd, DRM_CLIENT_CAP_ATOMIC, 1) ||
        present_primary(p->fd, display->crtc_index, &p->primary, &p->primary_fb) ||
        pthread_mutex_init(&p->mutex, NULL)) {
        free(p);
        return;
    }
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 128 * 1024);
    int error = pthread_create(&p->thread, &attr, present_worker, p);
    pthread_attr_destroy(&attr);
    if (error) {
        pthread_mutex_destroy(&p->mutex);
        free(p);
        return;
    }
    display->present = p;
}

static void present_stop(struct mp1_display *display)
{
    struct mp1_present *p = display->present;
    if (!p)
        return;
    __atomic_store_n(&p->stop, 1, __ATOMIC_RELEASE);
    present_futex(&p->box->request, FUTEX_WAKE, INT32_MAX, NULL); /* or its wait times out (at most 100 ms) */
    pthread_join(p->thread, NULL);
    FILE *log = fopen("/run/minpocket-direct-present.log", "a");
    if (log) {
        fprintf(log, "requests=%lu with_surface=%lu alone=%lu failures=%lu\n", p->requests, p->with_surface, p->alone,
                p->failures);
        fclose(log);
    }
    pthread_mutex_destroy(&p->mutex);
    free(p);
    display->present = NULL;
}

/* True while the game presents through the mailbox: system surfaces are staged, not committed. */
static int present_active(struct mp1_display *display)
{
    struct mp1_present *p = display->present;
    return p && display->game_active && __atomic_load_n(&p->box->consumer, __ATOMIC_ACQUIRE) &&
           mp1_boot_ns() - __atomic_load_n(&p->last_request_ns, __ATOMIC_RELAXED) < 100000000ull;
}
