"""MinPocket patch for gst-plugins-good 1.28.9 sys/v4l2/gstv4l2object.c (T110, 2026-12-03).

For video/x-raw(memory:DMABuf) caps (v4l2codecs stateless decoders) gst_v4l2_object_get_caps_info() prefers the
non-contiguous V4L2 format, which for NV12 is the two-plane NV12M. The Hantro decoder exports each
frame as ONE dmabuf (luma and chroma in the same buffer), so v4l2convert (RGA) with output-io-mode=dmabuf-import
fails with "Got 1 dmabuf but needed 2" and the player had to copy every frame on the CPU. With this patch the
single-plane format (NV12) is preferred for dmabuf caps, keeping the two-plane format as the fallback.
gst_v4l2_object_match_buffer_layout() then matches the plane offset (padded height) of the imported buffer."""
import sys
from pathlib import Path

path = Path(sys.argv[1]) / "sys/v4l2/gstv4l2object.c"
source = path.read_text()
old = """    if (nc_desc)
      fourcc_nc = nc_desc->v4l2_format;
    if (desc)
      fourcc = desc->v4l2_format;
"""
new = """    /* MinPocket: frames in dmabufs (v4l2codecs/Hantro) arrive as ONE dmabuf;
     * prefer the single-plane format so they can be imported. */
    if (nc_desc && desc && gst_caps_features_contains (gst_caps_get_features
            (caps, 0), GST_CAPS_FEATURE_MEMORY_DMABUF)) {
      const GstV4L2FormatDesc *contiguous = desc;
      desc = nc_desc;
      nc_desc = contiguous;
    }
    if (nc_desc)
      fourcc_nc = nc_desc->v4l2_format;
    if (desc)
      fourcc = desc->v4l2_format;
"""
if source.count(old) != 1:
    raise SystemExit("gstv4l2object.c: DMA_DRM plane-preference anchor not found exactly once")
path.write_text(source.replace(old, new, 1))
print("patched", path)
