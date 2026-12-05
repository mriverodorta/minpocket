/* SPDX-License-Identifier: GPL-2.0-only */
/* libexec/minpocket-video-frames: plays one file and hands the hardware decoder's NV12 dmabufs to the media SDK
 * (protocol and exit status: video-frames.h). Built with the GStreamer store runtime
 * (production/build-gstreamer-in-container.sh), so it always matches that runtime's libraries.
 *
 * usage: minpocket-video-frames URI AUDIO(0|1)
 * Descriptor 4 is a SOCK_SEQPACKET socket, descriptor 5 the audio pipe (or /dev/null). */
#define _GNU_SOURCE
#include "video-frames.h"
#include <gst/allocators/gstdmabuf.h>
#include <gst/app/gstappsink.h>
#include <gst/gst.h>
#include <gst/video/video.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define NV12_FOURCC ((uint32_t)'N' | (uint32_t)'V' << 8 | (uint32_t)'1' << 16 | (uint32_t)'2' << 24)

/* appsink proposes no allocation, so the v4l2 decoder would copy every frame into system memory. Answer its
 * allocation query instead: GstVideoMeta (the decoder's padded stride/offsets travel with the buffer) and room for
 * the frames this helper keeps referenced, so the decoder hands over its own dmabufs. */
static GstPadProbeReturn allocation(GstPad *pad, GstPadProbeInfo *info, gpointer data)
{
    (void)pad;
    (void)data;
    GstQuery *query = gst_pad_probe_info_get_query(info);
    if (!query || GST_QUERY_TYPE(query) != GST_QUERY_ALLOCATION)
        return GST_PAD_PROBE_OK;
    GstCaps *caps = NULL;
    gboolean need_pool = FALSE;
    gst_query_parse_allocation(query, &caps, &need_pool);
    GstVideoInfo video;
    if (caps && gst_video_info_from_caps(&video, caps))
        gst_query_add_allocation_pool(query, NULL, (guint)GST_VIDEO_INFO_SIZE(&video), MP_VIDEO_FRAMES_HELD + 1, 0);
    gst_query_add_allocation_meta(query, GST_VIDEO_META_API_TYPE, NULL);
    return GST_PAD_PROBE_HANDLED; /* the query succeeds with this answer */
}

/* 1 sent, 0 dropped (the SDK is behind), -1 not a usable dmabuf frame, -2 the SDK is gone. */
static int send_frame(GstSample *sample, uint32_t sequence)
{
    GstBuffer *buffer = gst_sample_get_buffer(sample);
    GstCaps *caps = gst_sample_get_caps(sample);
    GstVideoInfo info;
    if (!buffer || !caps || !gst_video_info_from_caps(&info, caps) || GST_VIDEO_INFO_FORMAT(&info) != GST_VIDEO_FORMAT_NV12)
        return -1;
    if (GST_VIDEO_INFO_WIDTH(&info) > MP_VIDEO_FRAMES_MAX_WIDTH || GST_VIDEO_INFO_HEIGHT(&info) > MP_VIDEO_FRAMES_MAX_HEIGHT)
        return -1;
    if (gst_buffer_n_memory(buffer) != 1)
        return -1;
    GstMemory *memory = gst_buffer_peek_memory(buffer, 0);
    if (!gst_is_dmabuf_memory(memory))
        return -1;
    int fd = gst_dmabuf_memory_get_fd(memory);
    struct stat st;
    if (fd < 0 || fstat(fd, &st))
        return -1;
    struct mp_video_frames_message m = {.magic = MP_VIDEO_FRAMES_MAGIC, .version = MP_VIDEO_FRAMES_VERSION,
                                        .size = sizeof m, .width = (uint32_t)GST_VIDEO_INFO_WIDTH(&info),
                                        .height = (uint32_t)GST_VIDEO_INFO_HEIGHT(&info), .fourcc = NV12_FOURCC,
                                        .sequence = sequence};
    GstVideoMeta *meta = gst_buffer_get_video_meta(buffer);
    for (unsigned plane = 0; plane < 2; ++plane) {
        gsize offset = memory->offset + (meta ? meta->offset[plane] : GST_VIDEO_INFO_PLANE_OFFSET(&info, plane));
        gint stride = meta ? meta->stride[plane] : GST_VIDEO_INFO_PLANE_STRIDE(&info, plane);
        if (stride <= 0 || offset > UINT32_MAX)
            return -1;
        m.offset[plane] = (uint32_t)offset;
        m.pitch[plane] = (uint32_t)stride;
    }
    m.matrix = info.colorimetry.matrix == GST_VIDEO_COLOR_MATRIX_BT709 ? 1 : 0;
    m.full_range = info.colorimetry.range == GST_VIDEO_COLOR_RANGE_0_255 ? 1 : 0;
    uint64_t end = (uint64_t)m.offset[1] + (uint64_t)m.pitch[1] * ((m.height + 1) / 2);
    m.dmabuf_bytes = st.st_size > 0 ? (uint64_t)st.st_size : end;
    if ((uint64_t)m.offset[0] + (uint64_t)m.pitch[0] * m.height > m.dmabuf_bytes || end > m.dmabuf_bytes ||
        m.pitch[0] < m.width || m.pitch[1] < m.width)
        return -1;
    char control[CMSG_SPACE(sizeof(int))] = {0};
    struct iovec iov = {&m, sizeof m};
    struct msghdr msg = {.msg_iov = &iov, .msg_iovlen = 1, .msg_control = control, .msg_controllen = sizeof control};
    struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
    c->cmsg_level = SOL_SOCKET;
    c->cmsg_type = SCM_RIGHTS;
    c->cmsg_len = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(c), &fd, sizeof fd);
    for (;;) {
        ssize_t n = sendmsg(MP_VIDEO_FRAMES_FD, &msg, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (n == (ssize_t)sizeof m)
            return 1;
        if (n < 0 && errno == EINTR)
            continue;
        return n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOBUFS) ? 0 : -2;
    }
}

