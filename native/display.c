// SPDX-License-Identifier: GPL-2.0-only
#define _GNU_SOURCE
#include "display.h"
#include "frame-pacing.h"
#include "font.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <xf86drm.h>
#include <drm_fourcc.h>
#include <linux/dma-buf.h>

static int select_drm_output(struct mp1_display *display)
{
    int fd = display->fd;
    drmModeRes *resources = drmModeGetResources(fd);
    if (!resources)
        return -1;

    int found = 0;
    for (int i = 0; i < resources->count_connectors && !found; ++i) {
        drmModeConnector *connector = drmModeGetConnector(fd, resources->connectors[i]);
        if (!connector)
            continue;
        if (connector->connector_type == DRM_MODE_CONNECTOR_DSI &&
            connector->connection == DRM_MODE_CONNECTED) {
            drmModeModeInfo normal = {0}, fast = {0};
            for (int j = 0; j < connector->count_modes; ++j) {
                drmModeModeInfo *candidate = &connector->modes[j];
                if (candidate->hdisplay != MP1_HEIGHT || candidate->vdisplay != MP1_WIDTH)
                    continue;
                if (candidate->clock == 74250)
                    normal = *candidate;
                else if (candidate->clock == 99000 &&
                         candidate->htotal == 808 && candidate->vtotal == 1021)
                    fast = *candidate;
            }
            if (normal.clock) {
                for (int k = 0; k < connector->count_encoders && !found; ++k) {
                    drmModeEncoder *encoder = drmModeGetEncoder(fd, connector->encoders[k]);
                    if (!encoder)
                        continue;
                    for (int n = 0; n < resources->count_crtcs && n < 32; ++n) {
                        if (!(encoder->possible_crtcs & (1u << n)))
                            continue;
                        display->connector = connector->connector_id;
                        display->crtc = resources->crtcs[n];
                        display->crtc_index = n;
                        display->mode = display->mode_60 = normal;
                        display->mode_120 = fast;
                        found = 1;
                        break;
                    }
                    drmModeFreeEncoder(encoder);
                }
            }
        }
        drmModeFreeConnector(connector);
    }
    drmModeFreeResources(resources);
    return found ? 0 : -1;
}

static int create_frame(int fd, struct mp1_frame *frame, unsigned width, unsigned height,
                        struct mp1_display_profile *profile)
{
    struct drm_mode_create_dumb buffer = {
        .width = width, .height = height, .bpp = 32
    };
    uint32_t fb;
    uint64_t start = profile ? mp1_boot_ns() : 0;
    if (ioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &buffer))
        return -1;
    if (profile) {
        profile->allocation = mp1_boot_ns() - start;
        start = mp1_boot_ns();
    }
    if (buffer.pitch < width * sizeof(uint32_t) ||
        buffer.size < (uint64_t)buffer.pitch * height ||
        drmModeAddFB(fd, width, height, 24, 32,
                     buffer.pitch, buffer.handle, &fb))
        goto destroy;
    if (profile) {
        profile->framebuffer = mp1_boot_ns() - start;
        start = mp1_boot_ns();
    }

    struct drm_mode_map_dumb map = { .handle = buffer.handle };
    if (ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &map))
        goto remove;
    if (profile) {
        profile->map_ioctl = mp1_boot_ns() - start;
        start = mp1_boot_ns();
    }
    void *pixels = mmap(NULL, buffer.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, map.offset);
    if (pixels == MAP_FAILED)
        goto remove;
    if (profile)
        profile->mmap = mp1_boot_ns() - start;

    *frame = (struct mp1_frame){
        .fb = fb, .pitch = buffer.pitch, .handle = buffer.handle,
        .size = buffer.size, .pixels = pixels
    };
    return 0;

remove:
    drmModeRmFB(fd, fb);
destroy: {
    struct drm_mode_destroy_dumb handle = { .handle = buffer.handle };
    ioctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &handle);
    return -1;
}
}

static int open_card(struct mp1_display *display, const char *path)
{
    uint64_t start = mp1_boot_ns();
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0)
        return -1;
    display->profile.open = mp1_boot_ns() - start;
    display->fd = fd;
    start = mp1_boot_ns();
    int result = drmSetMaster(fd);
    display->profile.master = mp1_boot_ns() - start;
    if (result)
        goto failed;
    start = mp1_boot_ns();
    result = select_drm_output(display);
    display->profile.discovery = mp1_boot_ns() - start;
    uint64_t monotonic = 0;
    if (!drmGetCap(fd, DRM_CAP_TIMESTAMP_MONOTONIC, &monotonic))
        display->monotonic_timestamps = monotonic == 1;
    if (!result && !create_frame(fd, &display->front, MP1_HEIGHT, MP1_WIDTH, &display->profile))
        return 0;

failed:
    close(fd);
    display->fd = -1;
    return -1;
}

int mp1_display_open(struct mp1_display *display)
{
    *display = (struct mp1_display){ .fd = -1, .game_fd = -1, .game_volume_fd = -1 };
    for (unsigned i = 0; i < MP1_OVERLAYS; ++i)
        display->overlay[i].fd = -1;
    for (unsigned i = 0; i < 8; ++i) {
        char path[32];
        snprintf(path, sizeof path, "/dev/dri/card%u", i);
        if (!open_card(display, path))
            return 0;
    }
    return -1;
}

int mp1_display_show(struct mp1_display *display)
{
    display->presented_ns = 0;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    display->modeset_start_monotonic = (uint64_t)now.tv_sec * 1000000000 + now.tv_nsec;
    return drmModeSetCrtc(display->fd, display->crtc, display->front.fb, 0, 0,
                          &display->connector, 1, &display->mode);
}

