// SPDX-License-Identifier: Apache-2.0
// Copyright The bb2droid Authors

/*
 * BlackBerry Q10: from the camera's U Y V Y picture to what the apps want: a part of it, scaled, as RGBA, as
 * YUV 4:2:0 planes or as a JPEG. BT.601 colours, full range, on both sides. No Android header here.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#define Q10_MAX_OUT 1024        /* the widest output */

struct q10_rect {
    int x, y, w, h;
};

/* One output size of one part of the picture. Rows come out one after the other in any order. */
struct q10_scaler {
    const uint8_t *src;
    int stride;                 /* bytes */
    struct q10_rect crop;
    int w, h;
    int same;                   /* no scaling */
    int dy;                     /* 16.16 source rows per output row */
    uint16_t at[Q10_MAX_OUT];   /* source column */
    uint8_t part[Q10_MAX_OUT];  /* 1/128 towards the next one */
    uint8_t line[2 * Q10_MAX_OUT];
};

struct q10_exif {
    int degrees;                /* 0, 90, 180, 270: how far a viewer turns the picture clockwise */
    const char *when;           /* "YYYY:MM:DD HH:MM:SS" */
};

/* The largest centred part of area with the shape w:h; even x and w. */
struct q10_rect q10_shape(struct q10_rect area, int w, int h);
/* 0, or -EINVAL for a part outside the src_w x src_h picture or an output wider than Q10_MAX_OUT. */
int q10_scaler_set(struct q10_scaler *s, const uint8_t *src, int stride, int src_w, int src_h, struct q10_rect crop,
                   int w, int h);
/* Output row y: w times Y, U, V. */
void q10_scaler_row(struct q10_scaler *s, int y, uint8_t *yuv);

void q10_to_rgba(struct q10_scaler *s, uint8_t *dst, int stride, int bgr);
void q10_to_yuv420(struct q10_scaler *s, uint8_t *y, int y_stride, uint8_t *cb, uint8_t *cr, int c_stride, int c_step);
/* The JPEG's size, or a negative errno; -ENOSPC when it does not fit. */
long q10_to_jpeg(struct q10_scaler *s, uint8_t *dst, size_t len, int quality, const struct q10_exif *exif);
