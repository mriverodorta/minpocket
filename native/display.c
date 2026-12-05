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

    size_t size = sizeof(struct mp_direct_volume);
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
    return display->game_fd;
}

static int atomic_volume_plane(int fd, uint32_t plane, const uint32_t properties[10],
                               const uint64_t values[10], uint32_t flags)
{
    drmModeAtomicReq *request = drmModeAtomicAlloc();
    if (!request)
        return -1;
    int result = 0;
    for (unsigned i = 0; i < 10 && !result; ++i)
        if (!properties[i] || drmModeAtomicAddProperty(request, plane, properties[i], values[i]) < 0)
            result = -1;
    if (!result)
        result = drmModeAtomicCommit(fd, request, flags, NULL);
    drmModeAtomicFree(request);
    return result;
}

static int set_volume_plane(struct mp1_display *display, uint32_t plane,
                            const uint64_t values[10], uint32_t flags)
{
    if (!display->game_overlay_legacy)
        return atomic_volume_plane(display->game_fd, plane, display->game_overlay_props, values, flags);
    return drmModeSetPlane(display->game_fd, plane, values[1], values[0], 0,
                           values[2], values[3], values[4], values[5],
                           values[6], values[7], values[8], values[9]);
}

static void hide_game_overlay(struct mp1_display *display, uint32_t flags)
{
    if (display->game_overlay_visible &&
        !set_volume_plane(display, display->game_overlay_plane, (const uint64_t[10]){0}, flags))
        display->game_overlay_visible = 0;
}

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
    if (focused) {
        if (display->flip_pending && !mp1_display_wait_refresh(display))
            mp1_display_dispatch(display);
        if (display->flip_pending || drmDropMaster(display->fd))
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
        hide_game_overlay(display, 0);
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
    for (unsigned i = 0; i < 2; ++i)
        if (display->game_overlay[i].pixels)
            munmap(display->game_overlay[i].pixels, display->game_overlay[i].size);
    close(display->game_fd);
    display->game_fd = -1;
    if (display->game_volume) {
        munmap(display->game_volume, sizeof *display->game_volume);
        close(display->game_volume_fd);
        display->game_volume = NULL;
        display->game_volume_fd = -1;
    }
    memset(display->game_overlay, 0, sizeof display->game_overlay);
    display->game_overlay_visible = 0;
    display->game_overlay_plane = 0;
    display->game_overlay_front = 0;
    display->game_overlay_retries = 0;
    display->game_overlay_legacy = 0;
    if (display->game_active && !drmSetMaster(display->fd)) {
        display->game_active = 0;
        (void)mp1_display_show(display);
    }
}

static int volume_plane_properties(int fd, const drmModePlane *plane, unsigned crtc_index,
                                   uint32_t properties[10])
{
    if (!(plane->possible_crtcs & (1u << crtc_index)) || plane->crtc_id)
        return 0;
    unsigned i = 0;
    while (i < plane->count_formats && plane->formats[i] != DRM_FORMAT_XRGB8888)
        ++i;
    if (i == plane->count_formats)
        return 0;
    drmModeObjectProperties *props = drmModeObjectGetProperties(fd, plane->plane_id, DRM_MODE_OBJECT_PLANE);
    const char *names[] = {"FB_ID", "CRTC_ID", "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H",
                           "SRC_X", "SRC_Y", "SRC_W", "SRC_H"};
    memset(properties, 0, 10 * sizeof *properties);
    int overlay = 0;
    for (i = 0; props && i < props->count_props; ++i) {
        drmModePropertyRes *prop = drmModeGetProperty(fd, props->props[i]);
        if (prop) {
            if (!strcmp(prop->name, "type"))
                overlay = props->prop_values[i] == DRM_PLANE_TYPE_OVERLAY;
            for (unsigned j = 0; j < 10; ++j)
                if (!strcmp(prop->name, names[j]))
                    properties[j] = prop->prop_id;
        }
        drmModeFreeProperty(prop);
    }
    drmModeFreeObjectProperties(props);
    return overlay;
}

int mp1_display_volume(struct mp1_display *display, int y, int volume,
                      void (*paint)(const struct mp_font_surface *, int, int, int))
{
    if (!display->game_active)
        return -1;
    struct mp_direct_volume *panel = display->game_volume;
    if (panel && __atomic_load_n(&panel->consumer_version, __ATOMIC_ACQUIRE) == MP_VOLUME_PANEL_VERSION) {
        hide_game_overlay(display, DRM_MODE_ATOMIC_NONBLOCK);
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
        return display->game_overlay_visible ? -1 : 0;
    }
    if (y <= -MP1_VOLUME_HEIGHT) {
        hide_game_overlay(display, DRM_MODE_ATOMIC_NONBLOCK);
        return display->game_overlay_visible ? -1 : 0;
    }
    int fd = display->game_fd;
    unsigned back = display->game_overlay_front ^ 1;
    struct mp1_frame *frame = &display->game_overlay[back];
    if (!frame->fb && create_frame(fd, frame, MP1_VOLUME_HEIGHT, MP1_VOLUME_WIDTH, NULL))
        return -1;
    struct mp_font_surface surface = {
        .pixels = (uint32_t *)((char *)frame->pixels + (MP1_VOLUME_WIDTH - 1) * frame->pitch),
        .width = MP1_VOLUME_WIDTH, .height = MP1_VOLUME_HEIGHT,
        .x_stride = -(ptrdiff_t)(frame->pitch / sizeof(uint32_t)), .y_stride = 1
    };
    paint(&surface, 0, 0, volume);
    int crop = y < 0 ? -y : 0;
    unsigned visible = MP1_VOLUME_HEIGHT - crop;
    const uint64_t values[] = {
        frame->fb, display->crtc, (unsigned)(y + crop), MP1_WIDTH - MP1_VOLUME_X - MP1_VOLUME_WIDTH,
        visible, MP1_VOLUME_WIDTH, (unsigned)crop << 16, 0, visible << 16, MP1_VOLUME_WIDTH << 16
    };
    int result = -1;
    if (display->game_overlay_plane) {
        result = set_volume_plane(display, display->game_overlay_plane, values, DRM_MODE_ATOMIC_NONBLOCK);
    } else {
        if (!display->game_overlay_legacy && drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1))
            display->game_overlay_legacy = 1;
        drmModePlaneRes *planes = drmModeGetPlaneResources(fd);
        for (unsigned i = 0; planes && i < planes->count_planes; ++i) {
            uint32_t id = planes->planes[i];
            drmModePlane *plane = drmModeGetPlane(fd, id);
            int suitable = plane && volume_plane_properties(fd, plane, display->crtc_index,
                                                            display->game_overlay_props);
            drmModeFreePlane(plane);
            if (!suitable)
                continue;
            result = set_volume_plane(display, id, values, DRM_MODE_ATOMIC_NONBLOCK);
            if (!result) {
                display->game_overlay_plane = id;
                break;
            }
        }
        drmModeFreePlaneResources(planes);
    }
    if (!result) {
        display->game_overlay_front = back;
        display->game_overlay_visible = 1;
        display->game_overlay_retries = 0;
    } else if (!display->game_overlay_legacy && ++display->game_overlay_retries >= 8) {
        /* Some Rockchip plane assignments only accept the legacy update ioctl
         * while RetroArch presents through the legacy page-flip interface. */
        display->game_overlay_legacy = 1;
    }
    return result;
}