int mp1_display_set_refresh(struct mp1_display *display, unsigned hz)
{
    drmModeModeInfo next;
    if (display->flip_pending)
        return -1;
    if (hz == 60)
        next = display->mode_60;
    else if (hz == 120 && display->mode_120.clock)
        next = display->mode_120;
    else
        return -1;
    if (display->show_pending) {
        display->mode = next;
        display->presented_ns = 0;
        return 0;
    }

    int ret = drmModeSetCrtc(display->fd, display->crtc, display->front.fb, 0, 0,
                             &display->connector, 1, &next);
    if (!ret) {
        display->mode = next;
        display->presented_ns = 0;
    }
    return ret;
}

static int flip_submit_flush(struct mp1_display *display);

int mp1_display_wait_refresh(struct mp1_display *display)
{
    /* DRM ownership transfer must flush a staged launcher frame first. */
    if (display->deferred_flip_ns) {
        if(display->submit_worker){if(flip_submit_flush(display))return -1;}
        display->deferred_flip_ns = mp1_boot_ns();
        if (mp1_display_service_flip(display)) return -1;
    }
    drmVBlank wait = {0};
    wait.request.type = DRM_VBLANK_RELATIVE |
        (display->crtc_index << DRM_VBLANK_HIGH_CRTC_SHIFT);
    wait.request.sequence = 1;
    int result = drmWaitVBlank(display->fd, &wait);
    if (!result)
        display->last_sequence = wait.reply.sequence;
    return result;
}

int mp1_display_confirm_first(struct mp1_display *display)
{
    drmVBlank query = {0};
    query.request.type = DRM_VBLANK_RELATIVE |
        (display->crtc_index << DRM_VBLANK_HIGH_CRTC_SHIFT);
    /* The blocking modeset already waits for scanout completion. Reuse its confirmed
     * refresh only when the timestamp proves it occurred after this modeset. */
    if (display->monotonic_timestamps && !drmWaitVBlank(display->fd, &query)) {
        uint64_t time = (uint64_t)query.reply.tval_sec * 1000000000 +
                        (uint64_t)query.reply.tval_usec * 1000;
        if (query.reply.sequence && time >= display->modeset_start_monotonic) {
            display->last_sequence = query.reply.sequence;
            return 0;
        }
    }
    return mp1_display_wait_refresh(display);
}

struct mp1_frame *mp1_display_back_buffer(struct mp1_display *display)
{
    if (display->flip_pending)
        return NULL;
    if (!display->back.fb && create_frame(display->fd, &display->back, MP1_HEIGHT, MP1_WIDTH, NULL))
        return NULL;
    return &display->back;
}


/* Opt-in KMS timing log. /run is RAM, so stop appending at 1 MiB. */
static FILE *kms_profile_log(void)
{
    if(access("/run/minpocket-render-profile-enable",F_OK))return NULL;
    struct stat st;
    if(!stat("/run/minpocket-kms-profile",&st)&&st.st_size>=1024*1024)return NULL;
    return fopen("/run/minpocket-kms-profile","a");
}
#include "display-submit.inc"
#include "session/direct-present.h"
#include "display-present.inc"

/* Borrow one CLOEXEC export per launcher buffer. Do not create a new GEM
 * reference with GETFB on every frame. The display owns both buffers until exit. */
int mp1_display_frame_dma(struct mp1_display *d,struct mp1_frame *frame){
 if(!d||!frame||(frame!=&d->front&&frame!=&d->back)||!frame->handle)return -1;
 if(frame->dma_fd_plus_one)return frame->dma_fd_plus_one-1;
 int fd=-1;if(drmPrimeHandleToFD(d->fd,frame->handle,DRM_CLOEXEC|DRM_RDWR,&fd))return -1;
 frame->dma_fd_plus_one=fd+1;return fd;
}

int mp1_display_flip(struct mp1_display *display)
{
    if (display->flip_pending || !display->back.fb)
        return -1;
    if (display->show_pending) {
        /* First launcher frame after a game: a full modeset with the new frame replaces the game's. */
        struct timespec monotonic;
        clock_gettime(CLOCK_MONOTONIC, &monotonic);
        display->modeset_start_monotonic = (uint64_t)monotonic.tv_sec * 1000000000 + monotonic.tv_nsec;
        if (drmModeSetCrtc(display->fd, display->crtc, display->back.fb, 0, 0,
                           &display->connector, 1, &display->mode))
            return -1;
        struct mp1_frame previous = display->front;
        display->front = display->back;
        display->back = previous;
        display->show_pending = 0;
        display->presented_ns = 0;
        return 0;
    }
    uint64_t now = mp1_boot_ns();
    uint64_t period = display->mode.clock ?
        UINT64_C(1000000)*display->mode.htotal*display->mode.vtotal/display->mode.clock : 0;
    uint64_t submit = mp_frame_submit_at(display->presented_ns,period,display->pacing_fps,now);
    if (submit > now || display->submit_worker) {
        display->deferred_flip_ns = submit;
        display->flip_started_ns = now;
        display->flip_pending = 1;
        (void)flip_submit_schedule(display,submit);
        return 0;
    }
    if (drmModePageFlip(display->fd, display->crtc, display->back.fb,
                        DRM_MODE_PAGE_FLIP_EVENT, display))
        return -1;
    display->flip_started_ns = mp1_boot_ns();
    display->flip_pending = 1;
    return 0;
}

int mp1_display_service_flip(struct mp1_display *display)
{
    if(!display->deferred_flip_ns)return 0;
    if(display->submit_worker){int state=flip_submit_state(display);if(state==2){display->deferred_flip_ns=0;return 0;}if(state==3){display->deferred_flip_ns=0;display->flip_pending=0;display->flip_started_ns=0;return -1;}return 0;}
    if(mp1_boot_ns() < display->deferred_flip_ns)return 0;
    uint64_t due=display->deferred_flip_ns;
    display->deferred_flip_ns = 0;
    {FILE *log=kms_profile_log();if(log){fprintf(log,"submit_ns=%llu due_ns=%llu previous_ns=%llu sequence=%u fb=%u\n",(unsigned long long)mp1_boot_ns(),(unsigned long long)due,(unsigned long long)display->presented_ns,display->last_sequence,display->back.fb);fclose(log);}}
    if (!drmModePageFlip(display->fd,display->crtc,display->back.fb,
                         DRM_MODE_PAGE_FLIP_EVENT,display)) return 0;
    display->flip_pending = 0;
    display->flip_started_ns = 0;
    return -1;
}