int main(int argc, char **argv)
{
    if (argc != 3 || strncmp(argv[1], "file://", 7) || (strcmp(argv[2], "0") && strcmp(argv[2], "1")))
        return 2;
    (void)prctl(PR_SET_PDEATHSIG, SIGKILL);
    gst_init(NULL, NULL);
    int audio = argv[2][0] == '1';
    GstElement *playbin = gst_element_factory_make("playbin", NULL);
    GError *error = NULL;
    GstElement *video = gst_parse_bin_from_description(
        "capsfilter caps=video/x-raw,format=NV12 ! appsink name=mpvideo sync=true max-buffers=1 drop=false", TRUE,
        &error);
    if (!playbin || !video)
        return 1;
    GstElement *sink = gst_bin_get_by_name(GST_BIN(video), "mpvideo");
    GstPad *pad = sink ? gst_element_get_static_pad(sink, "sink") : NULL;
    if (!pad)
        return 1;
    gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_QUERY_DOWNSTREAM, allocation, NULL, NULL);
    gst_object_unref(pad);
    g_object_set(playbin, "uri", argv[1], "flags", audio ? 3 : 1, "video-sink", video, NULL);
    if (audio) {
        char description[256];
        snprintf(description, sizeof description,
                 "audioconvert ! audioresample ! audio/x-raw,format=S16LE,rate=48000,channels=2,layout=interleaved ! "
                 "fdsink fd=%d sync=true", MP_VIDEO_FRAMES_AUDIO_FD);
        GstElement *sound = gst_parse_bin_from_description(description, TRUE, &error);
        if (!sound)
            return 1;
        g_object_set(playbin, "audio-sink", sound, NULL);
    }
    if (gst_element_set_state(playbin, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE)
        return 1;
    GstBus *bus = gst_element_get_bus(playbin);
    GstSample *held[MP_VIDEO_FRAMES_HELD] = {0};
    uint32_t sequence = 0;
    int status = 0;
    for (;;) {
        GstSample *sample = gst_app_sink_try_pull_sample(GST_APP_SINK(sink), 100 * GST_MSECOND);
        if (sample) {
            int sent = send_frame(sample, sequence + 1);
            if (sent < 0) {
                gst_sample_unref(sample);
                /* Only the first frame decides the path; a later bad frame is an error. */
                status = sent == -1 && !sequence ? MP_VIDEO_FRAMES_NO_DMABUF : 1;
                break;
            }
            if (!sent) {
                gst_sample_unref(sample);
                continue;
            }
            ++sequence;
            if (held[0])
                gst_sample_unref(held[0]);
            memmove(held, held + 1, sizeof held - sizeof held[0]);
            held[MP_VIDEO_FRAMES_HELD - 1] = sample;
            continue;
        }
        if (gst_app_sink_is_eos(GST_APP_SINK(sink)))
            break;
        GstMessage *message = gst_bus_pop_filtered(bus, GST_MESSAGE_ERROR | GST_MESSAGE_EOS);
        if (message) {
            status = GST_MESSAGE_TYPE(message) == GST_MESSAGE_ERROR ? 1 : 0;
            gst_message_unref(message);
            break;
        }
    }
    /* Leave quickly: the SDK only waits for the exit status (the kernel releases the buffers). */
    _exit(status);
}
