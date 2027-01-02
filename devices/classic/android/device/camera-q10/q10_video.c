// SPDX-License-Identifier: Apache-2.0
// Copyright The bb2droid Authors

/* BlackBerry Q10: V4L2 capture. What it offers: q10_video.h. */
#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include <log/log.h>

#include "q10_video.h"

#define STALE_NS 200000000LL    /* a frame that waited longer than this is not what the camera sees now */

static int64_t now_ns(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000000LL + t.tv_nsec;
}

static int xioctl(int fd, unsigned long request, void *arg)
{
    int rc;

    do {
        rc = ioctl(fd, request, arg);
    } while (rc < 0 && errno == EINTR);
    return rc < 0 ? -errno : 0;
}

int q10_video_find(const char *card, char *path, size_t len)
{
    struct v4l2_capability cap;
    int i, fd, rc;

    for (i = 0; i < 8; i++) {
        snprintf(path, len, "/dev/video%d", i);
        fd = open(path, O_RDWR | O_CLOEXEC | O_NONBLOCK);
        if (fd < 0) {
            if (errno != ENOENT)
                ALOGE("%s: %s", path, strerror(errno));
            continue;
        }
        memset(&cap, 0, sizeof(cap));
        rc = xioctl(fd, VIDIOC_QUERYCAP, &cap);
        close(fd);
        if (rc == 0 && strcmp((const char *)cap.card, card) == 0)
            return 0;
    }
    return -ENODEV;
}

static struct v4l2_buffer buffer(int index)
{
    struct v4l2_buffer b;

    memset(&b, 0, sizeof(b));
    b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    b.memory = V4L2_MEMORY_MMAP;
    b.index = (unsigned)index;
    return b;
}

void q10_video_close(struct q10_video *v)
{
    int i;

    q10_video_stop(v);
    for (i = 0; i < v->buffers; i++)
        munmap(v->map[i], v->len[i]);
    v->buffers = 0;
    if (v->fd >= 0)
        close(v->fd);
    v->fd = -1;
}

int q10_video_open(struct q10_video *v, const char *path)
{
    struct v4l2_requestbuffers req;
    struct v4l2_format fmt;
    int i, rc;

    memset(v, 0, sizeof(*v));
    v->fd = open(path, O_RDWR | O_CLOEXEC | O_NONBLOCK);
    if (v->fd < 0) {
        rc = -errno;
        ALOGE("%s: %s", path, strerror(-rc));
        return rc;
    }
    memset(&fmt, 0, sizeof(fmt));
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    rc = xioctl(v->fd, VIDIOC_G_FMT, &fmt);
    if (rc == 0 && (fmt.fmt.pix.width != Q10_WIDTH || fmt.fmt.pix.height != Q10_HEIGHT ||
                    fmt.fmt.pix.pixelformat != V4L2_PIX_FMT_UYVY || fmt.fmt.pix.bytesperline != Q10_WIDTH * 2))
        rc = -EINVAL;
    memset(&req, 0, sizeof(req));
    req.count = Q10_VIDEO_BUFFERS;
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    req.memory = V4L2_MEMORY_MMAP;
    if (rc == 0)
        rc = xioctl(v->fd, VIDIOC_REQBUFS, &req);
    if (rc == 0 && (req.count < 3 || req.count > Q10_VIDEO_BUFFERS))
        rc = -ENOMEM;
    for (i = 0; rc == 0 && i < (int)req.count; i++) {
        struct v4l2_buffer b = buffer(i);

        rc = xioctl(v->fd, VIDIOC_QUERYBUF, &b);
        if (rc == 0 && b.length < Q10_WIDTH * 2 * Q10_HEIGHT)
            rc = -EINVAL;
        if (rc != 0)
            break;
        v->len[i] = b.length;
        v->map[i] = mmap(NULL, b.length, PROT_READ, MAP_SHARED, v->fd, (off_t)b.m.offset);
        if (v->map[i] == MAP_FAILED)
            rc = -errno;
        else
            v->buffers++;
    }
    if (rc != 0) {
        ALOGE("%s: cannot be set up: %s", path, strerror(-rc));
        q10_video_close(v);
    }
    return rc;
}

void q10_video_stop(struct q10_video *v)
{
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;

    if (!v->streaming)
        return;
    v->streaming = 0;
    xioctl(v->fd, VIDIOC_STREAMOFF, &type);     /* every buffer is ours again */
}

static int start(struct q10_video *v)
{
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE, i, rc = 0;
    int64_t t = now_ns();

    for (i = 0; rc == 0 && i < v->buffers; i++) {
        struct v4l2_buffer b = buffer(i);
        rc = xioctl(v->fd, VIDIOC_QBUF, &b);
    }
    if (rc == 0)
        rc = xioctl(v->fd, VIDIOC_STREAMON, &type);
    if (rc != 0) {
        ALOGE("the camera does not start: %s", strerror(-rc));
        xioctl(v->fd, VIDIOC_STREAMOFF, &type);
        return rc;
    }
    v->streaming = 1;
    ALOGI("the camera runs after %d ms", (int)((now_ns() - t) / 1000000));
    return 0;
}

int q10_video_frame(struct q10_video *v, struct q10_frame *frame, int timeout_ms)
{
    int64_t end;
    int have = 0, rc = v->streaming ? 0 : start(v);

    end = now_ns() + timeout_ms * 1000000LL;
    while (rc == 0) {
        struct v4l2_buffer b = buffer(0);
        struct pollfd p = {v->fd, POLLIN, 0};
        int64_t left = (end - now_ns()) / 1000000;

        rc = xioctl(v->fd, VIDIOC_DQBUF, &b);
        if (rc == 0) {
            if ((b.flags & V4L2_BUF_FLAG_ERROR) || b.index >= (unsigned)v->buffers) {
                rc = -EIO;              /* the kernel ended the stream (suspend, restart) */
                break;
            }
            if (have)
                q10_video_give(v, frame);
            have = 1;
            frame->index = (int)b.index;
            frame->data = v->map[b.index];
            frame->stride = Q10_WIDTH * 2;
            frame->time_ns = b.timestamp.tv_sec * 1000000000LL + b.timestamp.tv_usec * 1000LL;
            continue;                   /* perhaps there is a newer one */
        }
        if (rc != -EAGAIN)
            break;
        rc = 0;
        if (have && now_ns() - frame->time_ns < STALE_NS)
            return 0;
        if (have)
            q10_video_give(v, frame);
        have = 0;
        if (left <= 0) {
            rc = -ETIMEDOUT;
            break;
        }
        poll(&p, 1, (int)left);
    }
    ALOGE("no frame: %s", strerror(-rc));
    q10_video_stop(v);
    return rc;
}

void q10_video_give(struct q10_video *v, const struct q10_frame *frame)
{
    struct v4l2_buffer b = buffer(frame->index);
    int rc;

    if (!v->streaming)
        return;
    rc = xioctl(v->fd, VIDIOC_QBUF, &b);
    if (rc != 0)
        ALOGE("buffer %d does not go back: %s", frame->index, strerror(-rc));
}