unsigned mp1_display_flip_wait(struct mp1_display *display)
{
    if (!display->deferred_flip_ns) return UINT32_MAX;
    uint64_t now=mp1_boot_ns();
    if (now>=display->deferred_flip_ns) return display->submit_worker ? 1 : 0;
    return (unsigned)((display->deferred_flip_ns-now+999999)/1000000);
}

static void flip_done(int fd, unsigned sequence, unsigned sec, unsigned usec, void *data)
{
    (void)fd;
    struct mp1_display *display = data;
    uint64_t now=mp1_boot_ns();
    display->presented_ns=now;
    if(display->monotonic_timestamps){
        struct timespec monotonic;clock_gettime(CLOCK_MONOTONIC,&monotonic);
        uint64_t current=(uint64_t)monotonic.tv_sec*1000000000+monotonic.tv_nsec;
        uint64_t event=(uint64_t)sec*1000000000+(uint64_t)usec*1000;
        if(event<=current&&current-event<1000000000)display->presented_ns=now-(current-event);
    }
    display->last_sequence=sequence;
    struct mp1_frame previous = display->front;
    display->front = display->back;
    display->back = previous;
    display->flip_pending = 0;
    display->flip_started_ns = 0;
    display->deferred_flip_ns = 0;
}

void mp1_display_dispatch(struct mp1_display *display)
{
    drmEventContext events = {
        .version = DRM_EVENT_CONTEXT_VERSION, .page_flip_handler = flip_done
    };
    drmHandleEvent(display->fd, &events);
}

static int open_game_volume(struct mp1_display *display)
{
    int fd = memfd_create("minpocket-volume-panel", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0)
        return -1;

    size_t size = MP_DIRECT_AV_SIZE; /* the volume panel, then the present mailbox */
    if (ftruncate(fd, size) || fcntl(fd, F_ADD_SEALS,
                                     F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL) < 0) {
        close(fd);
        return -1;
    }
    struct mp_direct_volume *panel = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (panel == MAP_FAILED) {
        close(fd);
        return -1;
    }
    panel->y = -MP1_VOLUME_HEIGHT;
    display->game_volume = panel;
    display->game_volume_percent = -1;
    return fd;
}

int mp1_display_open_game(struct mp1_display *display, int *volume_fd)
{
    if (display->game_fd >= 0)
        return -1;
    char path[64];
    snprintf(path, sizeof path, "/proc/self/fd/%d", display->fd);
    display->game_fd = open(path, O_RDWR | O_CLOEXEC);
    if (display->game_fd >= 0)
        *volume_fd = display->game_volume_fd = open_game_volume(display);
    if (display->game_fd >= 0 && display->game_volume)
        present_start(display, display->game_volume);
    return display->game_fd;
}

static void hide_overlays(struct mp1_display *display, uint32_t flags);
static void release_overlay(struct mp1_overlay *overlay);

void mp1_display_drop_game_frame(struct mp1_display *display)
{
    if (!display->game_frame_valid)
        return;
    display->game_frame_valid = 0;
    ++display->game_frame_serial;
}

static int game_focus(struct mp1_display *display, int focused, int keep_frame);
int mp1_display_game_focus(struct mp1_display *display, int focused)
{
    return game_focus(display, focused, 1);
}

static int game_focus(struct mp1_display *display, int focused, int keep_frame)
{
    if (focused == display->game_active)
        return 0;
    if (display->game_fd < 0)
        return -1;
    if (display->present) { /* a staged surface belonged to the other owner's screen */
        struct mp1_present *p = display->present;
        pthread_mutex_lock(&p->mutex);
        if (p->staged && !p->show)
            display->overlay[p->slot].visible = 1; /* still on screen: hide_overlays below takes it down */
        p->staged = 0;
        pthread_mutex_unlock(&p->mutex);
    }
    if (focused) {
        if (display->flip_pending && !mp1_display_wait_refresh(display))
            mp1_display_dispatch(display);
        if (display->flip_pending)
            return -1;
        hide_overlays(display, 0);
        if (drmDropMaster(display->fd))
            return -1;
        display->show_pending = 0;
        if (drmSetMaster(display->game_fd)) {
            drmSetMaster(display->fd);
            return -1;
        }
        display->game_active = 1;
        mp1_display_drop_game_frame(display);
    } else {
        mp1_display_drop_game_frame(display);
        if (keep_frame && display->front.pixels) {
            if (!display->game_frame)
                display->game_frame = malloc((size_t)display->front.pitch * MP1_WIDTH);
            if (display->game_frame && !mp1_display_capture_game(display, display->game_frame)) {
                display->game_frame_valid = 1;
                ++display->game_frame_serial;
            }
        }
        hide_overlays(display, 0);
        if (display->game_volume)
            __atomic_store_n(&display->game_volume->y, -MP1_VOLUME_HEIGHT, __ATOMIC_RELEASE);
        if (drmDropMaster(display->game_fd) || drmSetMaster(display->fd))
            return -1;
        display->game_active = 0;
        display->show_pending = 1;
        return 0;
    }
    return 0;
}

/* Copy the frame the game has on screen (720x960 XRGB8888, linear) into frame (front.pitch * MP1_WIDTH bytes, the
 * launcher's buffer layout), so a system modal can draw over it. Reads through the launcher's own DRM file (root):
 * the game's GEM handles are never touched. */
/* Exports the game's current scanout buffer (the CRTC's framebuffer) as a dmabuf. Accepts only the linear
 * XRGB/ARGB 720x960 layout the launcher understands; *pitch and *offset describe it. The caller closes the fd. */
