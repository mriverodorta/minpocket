/* SPDX-License-Identifier: GPL-2.0-only */
/* Media example: writes a full-size JPEG and a 320x240 thumbnail of a generated frame, then the same frame from a
 * dmabuf (SDK 1.11). The application manifest declares "requires": {"base": 1, "gstreamer": 1}; the runner then
 * provides the runtime. Encoding happens in a child job, so a UI can keep drawing and collect the result with
 * mp_media_job_wait(&job, 0) on later frames. */
#include "minpocket-media.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/dma-buf.h>
#include <linux/dma-heap.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

/* The OS passes its scanout buffer (drmPrimeHandleToFD). Here a dma-heap buffer stands in; the heap is open to root
 * only, so an app normally has no dmabuf and takes the copying path below. */
static int dmabuf_copy(const uint32_t *pixels, size_t bytes)
{
    int heap = open("/dev/dma_heap/system", O_RDWR | O_CLOEXEC);
    if (heap < 0)
        return -1;
    struct dma_heap_allocation_data request = {.len = bytes, .fd_flags = O_RDWR | O_CLOEXEC};
    int failed = ioctl(heap, DMA_HEAP_IOCTL_ALLOC, &request);
    close(heap);
    if (failed)
        return -1;
    int fd = (int)request.fd;
    void *map = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (map == MAP_FAILED) {
        close(fd);
        return -1;
    }
    struct dma_buf_sync sync = {.flags = DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE};
    (void)ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync);
    memcpy(map, pixels, bytes);
    sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE;
    (void)ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync);
    munmap(map, bytes);
    return fd;
}

int main(int argc, char **argv)
{
    const char *directory = argc > 1 ? argv[1] : getenv("XDG_DATA_HOME");
    if (!directory) {
        fprintf(stderr, "usage: %s DIRECTORY\n", argv[0]);
        return 2;
    }
    enum { W = 960, H = 720 };
    static uint32_t frame[W * H];
    for (unsigned y = 0; y < H; ++y)
        for (unsigned x = 0; x < W; ++x)
            frame[y * W + x] = (x * 255 / W) << 16 | (y * 255 / H) << 8 | 0x60;
    const mp_media_image image = {frame, W, H, W, 0};

    char full[4096], thumb[4096];
    snprintf(full, sizeof full, "%s/example.jpg", directory);
    snprintf(thumb, sizeof thumb, "%s/example-thumb.jpg", directory);

    mp_media_job job;
    if (mp_media_jpeg_start(&image, &(mp_media_jpeg){0, 0, 90}, full, &job)) {
        perror("mp_media_jpeg_start");
        return 1;
    }
    /* A UI would return to its frame loop here and poll with block = 0. */
    int full_result = mp_media_job_wait(&job, 1);
    int thumb_result = mp_media_write_jpeg(&image, &(mp_media_jpeg){320, 240, 85}, thumb);
    const char *names[] = {"failed", "running", "hardware", "software"};
    printf("%s: %s\n%s: %s\n", full, names[full_result + 1], thumb, names[thumb_result + 1]);

    /* A dmabuf source: the RGA reads it directly and the buffer is free again when the call returns. ENODEV (no RGA,
     * or it cannot import the buffer) means: copy the pixels and use mp_media_jpeg_start(). */
    char shot[4096];
    snprintf(shot, sizeof shot, "%s/example-dmabuf.jpg", directory);
    int buffer = dmabuf_copy(frame, sizeof frame);
    const mp_media_dmabuf source = {buffer, W, H, W * 4, 0};
    int from_dmabuf = buffer >= 0 && !mp_media_jpeg_start_dmabuf(&source, NULL, shot, &job);
    int reason = errno;
    if (buffer >= 0)
        close(buffer);
    if (!from_dmabuf && buffer >= 0 && reason != ENODEV) {
        errno = reason;
        perror("mp_media_jpeg_start_dmabuf");
        return 1;
    }
    if (!from_dmabuf && mp_media_jpeg_start(&image, NULL, shot, &job)) {
        perror("mp_media_jpeg_start");
        return 1;
    }
    int shot_result = mp_media_job_wait(&job, 1);
    printf("%s: %s (%s)\n", shot, names[shot_result + 1], from_dmabuf ? "dmabuf" : "copied");
    return full_result > 0 && thumb_result > 0 && shot_result > 0 ? 0 : 1;
}
