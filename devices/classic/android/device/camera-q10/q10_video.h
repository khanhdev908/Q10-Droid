// SPDX-License-Identifier: Apache-2.0
// Copyright The bb2droid Authors

/* BlackBerry Q10: frames from the kernel's V4L2 devices q10-rear and q10-front (kernel patch 0118). */
#pragma once

#include <stddef.h>
#include <stdint.h>

/* The one format the kernel has: 1024x768, U Y V Y. */
#define Q10_WIDTH 1024
#define Q10_HEIGHT 768

#define Q10_VIDEO_BUFFERS 4

struct q10_frame {
    const uint8_t *data;
    int stride;             /* bytes */
    int64_t time_ns;        /* CLOCK_MONOTONIC at the end of the frame */
    int index;
};

struct q10_video {
    int fd;
    int streaming;
    int buffers;
    void *map[Q10_VIDEO_BUFFERS];
    size_t len[Q10_VIDEO_BUFFERS];
};

/* Looks for the device whose card is this name. 0 and its path, or a negative errno. Powers nothing. */
int q10_video_find(const char *card, char *path, size_t len);
int q10_video_open(struct q10_video *v, const char *path);
/*
 * The newest frame, waited for up to timeout_ms; frames older than it go back. The first call starts the camera,
 * which takes about half a second. Any failure stops the camera; the next call starts it again.
 */
int q10_video_frame(struct q10_video *v, struct q10_frame *frame, int timeout_ms);
void q10_video_give(struct q10_video *v, const struct q10_frame *frame);
void q10_video_stop(struct q10_video *v);
void q10_video_close(struct q10_video *v);
