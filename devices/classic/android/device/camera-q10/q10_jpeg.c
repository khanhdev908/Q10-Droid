// SPDX-License-Identifier: Apache-2.0
// Copyright The bb2droid Authors

/* BlackBerry Q10: the JPEG of a still picture, with libjpeg and a small EXIF block. What it offers: q10_image.h. */
#include <errno.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#include <jpeglib.h>

#include "q10_image.h"

/* ---- into a buffer of a fixed size ---- */

struct jerr {
    struct jpeg_error_mgr base;
    jmp_buf out;
};

struct jdst {
    struct jpeg_destination_mgr base;
    size_t len;
};

static void on_error(j_common_ptr c)
{
    longjmp(((struct jerr *)c->err)->out, 1);
}

static void on_message(j_common_ptr c)
{
    (void)c;
}

static void dst_init(j_compress_ptr c)
{
    (void)c;
}

static boolean dst_full(j_compress_ptr c)
{
    on_error((j_common_ptr)c);
    return FALSE;
}

static void dst_end(j_compress_ptr c)
{
    (void)c;
}

/* ---- EXIF ---- */

struct tiff {
    uint8_t b[512];
    int entry, data;
};

static void le(uint8_t *p, uint32_t v, int n)
{
    int i;

    for (i = 0; i < n; i++)
        p[i] = (uint8_t)(v >> (8 * i));
}

/* type 2: text, 3: 16 bits, 4: 32 bits, 7: bytes. Offsets count from the byte after "Exif\0\0". */
static void entry(struct tiff *t, int tag, int type, uint32_t count, uint32_t value, const char *bytes)
{
    uint8_t *e = t->b + 6 + t->entry;

    le(e, (uint32_t)tag, 2);
    le(e + 2, (uint32_t)type, 2);
    le(e + 4, count, 4);
    if (bytes != NULL && count > 4) {
        le(e + 8, (uint32_t)t->data, 4);
        memcpy(t->b + 6 + t->data, bytes, count);
        t->data += (int)(count + 1) & ~1;
    } else if (bytes != NULL) {
        memcpy(e + 8, bytes, count);
    } else {
        le(e + 8, value, type == 3 ? 2 : 4);
    }
    t->entry += 12;
}

static int build_exif(struct tiff *t, const struct q10_exif *x, int w, int h)
{
    static const char make[] = "BlackBerry", model[] = "Q10";
    int turn = x->degrees == 90 ? 6 : x->degrees == 180 ? 3 : x->degrees == 270 ? 8 : 1;
    int first = 8, second = first + 2 + 5 * 12 + 4;

    memset(t, 0, sizeof(*t));
    memcpy(t->b, "Exif\0\0II\x2a\0\x08\0\0\0", 14);
    t->data = second + 2 + 5 * 12 + 4;
    le(t->b + 6 + first, 5, 2);
    t->entry = first + 2;
    entry(t, 0x010F, 2, sizeof(make), 0, make);
    entry(t, 0x0110, 2, sizeof(model), 0, model);
    entry(t, 0x0112, 3, 1, (uint32_t)turn, NULL);
    entry(t, 0x0132, 2, 20, 0, x->when);
    entry(t, 0x8769, 4, 1, (uint32_t)second, NULL);
    le(t->b + 6 + second, 5, 2);
    t->entry = second + 2;
    entry(t, 0x9000, 7, 4, 0, "0220");
    entry(t, 0x9003, 2, 20, 0, x->when);
    entry(t, 0xA001, 3, 1, 1, NULL);            /* sRGB */
    entry(t, 0xA002, 4, 1, (uint32_t)w, NULL);
    entry(t, 0xA003, 4, 1, (uint32_t)h, NULL);
    return 6 + t->data;
}

long q10_to_jpeg(struct q10_scaler *s, uint8_t *dst, size_t len, int quality, const struct q10_exif *x)
{
    struct jpeg_compress_struct c;
    uint8_t row[3 * Q10_MAX_OUT];
    JSAMPROW rows[1] = {row};
    struct tiff exif;
    struct jerr err;
    struct jdst d;

    if (strlen(x->when) != 19)
        return -EINVAL;
    memset(&c, 0, sizeof(c));
    c.err = jpeg_std_error(&err.base);
    err.base.error_exit = on_error;
    err.base.output_message = on_message;
    if (setjmp(err.out)) {
        jpeg_destroy_compress(&c);
        return -ENOSPC;
    }
    jpeg_create_compress(&c);
    memset(&d, 0, sizeof(d));
    d.base.init_destination = dst_init;
    d.base.empty_output_buffer = dst_full;
    d.base.term_destination = dst_end;
    d.base.next_output_byte = dst;
    d.base.free_in_buffer = len;
    c.dest = &d.base;
    c.image_width = (JDIMENSION)s->w;
    c.image_height = (JDIMENSION)s->h;
    c.input_components = 3;
    c.in_color_space = JCS_YCbCr;
    jpeg_set_defaults(&c);
    c.comp_info[0].h_samp_factor = 2;
    c.comp_info[0].v_samp_factor = 1;           /* 4:2:2, what the camera sends */
    c.dct_method = JDCT_IFAST;
    c.write_JFIF_header = FALSE;
    jpeg_set_quality(&c, quality < 1 ? 1 : quality > 100 ? 100 : quality, TRUE);
    jpeg_start_compress(&c, TRUE);
    jpeg_write_marker(&c, JPEG_APP0 + 1, exif.b, (unsigned)build_exif(&exif, x, s->w, s->h));
    while (c.next_scanline < c.image_height) {
        q10_scaler_row(s, (int)c.next_scanline, row);
        jpeg_write_scanlines(&c, rows, 1);
    }
    jpeg_finish_compress(&c);
    jpeg_destroy_compress(&c);
    return (long)(len - d.base.free_in_buffer);
}