int mp1_display_game_dma(struct mp1_display *display, unsigned *pitch, unsigned *offset)
{
    if (!display->game_active)
        return -1;
    drmModeCrtc *crtc = drmModeGetCrtc(display->fd, display->crtc);
    drmModeFB2 *fb = crtc && crtc->buffer_id ? drmModeGetFB2(display->fd, crtc->buffer_id) : NULL;
    drmModeFreeCrtc(crtc);
    if (!fb)
        return -1;
    int dma = -1;
    if (fb->handles[0] && fb->width == MP1_HEIGHT && fb->height == MP1_WIDTH &&
        (fb->pixel_format == DRM_FORMAT_XRGB8888 || fb->pixel_format == DRM_FORMAT_ARGB8888) &&
        (!(fb->flags & DRM_MODE_FB_MODIFIERS) || fb->modifier == DRM_FORMAT_MOD_LINEAR) &&
        fb->pitches[0] >= MP1_HEIGHT * sizeof(uint32_t) &&
        !drmPrimeHandleToFD(display->fd, fb->handles[0], DRM_CLOEXEC, &dma)) {
        *pitch = fb->pitches[0];
        *offset = fb->offsets[0];
    }
    /* GetFB2 created handles in the launcher's file; release each distinct one (the dmabuf keeps the buffer). */
    for (unsigned i = 0; i < 4; ++i) {
        int seen = 0;
        for (unsigned j = 0; j < i; ++j)
            seen |= fb->handles[j] == fb->handles[i];
        if (fb->handles[i] && !seen) {
            struct drm_gem_close close_handle = { .handle = fb->handles[i] };
            (void)drmIoctl(display->fd, DRM_IOCTL_GEM_CLOSE, &close_handle);
        }
    }
    drmModeFreeFB2(fb);
    return dma;
}

int mp1_display_capture_game(struct mp1_display *display, uint32_t *frame)
{
    if (!display->game_active || !display->front.pixels || !frame)
        return -1;
    unsigned pitch = 0, offset = 0;
    int dma = mp1_display_game_dma(display, &pitch, &offset), result = -1;
    if (dma < 0)
        return -1;
    size_t length = offset + (size_t)pitch * MP1_WIDTH;
    const uint8_t *source = mmap(NULL, length, PROT_READ, MAP_SHARED, dma, 0);
    if (source != MAP_FAILED) {
        struct dma_buf_sync sync = { .flags = DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ };
        if (!ioctl(dma, DMA_BUF_IOCTL_SYNC, &sync)) {
            size_t row = MP1_HEIGHT * sizeof(uint32_t), stride = display->front.pitch;
            for (unsigned y = 0; y < MP1_WIDTH; ++y)
                memcpy((uint8_t *)frame + y * stride, source + offset + (size_t)y * pitch, row);
            sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
            (void)ioctl(dma, DMA_BUF_IOCTL_SYNC, &sync);
            result = 0;
        }
        munmap((void *)source, length);
    }
    close(dma);
    return result;
}

void mp1_display_close_game(struct mp1_display *display)
{
    if (display->game_fd < 0)
        return;
    game_focus(display, 0, 0);
    mp1_display_drop_game_frame(display);
    /* The game's buffers go away with it: show the launcher now instead of a disabled CRTC. */
    if (display->show_pending) {
        display->show_pending = 0;
        mp1_display_show(display);
    }
    present_stop(display);
    for (unsigned i = 0; i < MP1_OVERLAYS; ++i)
        if (display->overlay[i].fd == display->game_fd)
            release_overlay(&display->overlay[i]);
    close(display->game_fd);
    display->game_fd = -1;
    if (display->game_volume) {
        munmap(display->game_volume, MP_DIRECT_AV_SIZE);
        close(display->game_volume_fd);
        display->game_volume = NULL;
        display->game_volume_fd = -1;
    }
    if (display->game_active && !drmSetMaster(display->fd)) {
        display->game_active = 0;
        (void)mp1_display_show(display);
    }
}

/* Overlay planes (system surfaces). The plane state and the buffers belong to the DRM file that is master: the
 * launcher's own file while Home or an app is shown, the game's file while a game owns the display. */
static int overlay_plane_properties(int fd, const drmModePlane *plane, unsigned crtc_index, uint32_t format,
                                    uint32_t properties[MP1_PLANE_PROPS])
{
    if (!(plane->possible_crtcs & (1u << crtc_index)) || plane->crtc_id)
        return 0;
    unsigned i = 0;
    while (i < plane->count_formats && plane->formats[i] != format)
        ++i;
    if (i == plane->count_formats)
        return 0;
    drmModeObjectProperties *props = drmModeObjectGetProperties(fd, plane->plane_id, DRM_MODE_OBJECT_PLANE);
    const char *names[] = {"FB_ID", "CRTC_ID", "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H",
                           "SRC_X", "SRC_Y", "SRC_W", "SRC_H", "alpha"};
    memset(properties, 0, MP1_PLANE_PROPS * sizeof *properties);
    int overlay = 0, linear = 1;
    for (i = 0; props && i < props->count_props; ++i) {
        drmModePropertyRes *prop = drmModeGetProperty(fd, props->props[i]);
        if (prop) {
            if (!strcmp(prop->name, "type"))
                overlay = props->prop_values[i] == DRM_PLANE_TYPE_OVERLAY;
            /* The plane must take this format as a linear buffer: the RK3566 Cluster window lists it for AFBC only. */
            if (!strcmp(prop->name, "IN_FORMATS")) {
                drmModePropertyBlobRes *blob = drmModeGetPropertyBlob(fd, (uint32_t)props->prop_values[i]);
                if (blob) {
                    drmModeFormatModifierIterator iterator = { 0 };
                    linear = 0;
                    while (!linear && drmModeFormatModifierBlobIterNext(blob, &iterator))
                        linear = iterator.fmt == format && iterator.mod == DRM_FORMAT_MOD_LINEAR;
                    drmModeFreePropertyBlob(blob);
                }
            }
            for (unsigned j = 0; j < MP1_PLANE_PROPS; ++j)
                if (!strcmp(prop->name, names[j]))
                    properties[j] = prop->prop_id;
        }
        drmModeFreeProperty(prop);
    }
    drmModeFreeObjectProperties(props);
    return overlay && linear;
}

