// SPDX-License-Identifier: Apache-2.0
// Copyright The bb2droid Authors

/*
 * BlackBerry Q10: the camera3 device of camera.q10.
 *
 * One thread per open camera takes the requests in order. For each it waits for the newest frame, fills every output
 * from it and hands everything back at once: shutter, result, buffers. The camera starts with the first request.
 *
 * "Implementation defined" outputs are RGBA: gralloc.q20ion makes nothing else of that format, and the GPU shows it.
 * YUV outputs go through the gralloc module's lock_ycbcr, JPEG outputs end with the trailer that Android looks for.
 */
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <hardware/gralloc.h>
#include <hardware/hardware.h>
#include <log/log.h>
#include <system/graphics.h>

#include "q10_camera.h"
#include "q10_image.h"

#define FRAME_MS 2000           /* the darkest scenes give about 8 frames a second */
#define TRIES 3                 /* starts in a row without a frame, then the device counts as broken */

struct job {
    struct job *next;
    uint32_t frame;
    camera_metadata_t *settings;
    int n;
    camera3_stream_buffer_t out[Q10_MAX_OUTPUTS];
    int waited[Q10_MAX_OUTPUTS];        /* its acquire fence is done with */
};

struct dev {
    camera3_device_t base;              /* first: Android's pointer is ours */
    struct q10_camera *cam;
    void (*closed)(struct q10_camera *);
    const camera3_callback_ops_t *cb;
    const gralloc_module_t *gralloc;
    struct q10_video video;
    camera_metadata_t *templates[CAMERA3_TEMPLATE_COUNT];
    camera_metadata_t *settings;        /* of the last request that carried some */
    int configured;

    pthread_t thread;
    pthread_mutex_t lock;               /* the fields below */
    pthread_cond_t wake;
    struct job *first, **last;
    int under_way;                      /* queued and in work */
    int flushing, ending;

    struct q10_state state;             /* the thread's own from here on */
    struct q10_scaler scaler;
    int failures;
    int broken;
};

/* ---- buffers ---- */

/* gralloc.q20ion's handle (gralloc-ion/gralloc_priv.h): two file descriptors, twelve numbers. Width is the stride in
 * pixels, for a JPEG buffer its bytes. */
static int handle_width(buffer_handle_t h, int otherwise)
{
    enum { MAGIC_AT = 2, WIDTH_AT = 11, MAGIC = 0x676d736d };

    if (h->numFds != 2 || h->numInts != 12 || h->data[MAGIC_AT] != MAGIC)
        return otherwise;
    return h->data[WIDTH_AT];
}

static int wait_fence(int fd)
{
    struct pollfd p = {fd, POLLIN, 0};
    int rc;

    do {
        rc = poll(&p, 1, 1000);
    } while (rc < 0 && errno == EINTR);
    return rc == 1 && !(p.revents & (POLLERR | POLLNVAL)) ? 0 : -ETIMEDOUT;
}

static int fill_jpeg(struct dev *d, const struct job *j, buffer_handle_t h)
{
    int size = handle_width(h, 0);
    camera3_jpeg_blob_t end;
    struct q10_exif exif;
    char when[32];
    struct tm tm;
    void *p = NULL;
    time_t t = time(NULL);
    long len;
    int rc;

    if (size < 4096)
        return -EINVAL;
    rc = d->gralloc->lock(d->gralloc, h, GRALLOC_USAGE_SW_WRITE_OFTEN, 0, 0, size, 1, &p);
    if (rc != 0 || p == NULL)
        return -EIO;
    localtime_r(&t, &tm);
    strftime(when, sizeof(when), "%Y:%m:%d %H:%M:%S", &tm);
    exif.when = when;
    exif.degrees = q10_get_i32(j->settings, ANDROID_JPEG_ORIENTATION, 0);
    len = q10_to_jpeg(&d->scaler, p, (size_t)size - sizeof(end), q10_get_u8(j->settings, ANDROID_JPEG_QUALITY, 92),
                      &exif);
    if (len > 0) {
        end.jpeg_blob_id = CAMERA3_JPEG_BLOB_ID;
        end.jpeg_size = (uint32_t)len;
        memcpy((uint8_t *)p + size - sizeof(end), &end, sizeof(end));
        ALOGI("frame %u: a JPEG of %ld bytes", j->frame, len);
    }
    d->gralloc->unlock(d->gralloc, h);
    return len > 0 ? 0 : (int)len;
}

