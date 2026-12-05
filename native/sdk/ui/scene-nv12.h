/* SPDX-License-Identifier: GPL-2.0-only */
/* UI 1.27: CPU conversion of an MP_UI_SCENE_IMAGE_DMABUF frame (NV12) to XRGB8888, for the CPU renderer and for a
 * GPU compositor that cannot import the frame. Integer BT.601/BT.709, narrow or full range, nearest chroma. */
#ifndef SC_NV12_H
#define SC_NV12_H
#include "../include/minpocket-scene.h"
#ifdef __linux__
#include <linux/dma-buf.h>
#endif
#include <stdint.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#define SC_FOURCC_NV12 0x3231564eu
static inline int sc_nv12_valid(const mp_ui_scene_dmabuf *d, uint64_t *bytes)
{
  if (!d || d->fd < 0 || d->fourcc != SC_FOURCC_NV12 || d->width < 2 || d->height < 2 || d->width > 1920 ||
      d->height > 1440 || d->pitch[0] < d->width || d->pitch[1] < d->width || d->matrix > 1 || d->full_range > 1)
    return 0;
  off_t size = lseek(d->fd, 0, SEEK_END);
  uint64_t luma = (uint64_t)d->offset[0] + (uint64_t)d->pitch[0] * d->height,
           chroma = (uint64_t)d->offset[1] + (uint64_t)d->pitch[1] * ((d->height + 1) / 2);
  if (size <= 0 || luma > (uint64_t)size || chroma > (uint64_t)size)
    return 0;
  *bytes = (uint64_t)size;
  return 1;
}
static inline unsigned char sc_nv12_clamp(int v) { return (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v); }
/* out: width*height XRGB8888 pixels (stride == width). Returns 0 on success. */
static inline int sc_nv12_to_xrgb(const mp_ui_scene_dmabuf *d, uint32_t *out)
{
  uint64_t bytes;
  if (!out || !sc_nv12_valid(d, &bytes))
    return -1;
  const unsigned char *m = mmap(NULL, (size_t)bytes, PROT_READ, MAP_SHARED, d->fd, 0);
  if (m == MAP_FAILED)
    return -1;
#ifdef __linux__
  struct dma_buf_sync sync = {DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ};
  (void)ioctl(d->fd, DMA_BUF_IOCTL_SYNC, &sync);
#endif
  /* 16.16 fixed point: R = Y + rv*V, G = Y - gu*U - gv*V, B = Y + bu*U (after range expansion). */
  const int ys = d->full_range ? 65536 : 76309, yo = d->full_range ? 0 : 16;
  const int rv = d->matrix ? (d->full_range ? 103206 : 117489) : (d->full_range ? 91881 : 104597);
  const int gu = d->matrix ? (d->full_range ? 12276 : 13975) : (d->full_range ? 22554 : 25675);
  const int gv = d->matrix ? (d->full_range ? 30679 : 34925) : (d->full_range ? 46802 : 53279);
  const int bu = d->matrix ? (d->full_range ? 121609 : 138438) : (d->full_range ? 116130 : 132201);
  for (unsigned y = 0; y < d->height; y++) {
    const unsigned char *row = m + d->offset[0] + (size_t)y * d->pitch[0],
                        *uv = m + d->offset[1] + (size_t)(y / 2) * d->pitch[1];
    uint32_t *o = out + (size_t)y * d->width;
    for (unsigned x = 0; x < d->width; x++) {
      int l = ((int)row[x] - yo) * ys, u = (int)uv[x & ~1u] - 128, v = (int)uv[(x & ~1u) + 1] - 128;
      o[x] = (uint32_t)sc_nv12_clamp((l + rv * v + 32768) >> 16) << 16 |
             (uint32_t)sc_nv12_clamp((l - gu * u - gv * v + 32768) >> 16) << 8 |
             sc_nv12_clamp((l + bu * u + 32768) >> 16);
    }
  }
#ifdef __linux__
  sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
  (void)ioctl(d->fd, DMA_BUF_IOCTL_SYNC, &sync);
#endif
  munmap((void *)m, (size_t)bytes);
  return 0;
}
#endif
