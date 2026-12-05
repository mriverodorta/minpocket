/* SPDX-License-Identifier: GPL-2.0-only */
/* Private protocol between the media SDK (media.c, dmabuf video mode) and the GStreamer runtime's
 * libexec/minpocket-video-frames helper (video-frames.c, built with the runtime). Not an application API.
 *
 * The helper plays one file with playbin. Video frames stay in the hardware decoder's dmabufs (NV12, no RGA, no CPU
 * copy): each frame is one SOCK_SEQPACKET message on descriptor MP_VIDEO_FRAMES_FD carrying this record and the
 * frame's dmabuf (SCM_RIGHTS). Audio goes to descriptor MP_VIDEO_FRAMES_AUDIO_FD as 48 kHz stereo S16, like the
 * gst-launch player. The helper keeps the last MP_VIDEO_FRAMES_HELD frames referenced, so a frame the SDK shows is
 * not decoded into again before MP_VIDEO_FRAMES_HELD - 1 newer frames were sent.
 *
 * Exit status: 0 at the end of the file, MP_VIDEO_FRAMES_NO_DMABUF when the decoder output is not an importable
 * dmabuf (the SDK then plays the file through the RGA path), anything else for errors. */
#ifndef MP_VIDEO_FRAMES_H
#define MP_VIDEO_FRAMES_H
#include <stdint.h>
#define MP_VIDEO_FRAMES_MAGIC 0x4d505646u /* "MPVF" */
#define MP_VIDEO_FRAMES_VERSION 1u
enum {
    MP_VIDEO_FRAMES_FD = 4,
    MP_VIDEO_FRAMES_AUDIO_FD = 5,
    MP_VIDEO_FRAMES_HELD = 4,
    MP_VIDEO_FRAMES_NO_DMABUF = 3,
    MP_VIDEO_FRAMES_MAX_WIDTH = 1920,
    MP_VIDEO_FRAMES_MAX_HEIGHT = 1440
};
/* fourcc: DRM_FORMAT_NV12 ('N','V','1','2'). Plane 1 (interleaved CbCr) is in the same dmabuf. */
struct mp_video_frames_message {
    uint32_t magic, version, size; /* size == sizeof(struct mp_video_frames_message) */
    uint32_t width, height, fourcc;
    uint32_t offset[2], pitch[2];
    uint32_t matrix;    /* 0 = BT.601, 1 = BT.709 */
    uint32_t full_range; /* 0 = narrow (16-235), 1 = full */
    uint32_t sequence;  /* 1, 2, 3, ... per run */
    uint32_t reserved;
    uint64_t dmabuf_bytes;
};
#endif