static int fill(struct dev *d, const struct job *j, const camera3_stream_buffer_t *b, const struct q10_frame *f)
{
    int w = (int)b->stream->width, h = (int)b->stream->height, crop[4], rc;
    buffer_handle_t handle = *b->buffer;
    struct android_ycbcr yuv;
    struct q10_rect area;
    void *p = NULL;

    q10_get_crop(j->settings, crop);
    area.x = crop[0];
    area.y = crop[1];
    area.w = crop[2];
    area.h = crop[3];
    rc = q10_scaler_set(&d->scaler, f->data, f->stride, Q10_WIDTH, Q10_HEIGHT, q10_shape(area, w, h), w, h);
    if (rc != 0)
        return rc;
    if (b->stream->format == HAL_PIXEL_FORMAT_BLOB)
        return fill_jpeg(d, j, handle);
    if (b->stream->format == HAL_PIXEL_FORMAT_YCbCr_420_888) {
        memset(&yuv, 0, sizeof(yuv));
        if (d->gralloc->lock_ycbcr == NULL ||
            d->gralloc->lock_ycbcr(d->gralloc, handle, GRALLOC_USAGE_SW_WRITE_OFTEN, 0, 0, w, h, &yuv) != 0)
            return -EIO;
        q10_to_yuv420(&d->scaler, yuv.y, (int)yuv.ystride, yuv.cb, yuv.cr, (int)yuv.cstride, (int)yuv.chroma_step);
    } else {
        if (d->gralloc->lock(d->gralloc, handle, GRALLOC_USAGE_SW_WRITE_OFTEN, 0, 0, w, h, &p) != 0 || p == NULL)
            return -EIO;
        q10_to_rgba(&d->scaler, p, handle_width(handle, (w + 31) & ~31) * 4, 0);
    }
    d->gralloc->unlock(d->gralloc, handle);
    return 0;
}

/* ---- to Android ---- */

static void tell_error(struct dev *d, uint32_t frame, camera3_stream_t *stream, int code)
{
    camera3_notify_msg_t m;

    memset(&m, 0, sizeof(m));
    m.type = CAMERA3_MSG_ERROR;
    m.message.error.frame_number = frame;
    m.message.error.error_stream = stream;
    m.message.error.error_code = code;
    d->cb->notify(d->cb, &m);
}

static void hand_back(struct dev *d, struct job *j, const camera_metadata_t *meta)
{
    camera3_capture_result_t r;
    int i;

    for (i = 0; i < j->n; i++) {
        /* a fence nobody waited for goes back with its buffer */
        j->out[i].release_fence = j->waited[i] ? -1 : j->out[i].acquire_fence;
        j->out[i].acquire_fence = -1;
    }
    memset(&r, 0, sizeof(r));
    r.frame_number = j->frame;
    r.result = meta;
    r.partial_result = meta != NULL;
    r.num_output_buffers = (uint32_t)j->n;
    r.output_buffers = j->out;
    d->cb->process_capture_result(d->cb, &r);
}

static void refuse(struct dev *d, struct job *j)
{
    int i;

    tell_error(d, j->frame, NULL, CAMERA3_MSG_ERROR_REQUEST);
    for (i = 0; i < j->n; i++)
        j->out[i].status = CAMERA3_BUFFER_STATUS_ERROR;
    hand_back(d, j, NULL);
}

static int leaving(struct dev *d)
{
    int yes;

    pthread_mutex_lock(&d->lock);
    yes = d->flushing || d->ending;
    pthread_mutex_unlock(&d->lock);
    return yes;
}

static void serve(struct dev *d, struct job *j)
{
    camera3_notify_msg_t m;
    camera_metadata_t *meta;
    struct q10_frame f;
    int i, rc = -EIO, fresh = !d->video.streaming;

    while (!d->broken && !leaving(d)) {
        rc = q10_video_frame(&d->video, &f, FRAME_MS);
        if (rc == 0)
            break;
        fresh = 1;
        if (rc != -EBUSY && ++d->failures < TRIES)
            continue;
        d->broken = 1;
        ALOGE("camera %d gives no picture: %s", d->cam->id, strerror(-rc));
        tell_error(d, 0, NULL, CAMERA3_MSG_ERROR_DEVICE);
    }
    if (rc != 0) {
        refuse(d, j);
        return;
    }
    d->failures = 0;
    if (fresh)
        d->state.frames = 0;

    memset(&m, 0, sizeof(m));
    m.type = CAMERA3_MSG_SHUTTER;
    m.message.shutter.frame_number = j->frame;
    m.message.shutter.timestamp = (uint64_t)f.time_ns;
    d->cb->notify(d->cb, &m);
    for (i = 0; i < j->n; i++) {
        camera3_stream_buffer_t *b = &j->out[i];

        rc = b->acquire_fence < 0 ? 0 : wait_fence(b->acquire_fence);
        if (rc == 0) {
            if (b->acquire_fence >= 0)
                close(b->acquire_fence);
            j->waited[i] = 1;
            rc = fill(d, j, b, &f);
        }
        b->status = rc == 0 ? CAMERA3_BUFFER_STATUS_OK : CAMERA3_BUFFER_STATUS_ERROR;
        if (rc != 0) {
            ALOGE("frame %u: output %ux%u format 0x%x: %s", j->frame, b->stream->width, b->stream->height,
                  b->stream->format, strerror(-rc));
            tell_error(d, j->frame, b->stream, CAMERA3_MSG_ERROR_BUFFER);
        }
    }
    q10_video_give(&d->video, &f);
    meta = q10_result(d->cam, j->settings, &d->state, f.time_ns);
    if (meta == NULL)
        tell_error(d, j->frame, NULL, CAMERA3_MSG_ERROR_RESULT);
    hand_back(d, j, meta);
    if (meta != NULL)
        free_camera_metadata(meta);
}