static int set_overlay_plane(const struct mp1_overlay *overlay, uint32_t plane, const uint64_t values[MP1_PLANE_PROPS],
                             uint32_t flags)
{
    if (overlay->legacy)
        return drmModeSetPlane(overlay->fd, plane, values[1], values[0], 0, values[2], values[3], values[4],
                               values[5], values[6], values[7], values[8], values[9]);
    drmModeAtomicReq *request = drmModeAtomicAlloc();
    if (!request)
        return -1;
    int result = 0;
    for (unsigned i = 0; i < MP1_PLANE_PROPS && !result; ++i) /* alpha is optional */
        if (!overlay->props[i] ? i != MP1_PLANE_ALPHA : drmModeAtomicAddProperty(request, plane, overlay->props[i], values[i]) < 0)
            result = -1;
    if (!result)
        result = drmModeAtomicCommit(overlay->fd, request, flags, NULL);
    drmModeAtomicFree(request);
    return result;
}

static int hide_overlay(struct mp1_overlay *overlay, uint32_t flags)
{
    if (overlay->visible && !set_overlay_plane(overlay, overlay->plane, (const uint64_t[MP1_PLANE_PROPS]){0}, flags))
        overlay->visible = 0;
    return overlay->visible ? -1 : 0;
}

static void hide_overlays(struct mp1_display *display, uint32_t flags)
{
    for (unsigned i = 0; i < MP1_OVERLAYS; ++i)
        hide_overlay(&display->overlay[i], flags);
}

/* Frees the slot's buffers in its file (the file closing frees them too) and forgets the plane. */
static void release_overlay(struct mp1_overlay *overlay)
{
    for (unsigned i = 0; i < 2; ++i) {
        struct mp1_frame *frame = &overlay->frame[i];
        if (frame->pixels)
            munmap(frame->pixels, frame->size);
        if (frame->fb)
            drmModeRmFB(overlay->fd, frame->fb);
        if (frame->handle) {
            struct drm_mode_destroy_dumb handle = { .handle = frame->handle };
            (void)ioctl(overlay->fd, DRM_IOCTL_MODE_DESTROY_DUMB, &handle);
        }
    }
    *overlay = (struct mp1_overlay){ .fd = -1 };
}

static int create_overlay_frame(int fd, struct mp1_frame *frame, unsigned width, unsigned height, unsigned format)
{
    if (format == MP1_OVERLAY_OPAQUE)
        return create_frame(fd, frame, width, height, NULL);
    struct drm_mode_create_dumb buffer = { .width = width, .height = height, .bpp = 32 };
    if (ioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &buffer))
        return -1;
    uint32_t handles[4] = { buffer.handle }, pitches[4] = { buffer.pitch }, offsets[4] = { 0 }, fb = 0;
    struct drm_mode_map_dumb map = { .handle = buffer.handle };
    void *pixels = MAP_FAILED;
    if (buffer.pitch >= width * sizeof(uint32_t) &&
        !drmModeAddFB2(fd, width, height, DRM_FORMAT_ARGB8888, handles, pitches, offsets, &fb, 0) &&
        !ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &map))
        pixels = mmap(NULL, buffer.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, map.offset);
    if (pixels == MAP_FAILED) {
        if (fb)
            drmModeRmFB(fd, fb);
        struct drm_mode_destroy_dumb handle = { .handle = buffer.handle };
        (void)ioctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &handle);
        return -1;
    }
    *frame = (struct mp1_frame){ .fb = fb, .pitch = buffer.pitch, .handle = buffer.handle,
                                 .size = buffer.size, .pixels = pixels };
    return 0;
}

int mp1_display_overlay_visible(const struct mp1_display *display, unsigned slot)
{
    return slot < MP1_OVERLAYS && display->overlay[slot].visible;
}

/* While the game presents through the mailbox, a hide is staged for its next frame. Mutex held. */
static int present_overlay_hide(struct mp1_display *display, unsigned slot)
{
    struct mp1_present *p = display->present;
    struct mp1_overlay *overlay = &display->overlay[slot];
    if (p->staged && p->slot == slot && p->show && !overlay->visible)
        p->staged = 0; /* never shown */
    if (!overlay->visible)
        return 0;
    if (!overlay->plane)
        return overlay->visible = 0, 0;
    p->staged = 1, p->show = 0, p->slot = slot, p->plane = overlay->plane, p->staged_failures = 0;
    memcpy(p->props, overlay->props, sizeof p->props);
    memset(p->values, 0, sizeof p->values);
    overlay->visible = 0;
    return 0;
}

static int overlay_hide(struct mp1_display *display, unsigned slot) /* present mutex held, if any */
{
    struct mp1_present *p = display->present;
    if (p && present_active(display))
        return present_overlay_hide(display, slot);
    if (p && p->staged && p->slot == slot)
        p->staged = 0;
    return hide_overlay(&display->overlay[slot], DRM_MODE_ATOMIC_NONBLOCK);
}

int mp1_display_overlay_hide(struct mp1_display *display, unsigned slot)
{
    if (slot >= MP1_OVERLAYS)
        return -1;
    struct mp1_present *p = display->present;
    if (p)
        pthread_mutex_lock(&p->mutex);
    int result = overlay_hide(display, slot);
    if (p)
        pthread_mutex_unlock(&p->mutex);
    return result;
}

static int overlay_show(struct mp1_display *display, unsigned slot, int x, int y, unsigned width, unsigned height,
                        unsigned format, void (*paint)(const struct mp_font_surface *, void *), void *context);
