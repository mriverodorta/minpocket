// SPDX-License-Identifier: GPL-2.0-only
#define _GNU_SOURCE
#include "transfer.h"
#include "../../sdk/include/minpocket.h"
#include <errno.h>
#include <poll.h>
#include <stddef.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

static const char transfer_address[] = "minpocket.file-transfers.v1";
static const char active_address[] = "minpocket.file-transfers.active.v1";

static int transfer_socket(const char *name, int type, bool bind_address)
{
    struct sockaddr_un address = {.sun_family = AF_UNIX};
    size_t name_length = strlen(name);
    memcpy(address.sun_path + 1, name, name_length);
    socklen_t length = offsetof(struct sockaddr_un, sun_path) + 1 + name_length;
    int fd = socket(AF_UNIX, type | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0)
        return -1;
    int error = bind_address ? bind(fd, (struct sockaddr *)&address, length)
                             : connect(fd, (struct sockaddr *)&address, length);
    if (error) {
        close(fd);
        return -1;
    }
    return fd;
}

static int same_user(int fd)
{
    struct ucred credentials;
    socklen_t length = sizeof credentials;
    return !getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &credentials, &length) &&
           credentials.uid == getuid();
}

int fm_transfer_listener(void)
{
    int fd = transfer_socket(transfer_address, SOCK_SEQPACKET, true);
    if (fd >= 0 && listen(fd, 4)) {
        close(fd);
        return -1;
    }
    return fd;
}

/* The worker holds this address only while a job is active. The kernel
 * releases it even if the worker exits unexpectedly. No packets are sent. */
int fm_transfer_mark_active(void)
{
    return transfer_socket(active_address, SOCK_DGRAM, true);
}

bool fm_transfer_active(void)
{
    int fd = transfer_socket(active_address, SOCK_DGRAM, false);
    if (fd < 0)
        return false;
    close(fd);
    return true;
}

int fm_send_copy(void *client, const struct fm_copy_request *request)
{
    int fd = transfer_socket(transfer_address, SOCK_SEQPACKET, false);
    if (fd < 0) {
        if (mp_client_publish(client, FM_COPY_EVENT, 1))
            return -1;
        uint64_t deadline = mp_client_now_ms() + 1800;
        while (fd < 0 && mp_client_now_ms() < deadline) {
            struct timespec interval = {.tv_nsec = 25000000};
            nanosleep(&interval, NULL);
            fd = transfer_socket(transfer_address, SOCK_SEQPACKET, false);
        }
    }
    if (fd < 0)
        return -1;
    struct transfer_message data = {.count = request->count};
    memcpy(data.names, request->names, sizeof data.names);
    int folders[] = {request->source, request->target};
    union { struct cmsghdr aligned; char bytes[CMSG_SPACE(sizeof folders)]; } control = {0};
    struct iovec payload = {.iov_base = &data, .iov_len = sizeof data};
    struct msghdr packet = {.msg_iov = &payload, .msg_iovlen = 1,
                            .msg_control = control.bytes, .msg_controllen = sizeof control.bytes};
    struct cmsghdr *header = CMSG_FIRSTHDR(&packet);
    header->cmsg_level = SOL_SOCKET;
    header->cmsg_type = SCM_RIGHTS;
    header->cmsg_len = CMSG_LEN(sizeof folders);
    memcpy(CMSG_DATA(header), folders, sizeof folders);
    char accepted = 0;
    if (same_user(fd) && sendmsg(fd, &packet, MSG_NOSIGNAL) == (ssize_t)sizeof data) {
        struct pollfd readable = {.fd=fd,.events=POLLIN};
        if (poll(&readable, 1, 1500) > 0)
            (void)recv(fd, &accepted, 1, 0);
    }
    close(fd);
    return accepted == 1 ? 0 : -1;
}

int fm_transfer_receive(int fd, int folders[2], struct transfer_message *data)
{
    folders[0] = folders[1] = -1;
    if (!same_user(fd))
        return -1;
    union { struct cmsghdr aligned; char bytes[CMSG_SPACE(4 * sizeof(int))]; } control;
    struct iovec payload = {.iov_base = data, .iov_len = sizeof *data};
    struct msghdr packet = {.msg_iov = &payload, .msg_iovlen = 1,
                            .msg_control = control.bytes, .msg_controllen = sizeof control.bytes};
    ssize_t received = recvmsg(fd, &packet, MSG_CMSG_CLOEXEC);
    if (received < 0)
        return -1;
    unsigned found = 0;
    for (struct cmsghdr *header = CMSG_FIRSTHDR(&packet); header; header = CMSG_NXTHDR(&packet, header)) {
        if (header->cmsg_level != SOL_SOCKET || header->cmsg_type != SCM_RIGHTS)
            continue;
        size_t count = (header->cmsg_len - CMSG_LEN(0)) / sizeof(int);
        int *values = (int *)CMSG_DATA(header);
        for (size_t i = 0; i < count; i++, found++)
            if (found < 2)
                folders[found] = values[i];
            else
                close(values[i]);
    }
    if (received != sizeof *data || found != 2 || packet.msg_flags & (MSG_CTRUNC | MSG_TRUNC) ||
        !data->count || data->count > FM_COPY_LIMIT) {
        for (unsigned i = 0; i < 2; i++) {
            if (folders[i] >= 0)
                close(folders[i]);
            folders[i] = -1;
        }
        return -1;
    }
    return 0;
}