static void *work(void *arg)
{
    struct dev *d = arg;
    struct job *j;
    int drop;

    pthread_mutex_lock(&d->lock);
    for (;;) {
        while (d->first == NULL && !d->ending)
            pthread_cond_wait(&d->wake, &d->lock);
        j = d->first;
        if (j == NULL)
            break;
        d->first = j->next;
        if (d->first == NULL)
            d->last = &d->first;
        drop = d->flushing || d->ending;
        pthread_mutex_unlock(&d->lock);
        if (drop)
            refuse(d, j);
        else
            serve(d, j);
        free_camera_metadata(j->settings);
        free(j);
        pthread_mutex_lock(&d->lock);
        d->under_way--;
        pthread_cond_broadcast(&d->wake);
    }
    pthread_mutex_unlock(&d->lock);
    q10_video_stop(&d->video);
    return NULL;
}

/* ---- from Android ---- */

static struct dev *of(const camera3_device_t *base)
{
    return (struct dev *)base;
}

static int op_initialize(const camera3_device_t *base, const camera3_callback_ops_t *cb)
{
    of(base)->cb = cb;
    return 0;
}

static int op_flush(const camera3_device_t *base)
{
    struct dev *d = of(base);

    pthread_mutex_lock(&d->lock);
    d->flushing = 1;
    while (d->under_way > 0)
        pthread_cond_wait(&d->wake, &d->lock);
    d->flushing = 0;
    pthread_mutex_unlock(&d->lock);
    return 0;
}

static int op_configure(const camera3_device_t *base, camera3_stream_configuration_t *list)
{
    struct dev *d = of(base);
    int pictures = 0, jpegs = 0;
    uint32_t i;

    if (list == NULL || list->num_streams < 1 || list->streams == NULL ||
        list->operation_mode != CAMERA3_STREAM_CONFIGURATION_NORMAL_MODE)
        return -EINVAL;
    for (i = 0; i < list->num_streams; i++) {
        const camera3_stream_t *s = list->streams[i];
        int jpeg = s->format == HAL_PIXEL_FORMAT_BLOB;
        /* RGBA: a stream of an earlier configuration, already changed below */
        int known = jpeg || s->format == HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED ||
                    s->format == HAL_PIXEL_FORMAT_RGBA_8888 ||
                    (s->format == HAL_PIXEL_FORMAT_YCbCr_420_888 && d->cam->yuv);

        if (s->stream_type != CAMERA3_STREAM_OUTPUT || s->rotation != CAMERA3_STREAM_ROTATION_0 || !known ||
            !q10_has_size(jpeg, (int)s->width, (int)s->height)) {
            ALOGE("not offered: stream type %d, %ux%u, format 0x%x, rotation %d", s->stream_type, s->width, s->height,
                  s->format, s->rotation);
            return -EINVAL;
        }
        *(jpeg ? &jpegs : &pictures) += 1;
    }
    if (pictures > 3 || jpegs > 1) {
        ALOGE("%d pictures and %d JPEG at once: at most 3 and 1", pictures, jpegs);
        return -EINVAL;
    }
    op_flush(base);
    for (i = 0; i < list->num_streams; i++) {
        camera3_stream_t *s = list->streams[i];

        if (s->format == HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED)
            s->format = HAL_PIXEL_FORMAT_RGBA_8888;
        s->usage = GRALLOC_USAGE_SW_WRITE_OFTEN;
        s->max_buffers = Q10_DEPTH;
        ALOGI("output %ux%u, format 0x%x", s->width, s->height, s->format);
    }
    d->configured = 1;
    return 0;
}