int mp1_display_overlay_show(struct mp1_display *display, unsigned slot, int x, int y, unsigned width,
                             unsigned height, unsigned format, void (*paint)(const struct mp_font_surface *, void *),
                             void *context)
{
    struct mp1_present *p = display->present;
    if (!p)
        return overlay_show(display, slot, x, y, width, height, format, paint, context);
    pthread_mutex_lock(&p->mutex);
    int result = overlay_show(display, slot, x, y, width, height, format, paint, context);
    pthread_mutex_unlock(&p->mutex);
    return result;
}

/* Stages a painted or moved surface for the game's next frame; picks a free plane without committing. Mutex held. */
static int present_overlay_stage(struct mp1_display *display, unsigned slot, unsigned buffer, const uint64_t values[MP1_PLANE_PROPS],
                                 uint32_t format_code, unsigned width, unsigned height)
{
    struct mp1_present *p = display->present;
    struct mp1_overlay *overlay = &display->overlay[slot];
    for (unsigned i = 0; overlay->plane && i < MP1_OVERLAYS; ++i)
        if (i != slot && display->overlay[i].visible && display->overlay[i].plane == overlay->plane)
            overlay->plane = 0;
    if (!overlay->plane) {
        drmModePlaneRes *planes = drmModeGetPlaneResources(overlay->fd);
        for (unsigned i = 0; planes && i < planes->count_planes && !overlay->plane; ++i) {
            uint32_t id = planes->planes[i];
            int used = 0;
            for (unsigned j = 0; j < MP1_OVERLAYS; ++j)
                used |= j != slot && display->overlay[j].visible && display->overlay[j].plane == id;
            drmModePlane *plane = used ? NULL : drmModeGetPlane(overlay->fd, id);
            if (plane && overlay_plane_properties(overlay->fd, plane, display->crtc_index, format_code,
                                                  overlay->props))
                overlay->plane = id;
            drmModeFreePlane(plane);
        }
        drmModeFreePlaneResources(planes);
        if (!overlay->plane)
            return -1;
        for (unsigned j = 0; j < MP1_OVERLAYS; ++j)
            if (j != slot && display->overlay[j].plane == overlay->plane)
                display->overlay[j].plane = 0;
    }
    p->staged = 1, p->show = 1, p->slot = slot, p->buffer = buffer, p->plane = overlay->plane, p->staged_failures = 0;
    memcpy(p->props, overlay->props, sizeof p->props);
    memcpy(p->values, values, sizeof p->values);
    overlay->visible = 1;
    overlay->painted = 1;
    overlay->retries = 0;
    overlay->shown_width = width, overlay->shown_height = height;
    return 0;
}

