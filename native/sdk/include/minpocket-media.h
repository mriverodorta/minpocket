/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_MEDIA_H
#define MINPOCKET_MEDIA_H
/* Still-image encoding (SDK 1.8, MINPOCKET_1_6; dmabuf sources SDK 1.11, MINPOCKET_1_9) and video playback (SDK 1.9,
 * MINPOCKET_1_7) through the GStreamer store runtime.
 *
 * The SDK owns the pipelines: callers pass pixels and get a JPEG file. Each job runs in a child process, tries the
 * hardware path first (RGA scale/rotate + VEPU JPEG encoder) and falls back to the CPU encoder in the same job, so a
 * caller without access to the media devices still gets its file. The calling process never loads GStreamer.
 *
 * Applications declare the runtime ("requires": {"gstreamer": 1}); the application runner then sets
 * MP_GSTREAMER_ROOT and the GStreamer plugin variables. The OS (root) resolves the installed runtime from the store
 * registry instead. Nothing here opens /dev/videoN by number. */
#include <stdint.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* XRGB8888 pixels (0x00RRGGBB), stride in pixels. rotation turns the source clockwise by 0, 90, 180 or 270 degrees
 * before scaling, so a portrait scanout buffer can be written as a landscape image. */
typedef struct mp_media_image {
    const uint32_t *pixels;
    unsigned width, height, stride, rotation;
} mp_media_image;

/* Output size after rotation (0 keeps the rotated source size; both are rounded down to even numbers) and quality
 * 1-100 (0 = 90). */
typedef struct mp_media_jpeg {
    unsigned width, height, quality;
} mp_media_jpeg;

enum mp_media_result {
    MP_MEDIA_FAILED = -1,
    MP_MEDIA_RUNNING = 0,
    MP_MEDIA_HARDWARE = 1, /* written by the hardware encoder */
    MP_MEDIA_SOFTWARE = 2  /* written by the CPU fallback */
};

typedef struct mp_media_job {
    pid_t pid;
    int result;
} mp_media_job;

/* Starts a job that writes path (written as path.part, renamed when complete; existing files are replaced). Returns
 * 0 and fills job, or -1 with errno set: EINVAL for bad arguments, ENOENT when no GStreamer runtime is available.
 * The pixels are copied before the call returns. */
int mp_media_jpeg_start(const mp_media_image *image, const mp_media_jpeg *options, const char *path,
                        mp_media_job *job);
/* Collects a job: returns MP_MEDIA_RUNNING while it runs (block = 0), else its final result. */
int mp_media_job_wait(mp_media_job *job, int block);
/* For hosts that reap every child themselves (waitpid(-1, ...)): returns 1 and records the result when pid belongs
 * to job, else 0. */
int mp_media_job_reaped(mp_media_job *job, pid_t pid, int status);
/* Blocking convenience: start + wait. Returns the final result. */
int mp_media_write_jpeg(const mp_media_image *image, const mp_media_jpeg *options, const char *path);

/* SDK 1.11 (MINPOCKET_1_9): an XRGB8888 image that is already in a dmabuf, such as a scanout buffer exported with
 * drmPrimeHandleToFD(). The RGA reads the buffer itself (no CPU copy of the pixels), turns it by rotation degrees
 * clockwise, scales it and converts it to NV12 before the call returns, so the caller may draw into the buffer again
 * right away. The job then only encodes. fd is borrowed (not closed or kept); the image starts at offset 0 and pitch
 * is in bytes. Returns 0 and fills job, or -1 with errno set: EINVAL for bad arguments, ENOENT when no GStreamer
 * runtime is available, ENODEV when the RGA is missing or cannot import the buffer (map the buffer and use
 * mp_media_jpeg_start() instead). The result is MP_MEDIA_HARDWARE or MP_MEDIA_SOFTWARE like mp_media_jpeg_start(). */
typedef struct mp_media_dmabuf {
    int fd;
    unsigned width, height, pitch, rotation;
} mp_media_dmabuf;
int mp_media_jpeg_start_dmabuf(const mp_media_dmabuf *image, const mp_media_jpeg *options, const char *path,
                               mp_media_job *job);

