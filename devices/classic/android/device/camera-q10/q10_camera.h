// SPDX-License-Identifier: Apache-2.0
// Copyright The bb2droid Authors

/* BlackBerry Q10: the parts of camera.q10 that speak to Android. What it is: top of module.c. */
#pragma once

#include <hardware/camera3.h>
#include <system/camera_metadata.h>

#include "q10_video.h"

#define Q10_DEPTH 4             /* requests under way, and buffers per output beyond it: one */
#define Q10_MAX_OUTPUTS 4       /* three pictures and a JPEG */
#define Q10_JPEG_MAX (Q10_WIDTH * Q10_HEIGHT + 65536)

struct q10_camera {
    int id;
    int front;
    char path[24];
    int yuv;                    /* the gralloc module can lock YUV buffers */
    camera_metadata_t *about;   /* the static characteristics */
};

struct q10_size {
    int w, h;
};

/* What the state machines of a camera need between two frames (metadata.c). */
struct q10_state {
    int frames;                 /* since the stream started */
    int af;                     /* ANDROID_CONTROL_AF_STATE_* */
    int af_mode;
    int af_wait;                /* frames until a scan counts as done */
};

/* ---- metadata.c ---- */

camera_metadata_t *q10_about(const struct q10_camera *cam);
camera_metadata_t *q10_template(const struct q10_camera *cam, int type);
int q10_has_size(int jpeg, int w, int h);
uint8_t q10_get_u8(const camera_metadata_t *m, uint32_t tag, uint8_t otherwise);
int32_t q10_get_i32(const camera_metadata_t *m, uint32_t tag, int32_t otherwise);
/* The part of the picture a request asks for (zoom), inside the picture. */
void q10_get_crop(const camera_metadata_t *m, int crop[4]);
/* The request's settings with what is known of the frame. NULL: out of memory. */
camera_metadata_t *q10_result(const struct q10_camera *cam, const camera_metadata_t *settings, struct q10_state *state,
                              int64_t time_ns);

/* ---- device.c ---- */

/* Opens the camera3 device. closed() is called at its end. */
int q10_device_open(struct q10_camera *cam, const hw_module_t *module, hw_device_t **device,
                    void (*closed)(struct q10_camera *));
