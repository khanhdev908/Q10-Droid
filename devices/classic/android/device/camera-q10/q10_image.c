// SPDX-License-Identifier: Apache-2.0
// Copyright The bb2droid Authors

/* BlackBerry Q10: picture conversion. What it offers: q10_image.h. */
#include <errno.h>
#include <string.h>

#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

#include "q10_image.h"

struct q10_rect q10_shape(struct q10_rect a, int w, int h)
{
    struct q10_rect r = a;

    if ((long)a.w * h > (long)a.h * w)
        r.w = (int)((long)a.h * w / h);
    else
        r.h = (int)((long)a.w * h / w);
    r.w &= ~1;
    r.x = (a.x + (a.w - r.w) / 2) & ~1;
    r.y = a.y + (a.h - r.h) / 2;
    return r;
}

int q10_scaler_set(struct q10_scaler *s, const uint8_t *src, int stride, int src_w, int src_h, struct q10_rect c, int w,
                   int h)
{
    int i;

    if (w < 2 || h < 2 || w > Q10_MAX_OUT || (w & 1) || (c.x & 1) || (c.w & 1) || c.x < 0 || c.y < 0 || c.w < 2 ||
        c.h < 2 || c.w > src_w || c.h > src_h || c.x > src_w - c.w || c.y > src_h - c.h || src_w > Q10_MAX_OUT ||
        stride < 2 * src_w)
        return -EINVAL;
    s->src = src;
    s->stride = stride;
    s->crop = c;
    s->w = w;
    s->h = h;
    s->same = c.w == w && c.h == h;
    s->dy = (int)(((int64_t)c.h << 16) / h);
    for (i = 0; i < w; i++) {
        /* the middle of the output pixel, in 1/128 source pixels from the middle of the first one */
        int at = (int)(((2 * i + 1) * (int64_t)c.w * 128) / (2 * w)) - 64;

        if (at < 0)
            at = 0;
        if (at > (c.w - 1) * 128)
            at = (c.w - 1) * 128;
        s->at[i] = (uint16_t)(at >> 7);
        s->part[i] = (uint8_t)(at & 127);
    }
    return 0;
}

void q10_scaler_row(struct q10_scaler *s, int y, uint8_t *yuv)
{
    const uint8_t *a, *b;
    int64_t at;
    int i, row, part;

    if (s->same) {
        a = s->src + (long)(s->crop.y + y) * s->stride + 2 * s->crop.x;
        i = 0;
#ifdef __ARM_NEON
        for (; i + 16 <= s->w; i += 16, a += 32, yuv += 48) {
            uint8x8x4_t in = vld4_u8(a);        /* U, Y, V, the next Y */
            uint8x8x2_t l = vzip_u8(in.val[1], in.val[3]);
            uint8x8x2_t u = vzip_u8(in.val[0], in.val[0]);
            uint8x8x2_t v = vzip_u8(in.val[2], in.val[2]);
            uint8x8x3_t out = {{l.val[0], u.val[0], v.val[0]}}, next = {{l.val[1], u.val[1], v.val[1]}};

            vst3_u8(yuv, out);
            vst3_u8(yuv + 24, next);
        }
#endif
        for (; i < s->w; i += 2, a += 4, yuv += 6) {
            yuv[0] = a[1];
            yuv[1] = yuv[4] = a[0];
            yuv[2] = yuv[5] = a[2];
            yuv[3] = a[3];
        }
        return;
    }
    at = (int64_t)s->dy * y + s->dy / 2 - 32768;
    if (at < 0)
        at = 0;
    row = (int)(at >> 16);
    part = (int)(at >> 9) & 127;
    if (row >= s->crop.h - 1) {
        row = s->crop.h - 1;
        part = 0;
    }
    a = s->src + (long)(s->crop.y + row) * s->stride + 2 * s->crop.x;
    if (part) {
        b = a + s->stride;
        for (i = 0; i < 2 * s->crop.w; i++)
            s->line[i] = (uint8_t)((a[i] * (128 - part) + b[i] * part + 64) >> 7);
        a = s->line;
    }
    for (i = 0; i < s->w; i++, yuv += 3) {
        int x = s->at[i], p = s->part[i], next = x + (p != 0);
        const uint8_t *c = a + 4 * (x >> 1);

        yuv[0] = (uint8_t)((a[2 * x + 1] * (128 - p) + a[2 * next + 1] * p + 64) >> 7);
        yuv[1] = c[0];
        yuv[2] = c[2];
    }
}