static int overlay_show(struct mp1_display *display, unsigned slot, int x, int y, unsigned width, unsigned height,
                        unsigned format, void (*paint)(const struct mp_font_surface *, void *), void *context)
{
    if (slot >= MP1_OVERLAYS || !width || !height || width > MP1_WIDTH || height > MP1_HEIGHT || format > 1)
        return -1;
    struct mp1_overlay *overlay = &display->overlay[slot];
    int fd = display->game_active ? display->game_fd : display->fd;
    if (fd < 0)
        return -1;
    /* Visible part, landscape. */
    int x0 = x < 0 ? -x : 0, y0 = y < 0 ? -y : 0;
    int x1 = x + (int)width > MP1_WIDTH ? MP1_WIDTH - x : (int)width;
    int y1 = y + (int)height > MP1_HEIGHT ? MP1_HEIGHT - y : (int)height;
    if (x1 <= x0 || y1 <= y0)
        return overlay_hide(display, slot);
    if (overlay->fd != fd) {
        if (overlay->fd >= 0 && overlay->fd != display->fd && overlay->fd != display->game_fd)
            *overlay = (struct mp1_overlay){ .fd = -1 }; /* its file is gone, and the buffers with it */
        else if (overlay->fd >= 0) {
            hide_overlay(overlay, 0);
            release_overlay(overlay);
        }
        overlay->fd = fd;
        overlay->legacy = drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1) != 0;
    }
    /* The buffers have room to spare (64 px steps, never shrinking while the format stays): a surface that changes
     * size, such as the Hud sliding in, is drawn into the same buffers and shown through a smaller crop. Only a
     * surface that outgrows them hides the plane (a blocking commit) and reallocates; doing that on every size
     * change cost a game frame per update and flickered over games (T124 M7). */
    unsigned room_w = (width + 63u) & ~63u, room_h = (height + 63u) & ~63u;
    room_w = room_w > MP1_WIDTH ? MP1_WIDTH : room_w;
    room_h = room_h > MP1_HEIGHT ? MP1_HEIGHT : room_h;
    if (overlay->width < width || overlay->height < height || overlay->format != format) {
        if (hide_overlay(overlay, 0))
            return -1;
        if (display->present && display->present->staged && display->present->slot == slot)
            display->present->staged = 0; /* its buffers go away */
        struct mp1_overlay kept = *overlay;
        release_overlay(overlay);
        overlay->fd = kept.fd;
        overlay->legacy = kept.legacy;
        if (kept.format == format) { /* the plane was chosen for this format; keep it and the larger side */
            overlay->plane = kept.plane;
            memcpy(overlay->props, kept.props, sizeof kept.props);
            room_w = kept.width > room_w ? kept.width : room_w;
            room_h = kept.height > room_h ? kept.height : room_h;
        }
        overlay->width = room_w, overlay->height = room_h, overlay->format = format;
    }
    if (!paint && (!overlay->painted || overlay->shown_width != width || overlay->shown_height != height))
        return -1;
    /* A nonblocking plane update on the launcher's CRTC would collide with its pending flip. */
    if (!display->game_active && display->flip_pending)
        return -1;
    struct mp1_present *present = present_active(display) ? display->present : NULL;
    unsigned back = paint ? overlay->front ^ 1 : overlay->front;
    if (present) {
        if (present->staged && present->slot == slot && present->show)
            back = present->buffer; /* not on screen yet: draw into it again */
        else if (paint && mp1_boot_ns() - present->taken_ns < 20000000ull)
            return -1; /* the other buffer may still be scanned out until the last commit's refresh */
    } else if (display->present && display->present->staged && display->present->slot == slot)
        display->present->staged = 0; /* committed directly from here on */
    struct mp1_frame *frame = &overlay->frame[back];
    /* The buffer is portrait: landscape column x is buffer row width - 1 - x, landscape row y is buffer column y. */
    if (!frame->fb && create_overlay_frame(fd, frame, overlay->height, overlay->width, format))
        return -1;
    if (paint) {
        memset(frame->pixels, 0, (size_t)frame->pitch * width);
        struct mp_font_surface surface = {
            .pixels = (uint32_t *)((char *)frame->pixels + (size_t)(width - 1) * frame->pitch),
            .width = width, .height = height,
            .x_stride = -(ptrdiff_t)(frame->pitch / sizeof(uint32_t)), .y_stride = 1
        };
        paint(&surface, context);
    }
    unsigned visible_w = (unsigned)(y1 - y0), visible_h = (unsigned)(x1 - x0);
    const uint64_t values[] = {
        frame->fb, display->crtc, (unsigned)(y + y0), (unsigned)(MP1_WIDTH - x - x1), visible_w, visible_h,
        (uint64_t)y0 << 16, (uint64_t)(width - (unsigned)x1) << 16, (uint64_t)visible_w << 16,
        (uint64_t)visible_h << 16, MP1_ALPHA_OPAQUE
    };
    uint32_t format_code = format == MP1_OVERLAY_ALPHA ? DRM_FORMAT_ARGB8888 : DRM_FORMAT_XRGB8888;
    if (present) /* staged for the game's next frame */
        return present_overlay_stage(display, slot, back, values, format_code, width, height);
    int result = -1, tried = 0;
    /* A hidden slot keeps its plane only until a visible slot needs it: the MP1 has one overlay plane that takes
     * linear buffers (the other overlay window accepts AFBC only). */
    for (unsigned i = 0; overlay->plane && i < MP1_OVERLAYS; ++i)
        if (i != slot && display->overlay[i].visible && display->overlay[i].plane == overlay->plane)
            overlay->plane = 0;
    if (overlay->plane) {
        tried = 1;
        result = set_overlay_plane(overlay, overlay->plane, values, DRM_MODE_ATOMIC_NONBLOCK);
    } else {
        uint32_t taken[MP1_OVERLAYS];
        for (unsigned i = 0; i < MP1_OVERLAYS; ++i)
            taken[i] = i == slot || !display->overlay[i].visible ? 0 : display->overlay[i].plane;
        drmModePlaneRes *planes = drmModeGetPlaneResources(fd);
        for (unsigned i = 0; planes && i < planes->count_planes; ++i) {
            uint32_t id = planes->planes[i];
            int used = 0;
            for (unsigned j = 0; j < MP1_OVERLAYS; ++j)
                used |= taken[j] == id;
            drmModePlane *plane = used ? NULL : drmModeGetPlane(fd, id);
            int suitable = plane && overlay_plane_properties(fd, plane, display->crtc_index, format_code,
                                                             overlay->props);
            drmModeFreePlane(plane);
            if (!suitable)
                continue;
            tried = 1;
            result = set_overlay_plane(overlay, id, values, DRM_MODE_ATOMIC_NONBLOCK);
            if (!result) {
                overlay->plane = id;
                for (unsigned j = 0; j < MP1_OVERLAYS; ++j)
                    if (j != slot && display->overlay[j].plane == id)
                        display->overlay[j].plane = 0; /* hidden there; it chooses again when shown */
                break;
            }
        }
        drmModeFreePlaneResources(planes);
    }
    if (!result) {
        overlay->front = back;
        overlay->visible = 1;
        overlay->painted = 1;
        overlay->retries = 0;
        overlay->shown_width = width, overlay->shown_height = height;
    } else if (tried && !overlay->legacy && ++overlay->retries >= 8) { /* not when every plane was taken */
        /* Some Rockchip plane assignments only accept the legacy update ioctl
         * while RetroArch presents through the legacy page-flip interface. */
        overlay->legacy = 1;
    }
    return result;
}

struct volume_paint {
    void (*paint)(const struct mp_font_surface *, int, int, int);
    int volume;
};

static void paint_volume(const struct mp_font_surface *surface, void *context)
{
    const struct volume_paint *volume = context;
    volume->paint(surface, 0, 0, volume->volume);
}

/* The volume indicator: drawn by RetroArch through the shared panel when it consumes it, otherwise on the
 * MP1_OVERLAY_VOLUME plane over Home, an app or a game. */
int mp1_display_volume(struct mp1_display *display, int y, int volume,
                      void (*paint)(const struct mp_font_surface *, int, int, int))
{
    struct mp_direct_volume *panel = display->game_volume;
    if (display->game_active && panel &&
        __atomic_load_n(&panel->consumer_version, __ATOMIC_ACQUIRE) == MP_VOLUME_PANEL_VERSION) {
        int hidden = mp1_display_overlay_hide(display, MP1_OVERLAY_VOLUME);
        if (y > -MP1_VOLUME_HEIGHT && volume != display->game_volume_percent) {
            uint32_t picture = __atomic_load_n(&panel->picture, __ATOMIC_RELAXED) + 1;
            if (!picture)
                picture = 2;
            uint32_t *pixels = panel->rgba[picture & 1];
            const struct mp_font_surface surface = {
                pixels, MP1_VOLUME_WIDTH, MP1_VOLUME_HEIGHT, 1, MP1_VOLUME_WIDTH
            };
            paint(&surface, 0, 0, volume);
            for (unsigned i = 0; i < MP1_VOLUME_WIDTH * MP1_VOLUME_HEIGHT; ++i) {
                uint32_t color = pixels[i];
                pixels[i] = 0xff000000u | ((color & 0xffu) << 16) |
                            (color & 0xff00u) | ((color >> 16) & 0xffu);
            }
            __atomic_store_n(&panel->picture, picture, __ATOMIC_RELEASE);
            display->game_volume_percent = volume;
        }
        __atomic_store_n(&panel->y, y, __ATOMIC_RELEASE);
        return hidden;
    }
    if (y <= -MP1_VOLUME_HEIGHT)
        return mp1_display_overlay_hide(display, MP1_OVERLAY_VOLUME);
    struct volume_paint context = { paint, volume };
    const struct mp1_overlay *overlay = &display->overlay[MP1_OVERLAY_VOLUME];
    int fd = display->game_active ? display->game_fd : display->fd;
    int repaint = volume + 1 != display->overlay_volume || overlay->fd != fd || !overlay->painted;
    int result = mp1_display_overlay_show(display, MP1_OVERLAY_VOLUME, MP1_VOLUME_X, y, MP1_VOLUME_WIDTH,
                                          MP1_VOLUME_HEIGHT, MP1_OVERLAY_OPAQUE, repaint ? paint_volume : NULL,
                                          &context);
    if (!result)
        display->overlay_volume = volume + 1;
    return result;
}