static const camera_metadata_t *op_template(const camera3_device_t *base, int type)
{
    struct dev *d = of(base);

    if (type < 1 || type >= CAMERA3_TEMPLATE_COUNT)
        return NULL;
    if (d->templates[type] == NULL)
        d->templates[type] = q10_template(d->cam, type);
    return d->templates[type];
}

static int op_request(const camera3_device_t *base, camera3_capture_request_t *r)
{
    struct dev *d = of(base);
    struct job *j;
    uint32_t i;

    if (!d->configured || r == NULL || r->input_buffer != NULL || r->num_output_buffers < 1 ||
        r->num_output_buffers > Q10_MAX_OUTPUTS)
        return -EINVAL;
    if (r->settings != NULL) {
        camera_metadata_t *copy = clone_camera_metadata(r->settings);

        if (copy == NULL)
            return -ENOMEM;
        if (d->settings != NULL)
            free_camera_metadata(d->settings);
        d->settings = copy;
    }
    if (d->settings == NULL)
        return -EINVAL;
    j = calloc(1, sizeof(*j));
    if (j != NULL)
        j->settings = clone_camera_metadata(d->settings);
    if (j == NULL || j->settings == NULL) {
        free(j);
        return -ENOMEM;
    }
    j->frame = r->frame_number;
    j->n = (int)r->num_output_buffers;
    for (i = 0; i < r->num_output_buffers; i++)
        j->out[i] = r->output_buffers[i];

    pthread_mutex_lock(&d->lock);
    while (d->under_way >= Q10_DEPTH)
        pthread_cond_wait(&d->wake, &d->lock);
    *d->last = j;
    d->last = &j->next;
    d->under_way++;
    pthread_cond_broadcast(&d->wake);
    pthread_mutex_unlock(&d->lock);
    return 0;
}

static void op_dump(const camera3_device_t *base, int fd)
{
    struct dev *d = of(base);

    dprintf(fd, "camera.q10: camera %d, %s, %s\n", d->cam->id, d->cam->path,
            d->broken ? "gives no picture" : d->video.streaming ? "runs" : "is off");
}

static int op_close(hw_device_t *hw)
{
    struct dev *d = (struct dev *)hw;
    int i;

    pthread_mutex_lock(&d->lock);
    d->ending = 1;
    pthread_cond_broadcast(&d->wake);
    pthread_mutex_unlock(&d->lock);
    pthread_join(d->thread, NULL);
    q10_video_close(&d->video);
    for (i = 0; i < CAMERA3_TEMPLATE_COUNT; i++)
        if (d->templates[i] != NULL)
            free_camera_metadata(d->templates[i]);
    if (d->settings != NULL)
        free_camera_metadata(d->settings);
    ALOGI("camera %d closed", d->cam->id);
    d->closed(d->cam);
    pthread_cond_destroy(&d->wake);
    pthread_mutex_destroy(&d->lock);
    free(d);
    return 0;
}

static camera3_device_ops_t k_ops = {
    .initialize = op_initialize,
    .configure_streams = op_configure,
    .construct_default_request_settings = op_template,
    .process_capture_request = op_request,
    .dump = op_dump,
    .flush = op_flush,
};

int q10_device_open(struct q10_camera *cam, const hw_module_t *module, hw_device_t **device,
                    void (*closed)(struct q10_camera *))
{
    const hw_module_t *gralloc = NULL;
    struct dev *d;
    int rc;

    if (hw_get_module(GRALLOC_HARDWARE_MODULE_ID, &gralloc) != 0)
        return -ENODEV;
    d = calloc(1, sizeof(*d));
    if (d == NULL)
        return -ENOMEM;
    rc = q10_video_open(&d->video, cam->path);
    if (rc != 0) {
        free(d);
        return rc;
    }
    d->base.common.tag = HARDWARE_DEVICE_TAG;
    d->base.common.version = CAMERA_DEVICE_API_VERSION_3_3;
    d->base.common.module = (hw_module_t *)module;
    d->base.common.close = op_close;
    d->base.ops = &k_ops;
    d->cam = cam;
    d->closed = closed;
    d->gralloc = (const gralloc_module_t *)gralloc;
    d->last = &d->first;
    d->state.af_mode = -1;
    pthread_mutex_init(&d->lock, NULL);
    pthread_cond_init(&d->wake, NULL);
    rc = -pthread_create(&d->thread, NULL, work, d);
    if (rc != 0) {
        q10_video_close(&d->video);
        free(d);
        return rc;
    }
    *device = &d->base.common;
    ALOGI("camera %d open: %s", cam->id, cam->path);
    return 0;
}