static uint8_t clip(int v)
{
    return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
}

/*
 * R = Y + 1.402 V, G = Y - 0.344 U - 0.714 V, B = Y + 1.772 U in 1/256 steps, U and V around 0. The whole parts of
 * the factors stand apart, so that everything stays within 16 bits.
 */
static void row_to_rgba(const uint8_t *yuv, uint8_t *d, int w, int bgr)
{
    int x = 0, red = bgr ? 2 : 0, blue = bgr ? 0 : 2;

#ifdef __ARM_NEON
    for (; x + 8 <= w; x += 8, yuv += 24, d += 32) {
        uint8x8x3_t in = vld3_u8(yuv);
        int16x8_t l = vreinterpretq_s16_u16(vmovl_u8(in.val[0]));
        int16x8_t u = vreinterpretq_s16_u16(vsubl_u8(in.val[1], vdup_n_u8(128)));
        int16x8_t v = vreinterpretq_s16_u16(vsubl_u8(in.val[2], vdup_n_u8(128)));
        int16x8_t g = vmlsq_n_s16(vmulq_n_s16(u, 88), v, 73);
        uint8x8x4_t out;

        out.val[red] = vqmovun_s16(vaddq_s16(vaddq_s16(l, v), vrshrq_n_s16(vmulq_n_s16(v, 103), 8)));
        out.val[1] = vqmovun_s16(vsubq_s16(vsubq_s16(l, v), vrshrq_n_s16(g, 8)));
        out.val[blue] = vqmovun_s16(vaddq_s16(vaddq_s16(l, u), vrshrq_n_s16(vmulq_n_s16(u, 198), 8)));
        out.val[3] = vdup_n_u8(255);
        vst4_u8(d, out);
    }
#endif
    for (; x < w; x++, yuv += 3, d += 4) {
        int l = yuv[0], u = yuv[1] - 128, v = yuv[2] - 128;

        d[red] = clip(l + v + ((103 * v + 128) >> 8));
        d[1] = clip(l - v - ((88 * u - 73 * v + 128) >> 8));
        d[blue] = clip(l + u + ((198 * u + 128) >> 8));
        d[3] = 255;
    }
}

void q10_to_rgba(struct q10_scaler *s, uint8_t *dst, int stride, int bgr)
{
    uint8_t row[3 * Q10_MAX_OUT];
    int y;

    for (y = 0; y < s->h; y++) {
        q10_scaler_row(s, y, row);
        row_to_rgba(row, dst + (long)y * stride, s->w, bgr);
    }
}

void q10_to_yuv420(struct q10_scaler *s, uint8_t *y_plane, int y_stride, uint8_t *cb, uint8_t *cr, int c_stride,
                   int c_step)
{
    uint8_t row[3 * Q10_MAX_OUT];
    int x, y;

    for (y = 0; y < s->h; y++) {
        uint8_t *d = y_plane + (long)y * y_stride;

        q10_scaler_row(s, y, row);
        for (x = 0; x < s->w; x++)
            d[x] = row[3 * x];
        if (y & 1)
            continue;
        for (x = 0; x < s->w / 2; x++) {
            cb[(long)(y / 2) * c_stride + x * c_step] = row[6 * x + 1];
            cr[(long)(y / 2) * c_stride + x * c_step] = row[6 * x + 2];
        }
    }
}