/* Hardware fade (T124). The picture lives on MP1_OVERLAY_FADE: one opaque full-screen buffer in the launcher's file,
 * on the one overlay plane that takes linear buffers, so it needs every other slot hidden. */
uint32_t *mp1_display_fade_buffer(struct mp1_display *display, unsigned *pitch)
{
    struct mp1_overlay *overlay = &display->overlay[MP1_OVERLAY_FADE];
    if (display->game_active || display->fd < 0 || display->flip_pending ||
        (display->present && present_active(display)))
        return NULL;
    for (unsigned i = 0; i < MP1_OVERLAYS; ++i)
        if (display->overlay[i].visible)
            return NULL;
    if (overlay->fd >= 0 && overlay->fd != display->fd) {
        if (overlay->fd == display->game_fd)
            release_overlay(overlay);
        else
            *overlay = (struct mp1_overlay){ .fd = -1 }; /* its file is gone, and the buffers with it */
    }
    overlay->fd = display->fd;
    if (drmSetClientCap(display->fd, DRM_CLIENT_CAP_ATOMIC, 1))
        return NULL;
    overlay->legacy = 0;
    /* A free plane that shows XRGB8888 linear on this CRTC and has an alpha property. */
    overlay->plane = 0;
    drmModePlaneRes *planes = drmModeGetPlaneResources(display->fd);
    for (unsigned i = 0; planes && i < planes->count_planes && !overlay->plane; ++i) {
        drmModePlane *plane = drmModeGetPlane(display->fd, planes->planes[i]);
        if (plane && overlay_plane_properties(display->fd, plane, display->crtc_index, DRM_FORMAT_XRGB8888,
                                              overlay->props) && overlay->props[MP1_PLANE_ALPHA])
            overlay->plane = planes->planes[i];
        drmModeFreePlane(plane);
    }
    drmModeFreePlaneResources(planes);
    struct mp1_frame *frame = &overlay->frame[0];
    if (!overlay->plane || (!frame->fb && create_frame(display->fd, frame, MP1_HEIGHT, MP1_WIDTH, NULL)))
        return NULL;
    *pitch = frame->pitch;
    return frame->pixels;
}

int mp1_display_fade_show(struct mp1_display *display)
{
    struct mp1_overlay *overlay = &display->overlay[MP1_OVERLAY_FADE];
    struct mp1_frame *frame = &overlay->frame[0];
    if (!overlay->plane || !frame->fb || overlay->fd != display->fd || display->game_active || display->flip_pending)
        return -1;
    const uint64_t values[MP1_PLANE_PROPS] = {
        frame->fb, display->crtc, 0, 0, MP1_HEIGHT, MP1_WIDTH,
        0, 0, (uint64_t)MP1_HEIGHT << 16, (uint64_t)MP1_WIDTH << 16, MP1_ALPHA_OPAQUE
    };
    /* Blocking: the picture is on screen before the caller presents the frame that goes below it. */
    if (set_overlay_plane(overlay, overlay->plane, values, 0))
        return -1;
    overlay->front = 0, overlay->visible = 1, overlay->painted = 1, overlay->retries = 0;
    overlay->width = MP1_WIDTH, overlay->height = MP1_HEIGHT, overlay->format = MP1_OVERLAY_OPAQUE;
    overlay->shown_width = MP1_WIDTH, overlay->shown_height = MP1_HEIGHT;
    return 0;
}

int mp1_display_fade_alpha(struct mp1_display *display, unsigned alpha)
{
    struct mp1_overlay *overlay = &display->overlay[MP1_OVERLAY_FADE];
    if (!overlay->visible || overlay->fd != display->fd || display->game_active)
        return -1;
    if (display->flip_pending) /* a nonblocking commit on the same CRTC would be refused */
        return -1;
    drmModeAtomicReq *request = drmModeAtomicAlloc();
    if (!request)
        return -1;
    int result = drmModeAtomicAddProperty(request, overlay->plane, overlay->props[MP1_PLANE_ALPHA],
                                          alpha > MP1_ALPHA_OPAQUE ? MP1_ALPHA_OPAQUE : alpha) < 0 ? -1 :
                 drmModeAtomicCommit(display->fd, request, DRM_MODE_ATOMIC_NONBLOCK, NULL);
    drmModeAtomicFree(request);
    return result ? -1 : 0;
}

void mp1_display_fade_end(struct mp1_display *display)
{
    struct mp1_overlay *overlay = &display->overlay[MP1_OVERLAY_FADE];
    if (overlay->fd < 0)
        return;
    if (overlay->fd == display->fd && !display->game_active)
        hide_overlay(overlay, 0);
    overlay->visible = 0; /* when the game owns the display, focusing it already took the plane down */
    if (overlay->fd == display->fd || overlay->fd == display->game_fd)
        release_overlay(overlay);
    else
        *overlay = (struct mp1_overlay){ .fd = -1 };
}

int mp1_display_fade_active(const struct mp1_display *display)
{
    return display->overlay[MP1_OVERLAY_FADE].visible;
}