/* Video playback (SDK 1.9, MINPOCKET_1_7): local MP4/Matroska files with H.264 video; MP3 or AAC audio.
 *
 * A child process decodes in real time: the VPU decodes the video, the RGA converts it to XRGB8888 and the audio is
 * decoded to 48 kHz stereo S16 PCM. The SDK reads both streams through pipes; the caller polls the descriptors from
 * mp_media_video_descriptors(), calls mp_media_video_update() when one is readable, shows the newest frame and pulls
 * the PCM. Frames live in shared memory (fd + offset), so a GPU renderer can upload them without another copy.
 * The child keeps decoding audio even while the caller does not want it; mp_media_video_audio() with NULL discards. */
typedef struct mp_media_video mp_media_video;

typedef struct mp_media_video_options {
    unsigned max_width, max_height; /* largest frame (0 = 960x720); larger videos are scaled down, aspect kept */
    int audio;                      /* nonzero: decode the audio track (if any) */
    int loop;                       /* nonzero: restart at the end instead of ending */
} mp_media_video_options;

typedef struct mp_media_video_frame {
    const uint32_t *pixels; /* XRGB8888, stride == width; valid until the next mp_media_video_update() */
    unsigned width, height;
    int fd;                 /* shared memory holding pixels at offset (for zero-copy GPU uploads) */
    uint64_t offset;
    unsigned sequence;      /* increases with every new frame (1 = first) */
} mp_media_video_frame;

enum mp_media_video_state {
    MP_MEDIA_VIDEO_ENDED = -1,  /* playback finished (no loop) or failed; close the player */
    MP_MEDIA_VIDEO_WAITING = 0, /* nothing new */
    MP_MEDIA_VIDEO_FRAME = 1    /* a new frame is available */
};

/* Starts playback. Returns NULL with errno set: EINVAL (bad arguments), ENOENT (no GStreamer runtime or no file). */
mp_media_video *mp_media_video_open(const char *path, const mp_media_video_options *options);
/* Up to three pollable (POLLIN) descriptors; returns their count. They change after a loop restart. */
unsigned mp_media_video_descriptors(const mp_media_video *video, int fds[3]);
/* Reads what the child produced. Never blocks. */
int mp_media_video_update(mp_media_video *video);
/* Newest complete frame; returns -1 while there is none. */
int mp_media_video_latest(const mp_media_video *video, mp_media_video_frame *frame);
/* Copies up to frames stereo frames of decoded PCM (oldest first) and returns the count; samples NULL drops them.
 * About one second is kept; older audio is dropped when the caller falls behind. */
size_t mp_media_video_audio(mp_media_video *video, int16_t *samples, size_t frames);
/* Stereo frames of decoded PCM waiting to be pulled. */
size_t mp_media_video_audio_frames(const mp_media_video *video);
/* For hosts that reap every child themselves: returns 1 when pid belonged to the player's child. */
int mp_media_video_reaped(mp_media_video *video, pid_t pid, int status);
/* Stops the child and frees everything. */
void mp_media_video_close(mp_media_video *video);

/* SDK 1.12 (MINPOCKET_1_10): frames that stay in the video decoder's memory.
 *
 * Open with MP_MEDIA_VIDEO_DMABUF and the decoded NV12 frames are handed over as dmabufs instead of being converted
 * to XRGB8888: no RGA pass and no CPU copy. A GPU renderer imports them directly (EGL_EXT_image_dma_buf_import,
 * DRM_FORMAT_NV12, sampled through an external texture); the UI scene does this for MP_UI_SCENE_IMAGE_DMABUF images.
 * max_width/max_height do not apply (the frame keeps the decoder's size, at most 1920 x 1440).
 *
 * Call mp_media_video_latest_dmabuf() first: it fails while the newest frame is pixels, which happens when the
 * GStreamer runtime predates the dmabuf helper (before 1.28.9-r7) or the file gives no dmabuf frame (the player
 * then plays it through the RGA path on its own); use mp_media_video_latest() then. Everything else (descriptors,
 * update, audio, loop) works as for mp_media_video_open(). Set MP_MEDIA_VIDEO_NO_DMABUF in the environment to force
 * the RGA path. */
enum { MP_MEDIA_VIDEO_DMABUF = 1 };
#define MP_MEDIA_FOURCC_NV12 0x3231564eu /* DRM_FORMAT_NV12 */
typedef struct mp_media_video_dmabuf {
    int fd;                      /* borrowed; stays open until a newer frame arrives or the player closes */
    unsigned fourcc;             /* MP_MEDIA_FOURCC_NV12: Y plane, then interleaved CbCr at half resolution */
    unsigned width, height;      /* visible size; the pitches may be larger */
    unsigned offset[2], pitch[2]; /* bytes, both planes in fd */
    unsigned matrix;             /* 0 = BT.601, 1 = BT.709 */
    unsigned full_range;         /* 0 = narrow (16-235), 1 = full (0-255) */
    unsigned sequence;           /* as mp_media_video_frame.sequence */
} mp_media_video_dmabuf;
/* mp_media_video_open() with flags (0 or MP_MEDIA_VIDEO_DMABUF). Same errors. */
mp_media_video *mp_media_video_open_with(const char *path, const mp_media_video_options *options, unsigned flags);
/* Newest frame as a dmabuf; returns -1 while there is none or the newest frame is pixels. */
int mp_media_video_latest_dmabuf(const mp_media_video *video, mp_media_video_dmabuf *frame);

/* SDK 1.13 (MINPOCKET_1_11): still-image decoding (JPEG), for galleries, thumbnails and image viewers.
 *
 * mp_media_decode_start() starts a job that decodes a JPEG file and scales it to fit inside max_width x max_height
 * (aspect kept, never enlarged, sizes rounded down to even numbers; 0 = no limit, at most 4096 x 4096). Like the
 * JPEG writer, the job runs in a child process and tries the hardware path first (CPU JPEG decode, RGA scale and
 * conversion) and falls back to the CPU in the same job; after one job of the process needed the CPU path, later
 * jobs go to the CPU directly (MP_MEDIA_DECODE_CPU=1 in the environment forces that). The calling process never
 * loads GStreamer; jobs may run side by side. Poll mp_media_decode_wait(decode, 0) from the frame loop (hosts that
 * reap every child call mp_media_decode_reaped). After MP_MEDIA_HARDWARE or MP_MEDIA_SOFTWARE,
 * mp_media_decode_image() returns the XRGB8888 pixels (rotation 0, stride in pixels, possibly wider than the
 * image), valid until mp_media_decode_close(), which also stops a running job.
 *
 * mp_media_jpeg_size() reads the size from the file header only (no runtime, no child process). */
typedef struct mp_media_decode_options {
    unsigned max_width, max_height;
} mp_media_decode_options;
typedef struct mp_media_decode mp_media_decode;
/* 0 and the size, or -1 with errno set: open() errors, EINVAL when the file is not a JPEG. */
int mp_media_jpeg_size(const char *path, unsigned *width, unsigned *height);
/* Returns NULL with errno set: EINVAL (bad arguments, not a JPEG, larger than 8192 x 8192, or a path with '"', '\\'
 * or a newline), ENOENT (no GStreamer runtime or no file), or the open()/fork() error. options may be NULL. */
mp_media_decode *mp_media_decode_start(const char *path, const mp_media_decode_options *options);
/* MP_MEDIA_RUNNING while the job runs (block = 0), else its final result (MP_MEDIA_FAILED for a broken file). */
int mp_media_decode_wait(mp_media_decode *decode, int block);
/* For hosts that reap every child themselves: returns 1 and records the result when pid belongs to the job. */
int mp_media_decode_reaped(mp_media_decode *decode, pid_t pid, int status);
/* 0 and the decoded image after a successful job, else -1 (EINVAL). */
int mp_media_decode_image(const mp_media_decode *decode, mp_media_image *image);
/* Stops a running job and frees the pixels. NULL is ignored. */
void mp_media_decode_close(mp_media_decode *decode);

#ifdef __cplusplus
}
#endif
#endif
