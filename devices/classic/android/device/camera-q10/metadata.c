// SPDX-License-Identifier: Apache-2.0
// Copyright The bb2droid Authors

/*
 * BlackBerry Q10: what camera.q10 tells Android about its cameras, and about each frame.
 *
 * Level LEGACY. The camera processor does exposure, white balance and focus by itself and the kernel offers no control
 * over them, so none is offered here: exposure compensation 0, no regions, no locks, no manual anything. The states in
 * the results are therefore not measured. Exposure and white balance count as settled after Q10_SETTLE frames, and a
 * focus scan counts as finished, with success, after Q10_SCAN frames; apps wait for these states before they take a
 * picture. The focal length, aperture and sensor size are nominal values; apps work out angles of view from them.
 */
#include <string.h>

#include <log/log.h>
#include <system/graphics.h>

#include "q10_camera.h"

#define N(a) (sizeof(a) / sizeof((a)[0]))
#define Q10_SETTLE 6
#define Q10_SCAN 8

/* No size is larger than the camera's picture in either direction. */
static const struct q10_size k_sizes[] = {
    {1024, 768}, {1024, 576}, {960, 720}, {800, 600}, {800, 480}, {768, 768}, {720, 720}, {720, 480},
    {640, 480}, {640, 360}, {480, 480}, {352, 288}, {320, 240}, {176, 144},
};
static const struct q10_size k_jpeg_sizes[] = {
    {1024, 768}, {1024, 576}, {768, 768}, {640, 480}, {320, 240},
};

int q10_has_size(int jpeg, int w, int h)
{
    const struct q10_size *s = jpeg ? k_jpeg_sizes : k_sizes;
    size_t i, n = jpeg ? N(k_jpeg_sizes) : N(k_sizes);

    for (i = 0; i < n; i++)
        if (s[i].w == w && s[i].h == h)
            return 1;
    return 0;
}

/* ---- a growing set of entries ---- */

struct book {
    camera_metadata_t *m;
    int32_t tags[80];
    size_t n;
    int bad;
};

static void put(struct book *b, uint32_t tag, const void *data, size_t count)
{
    if (b->bad)
        return;
    if (b->n == N(b->tags) || add_camera_metadata_entry(b->m, tag, data, count) != 0) {
        ALOGE("no room for %s", get_camera_metadata_tag_name(tag));
        b->bad = 1;
        return;
    }
    b->tags[b->n++] = (int32_t)tag;
}

#define PUT(b, tag, type, ...) do { \
        const type v_[] = {__VA_ARGS__}; \
        put(b, tag, v_, N(v_)); \
    } while (0)
#define BYTES(b, tag, ...) PUT(b, tag, uint8_t, __VA_ARGS__)
#define INTS(b, tag, ...) PUT(b, tag, int32_t, __VA_ARGS__)
#define FLOATS(b, tag, ...) PUT(b, tag, float, __VA_ARGS__)

static camera_metadata_t *close_book(struct book *b)
{
    if (b->bad) {
        free_camera_metadata(b->m);
        return NULL;
    }
    sort_camera_metadata(b->m);
    return b->m;
}

/* What a request can say: all of it comes back in the result as it came. */
static const int32_t k_request_keys[] = {
    ANDROID_COLOR_CORRECTION_ABERRATION_MODE, ANDROID_CONTROL_AE_ANTIBANDING_MODE,
    ANDROID_CONTROL_AE_EXPOSURE_COMPENSATION, ANDROID_CONTROL_AE_LOCK, ANDROID_CONTROL_AE_MODE,
    ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER, ANDROID_CONTROL_AE_TARGET_FPS_RANGE, ANDROID_CONTROL_AF_MODE,
    ANDROID_CONTROL_AF_TRIGGER, ANDROID_CONTROL_AWB_LOCK, ANDROID_CONTROL_AWB_MODE, ANDROID_CONTROL_CAPTURE_INTENT,
    ANDROID_CONTROL_EFFECT_MODE, ANDROID_CONTROL_MODE, ANDROID_CONTROL_SCENE_MODE,
    ANDROID_CONTROL_VIDEO_STABILIZATION_MODE, ANDROID_FLASH_MODE, ANDROID_JPEG_ORIENTATION, ANDROID_JPEG_QUALITY,
    ANDROID_JPEG_THUMBNAIL_QUALITY, ANDROID_JPEG_THUMBNAIL_SIZE, ANDROID_LENS_FOCAL_LENGTH,
    ANDROID_NOISE_REDUCTION_MODE, ANDROID_REQUEST_ID, ANDROID_SCALER_CROP_REGION, ANDROID_STATISTICS_FACE_DETECT_MODE,
};
/* What a result adds. */
static const int32_t k_added_keys[] = {
    ANDROID_CONTROL_AE_STATE, ANDROID_CONTROL_AF_STATE, ANDROID_CONTROL_AWB_STATE, ANDROID_FLASH_STATE,
    ANDROID_LENS_STATE, ANDROID_REQUEST_PIPELINE_DEPTH, ANDROID_SENSOR_TIMESTAMP, ANDROID_STATISTICS_SCENE_FLICKER,
};

/* ---- the characteristics ---- */

static void put_streams(struct book *b, int yuv)
{
    static const int32_t formats[] = {HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED, HAL_PIXEL_FORMAT_YCbCr_420_888,
                                      HAL_PIXEL_FORMAT_BLOB};
    int32_t map[3 * N(k_sizes)][4];
    int64_t least[3 * N(k_sizes)][4], stall[3 * N(k_sizes)][4];
    size_t f, i, n = 0;

    for (f = 0; f < N(formats); f++) {
        int jpeg = formats[f] == HAL_PIXEL_FORMAT_BLOB;
        const struct q10_size *s = jpeg ? k_jpeg_sizes : k_sizes;

        if (formats[f] == HAL_PIXEL_FORMAT_YCbCr_420_888 && !yuv)
            continue;
        for (i = 0; i < (jpeg ? N(k_jpeg_sizes) : N(k_sizes)); i++, n++) {
            map[n][0] = formats[f];
            map[n][1] = s[i].w;
            map[n][2] = s[i].h;
            map[n][3] = ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS_OUTPUT;
            least[n][0] = stall[n][0] = formats[f];
            least[n][1] = stall[n][1] = s[i].w;
            least[n][2] = stall[n][2] = s[i].h;
            least[n][3] = 33333333;
            stall[n][3] = jpeg ? 100000000 : 0;
        }
    }
    put(b, ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS, map, 4 * n);
    put(b, ANDROID_SCALER_AVAILABLE_MIN_FRAME_DURATIONS, least, 4 * n);
    put(b, ANDROID_SCALER_AVAILABLE_STALL_DURATIONS, stall, 4 * n);
}

camera_metadata_t *q10_about(const struct q10_camera *cam)
{
    static const camera_metadata_rational_t step[] = {{1, 1}};
    static const int64_t longest[] = {1000000000};
    int32_t keys[N(k_request_keys) + N(k_added_keys)];
    struct book b = {allocate_camera_metadata(80, 8192), {0}, 0, 0};

    if (b.m == NULL)
        return NULL;
    BYTES(&b, ANDROID_INFO_SUPPORTED_HARDWARE_LEVEL, ANDROID_INFO_SUPPORTED_HARDWARE_LEVEL_LEGACY);
    BYTES(&b, ANDROID_REQUEST_AVAILABLE_CAPABILITIES, ANDROID_REQUEST_AVAILABLE_CAPABILITIES_BACKWARD_COMPATIBLE);
    BYTES(&b, ANDROID_LENS_FACING, cam->front ? ANDROID_LENS_FACING_FRONT : ANDROID_LENS_FACING_BACK);
    INTS(&b, ANDROID_SENSOR_ORIENTATION, 0);

    /* the picture */
    INTS(&b, ANDROID_SENSOR_INFO_ACTIVE_ARRAY_SIZE, 0, 0, Q10_WIDTH, Q10_HEIGHT);
    INTS(&b, ANDROID_SENSOR_INFO_PIXEL_ARRAY_SIZE, Q10_WIDTH, Q10_HEIGHT);
    if (cam->front)
        FLOATS(&b, ANDROID_SENSOR_INFO_PHYSICAL_SIZE, 2.8f, 2.1f);
    else
        FLOATS(&b, ANDROID_SENSOR_INFO_PHYSICAL_SIZE, 4.5f, 3.4f);
    put(&b, ANDROID_SENSOR_INFO_MAX_FRAME_DURATION, longest, 1);
    BYTES(&b, ANDROID_SENSOR_INFO_TIMESTAMP_SOURCE, ANDROID_SENSOR_INFO_TIMESTAMP_SOURCE_UNKNOWN);
    INTS(&b, ANDROID_SENSOR_AVAILABLE_TEST_PATTERN_MODES, ANDROID_SENSOR_TEST_PATTERN_MODE_OFF);
    put_streams(&b, cam->yuv);
    FLOATS(&b, ANDROID_SCALER_AVAILABLE_MAX_DIGITAL_ZOOM, 4.0f);
    BYTES(&b, ANDROID_SCALER_CROPPING_TYPE, ANDROID_SCALER_CROPPING_TYPE_CENTER_ONLY);
    INTS(&b, ANDROID_REQUEST_MAX_NUM_OUTPUT_STREAMS, 0, 3, 1);
    BYTES(&b, ANDROID_REQUEST_PIPELINE_MAX_DEPTH, Q10_DEPTH);
    INTS(&b, ANDROID_REQUEST_PARTIAL_RESULT_COUNT, 1);
    INTS(&b, ANDROID_SYNC_MAX_LATENCY, ANDROID_SYNC_MAX_LATENCY_UNKNOWN);
    INTS(&b, ANDROID_JPEG_MAX_SIZE, Q10_JPEG_MAX);
    /* the list needs a size beside "none"; the pictures carry no thumbnail */
    INTS(&b, ANDROID_JPEG_AVAILABLE_THUMBNAIL_SIZES, 0, 0, 160, 120);

    /* the lens */
    FLOATS(&b, ANDROID_LENS_INFO_AVAILABLE_FOCAL_LENGTHS, cam->front ? 2.8f : 3.7f);
    FLOATS(&b, ANDROID_LENS_INFO_AVAILABLE_APERTURES, cam->front ? 2.8f : 2.2f);
    FLOATS(&b, ANDROID_LENS_INFO_AVAILABLE_FILTER_DENSITIES, 0.0f);
    FLOATS(&b, ANDROID_LENS_INFO_HYPERFOCAL_DISTANCE, cam->front ? 0.0f : 0.5f);
    FLOATS(&b, ANDROID_LENS_INFO_MINIMUM_FOCUS_DISTANCE, cam->front ? 0.0f : 10.0f);
    BYTES(&b, ANDROID_LENS_INFO_FOCUS_DISTANCE_CALIBRATION, ANDROID_LENS_INFO_FOCUS_DISTANCE_CALIBRATION_UNCALIBRATED);
    BYTES(&b, ANDROID_LENS_INFO_AVAILABLE_OPTICAL_STABILIZATION, ANDROID_LENS_OPTICAL_STABILIZATION_MODE_OFF);
    if (cam->front)
        BYTES(&b, ANDROID_CONTROL_AF_AVAILABLE_MODES, ANDROID_CONTROL_AF_MODE_OFF);
    else
        BYTES(&b, ANDROID_CONTROL_AF_AVAILABLE_MODES, ANDROID_CONTROL_AF_MODE_OFF, ANDROID_CONTROL_AF_MODE_AUTO,
              ANDROID_CONTROL_AF_MODE_CONTINUOUS_VIDEO, ANDROID_CONTROL_AF_MODE_CONTINUOUS_PICTURE);

    /* what the processor does by itself */
    BYTES(&b, ANDROID_CONTROL_AVAILABLE_MODES, ANDROID_CONTROL_MODE_AUTO);
    BYTES(&b, ANDROID_CONTROL_AE_AVAILABLE_MODES, ANDROID_CONTROL_AE_MODE_ON);
    BYTES(&b, ANDROID_CONTROL_AE_AVAILABLE_ANTIBANDING_MODES, ANDROID_CONTROL_AE_ANTIBANDING_MODE_AUTO);
    INTS(&b, ANDROID_CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES, 15, 30, 30, 30);
    INTS(&b, ANDROID_CONTROL_AE_COMPENSATION_RANGE, 0, 0);
    put(&b, ANDROID_CONTROL_AE_COMPENSATION_STEP, step, 1);
    BYTES(&b, ANDROID_CONTROL_AE_LOCK_AVAILABLE, ANDROID_CONTROL_AE_LOCK_AVAILABLE_FALSE);
    BYTES(&b, ANDROID_CONTROL_AWB_AVAILABLE_MODES, ANDROID_CONTROL_AWB_MODE_AUTO);
    BYTES(&b, ANDROID_CONTROL_AWB_LOCK_AVAILABLE, ANDROID_CONTROL_AWB_LOCK_AVAILABLE_FALSE);
    INTS(&b, ANDROID_CONTROL_MAX_REGIONS, 0, 0, 0);
    BYTES(&b, ANDROID_CONTROL_AVAILABLE_EFFECTS, ANDROID_CONTROL_EFFECT_MODE_OFF);
    BYTES(&b, ANDROID_CONTROL_AVAILABLE_SCENE_MODES, ANDROID_CONTROL_SCENE_MODE_DISABLED);
    BYTES(&b, ANDROID_CONTROL_AVAILABLE_VIDEO_STABILIZATION_MODES, ANDROID_CONTROL_VIDEO_STABILIZATION_MODE_OFF);
    BYTES(&b, ANDROID_COLOR_CORRECTION_AVAILABLE_ABERRATION_MODES, ANDROID_COLOR_CORRECTION_ABERRATION_MODE_FAST);
    BYTES(&b, ANDROID_NOISE_REDUCTION_AVAILABLE_NOISE_REDUCTION_MODES, ANDROID_NOISE_REDUCTION_MODE_FAST);
    BYTES(&b, ANDROID_FLASH_INFO_AVAILABLE, ANDROID_FLASH_INFO_AVAILABLE_FALSE);
    BYTES(&b, ANDROID_STATISTICS_INFO_AVAILABLE_FACE_DETECT_MODES, ANDROID_STATISTICS_FACE_DETECT_MODE_OFF);
    INTS(&b, ANDROID_STATISTICS_INFO_MAX_FACE_COUNT, 0);

    /* the lists of keys, the list of these keys last */
    put(&b, ANDROID_REQUEST_AVAILABLE_REQUEST_KEYS, k_request_keys, N(k_request_keys));
    memcpy(keys, k_request_keys, sizeof(k_request_keys));
    memcpy(keys + N(k_request_keys), k_added_keys, sizeof(k_added_keys));
    put(&b, ANDROID_REQUEST_AVAILABLE_RESULT_KEYS, keys, N(keys));
    put(&b, ANDROID_REQUEST_AVAILABLE_CHARACTERISTICS_KEYS, b.tags, b.n);
    return close_book(&b);
}

/* ---- the settings an app starts from ---- */

camera_metadata_t *q10_template(const struct q10_camera *cam, int type)
{
    static const uint8_t intents[] = {
        [CAMERA3_TEMPLATE_PREVIEW] = ANDROID_CONTROL_CAPTURE_INTENT_PREVIEW,
        [CAMERA3_TEMPLATE_STILL_CAPTURE] = ANDROID_CONTROL_CAPTURE_INTENT_STILL_CAPTURE,
        [CAMERA3_TEMPLATE_VIDEO_RECORD] = ANDROID_CONTROL_CAPTURE_INTENT_VIDEO_RECORD,
        [CAMERA3_TEMPLATE_VIDEO_SNAPSHOT] = ANDROID_CONTROL_CAPTURE_INTENT_VIDEO_SNAPSHOT,
    };
    int video = type == CAMERA3_TEMPLATE_VIDEO_RECORD || type == CAMERA3_TEMPLATE_VIDEO_SNAPSHOT;
    struct book b = {NULL, {0}, 0, 0};

    if (type < CAMERA3_TEMPLATE_PREVIEW || type > CAMERA3_TEMPLATE_VIDEO_SNAPSHOT)
        return NULL;            /* zero shutter lag and manual need what this camera has not */
    b.m = allocate_camera_metadata(40, 512);
    if (b.m == NULL)
        return NULL;
    BYTES(&b, ANDROID_CONTROL_CAPTURE_INTENT, intents[type]);
    BYTES(&b, ANDROID_CONTROL_MODE, ANDROID_CONTROL_MODE_AUTO);
    BYTES(&b, ANDROID_CONTROL_AE_MODE, ANDROID_CONTROL_AE_MODE_ON);
    BYTES(&b, ANDROID_CONTROL_AE_LOCK, ANDROID_CONTROL_AE_LOCK_OFF);
    BYTES(&b, ANDROID_CONTROL_AE_ANTIBANDING_MODE, ANDROID_CONTROL_AE_ANTIBANDING_MODE_AUTO);
    BYTES(&b, ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER, ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER_IDLE);
    INTS(&b, ANDROID_CONTROL_AE_EXPOSURE_COMPENSATION, 0);
    INTS(&b, ANDROID_CONTROL_AE_TARGET_FPS_RANGE, video ? 30 : 15, 30);
    BYTES(&b, ANDROID_CONTROL_AF_MODE, cam->front ? ANDROID_CONTROL_AF_MODE_OFF
                                       : video ? ANDROID_CONTROL_AF_MODE_CONTINUOUS_VIDEO
                                               : ANDROID_CONTROL_AF_MODE_CONTINUOUS_PICTURE);
    BYTES(&b, ANDROID_CONTROL_AF_TRIGGER, ANDROID_CONTROL_AF_TRIGGER_IDLE);
    BYTES(&b, ANDROID_CONTROL_AWB_MODE, ANDROID_CONTROL_AWB_MODE_AUTO);
    BYTES(&b, ANDROID_CONTROL_AWB_LOCK, ANDROID_CONTROL_AWB_LOCK_OFF);
    BYTES(&b, ANDROID_CONTROL_EFFECT_MODE, ANDROID_CONTROL_EFFECT_MODE_OFF);
    BYTES(&b, ANDROID_CONTROL_SCENE_MODE, ANDROID_CONTROL_SCENE_MODE_DISABLED);
    BYTES(&b, ANDROID_CONTROL_VIDEO_STABILIZATION_MODE, ANDROID_CONTROL_VIDEO_STABILIZATION_MODE_OFF);
    BYTES(&b, ANDROID_COLOR_CORRECTION_ABERRATION_MODE, ANDROID_COLOR_CORRECTION_ABERRATION_MODE_FAST);
    BYTES(&b, ANDROID_NOISE_REDUCTION_MODE, ANDROID_NOISE_REDUCTION_MODE_FAST);
    BYTES(&b, ANDROID_FLASH_MODE, ANDROID_FLASH_MODE_OFF);
    BYTES(&b, ANDROID_STATISTICS_FACE_DETECT_MODE, ANDROID_STATISTICS_FACE_DETECT_MODE_OFF);
    FLOATS(&b, ANDROID_LENS_FOCAL_LENGTH, cam->front ? 2.8f : 3.7f);
    INTS(&b, ANDROID_SCALER_CROP_REGION, 0, 0, Q10_WIDTH, Q10_HEIGHT);
    INTS(&b, ANDROID_JPEG_ORIENTATION, 0);
    BYTES(&b, ANDROID_JPEG_QUALITY, 92);
    BYTES(&b, ANDROID_JPEG_THUMBNAIL_QUALITY, 85);
    INTS(&b, ANDROID_JPEG_THUMBNAIL_SIZE, 0, 0);
    INTS(&b, ANDROID_REQUEST_ID, 0);
    return close_book(&b);
}

/* ---- requests and results ---- */

uint8_t q10_get_u8(const camera_metadata_t *m, uint32_t tag, uint8_t otherwise)
{
    camera_metadata_ro_entry_t e;

    return find_camera_metadata_ro_entry(m, tag, &e) == 0 && e.count > 0 ? e.data.u8[0] : otherwise;
}

int32_t q10_get_i32(const camera_metadata_t *m, uint32_t tag, int32_t otherwise)
{
    camera_metadata_ro_entry_t e;

    return find_camera_metadata_ro_entry(m, tag, &e) == 0 && e.count > 0 ? e.data.i32[0] : otherwise;
}

void q10_get_crop(const camera_metadata_t *m, int c[4])
{
    camera_metadata_ro_entry_t e;
    int i;

    c[0] = c[1] = 0;
    c[2] = Q10_WIDTH;
    c[3] = Q10_HEIGHT;
    if (find_camera_metadata_ro_entry(m, ANDROID_SCALER_CROP_REGION, &e) != 0 || e.count != 4)
        return;
    if (e.data.i32[2] < Q10_WIDTH / 8 || e.data.i32[3] < Q10_HEIGHT / 8 || e.data.i32[2] > Q10_WIDTH ||
        e.data.i32[3] > Q10_HEIGHT || e.data.i32[0] < 0 || e.data.i32[1] < 0 ||
        e.data.i32[0] > Q10_WIDTH - e.data.i32[2] || e.data.i32[1] > Q10_HEIGHT - e.data.i32[3])
        return;
    for (i = 0; i < 4; i++)
        c[i] = e.data.i32[i];
    c[0] &= ~1;
    c[2] &= ~1;
}

static void focus(struct q10_state *s, const camera_metadata_t *settings)
{
    int mode = q10_get_u8(settings, ANDROID_CONTROL_AF_MODE, ANDROID_CONTROL_AF_MODE_OFF);
    int trigger = q10_get_u8(settings, ANDROID_CONTROL_AF_TRIGGER, ANDROID_CONTROL_AF_TRIGGER_IDLE);
    int continuous = mode == ANDROID_CONTROL_AF_MODE_CONTINUOUS_PICTURE ||
                     mode == ANDROID_CONTROL_AF_MODE_CONTINUOUS_VIDEO;

    if (mode != s->af_mode || trigger == ANDROID_CONTROL_AF_TRIGGER_CANCEL) {
        s->af_mode = mode;
        s->af = continuous ? ANDROID_CONTROL_AF_STATE_PASSIVE_SCAN : ANDROID_CONTROL_AF_STATE_INACTIVE;
        s->af_wait = Q10_SCAN;
    }
    if (mode == ANDROID_CONTROL_AF_MODE_OFF)
        return;
    if (trigger == ANDROID_CONTROL_AF_TRIGGER_START) {
        if (continuous && s->af == ANDROID_CONTROL_AF_STATE_PASSIVE_FOCUSED) {
            s->af = ANDROID_CONTROL_AF_STATE_FOCUSED_LOCKED;
        } else if (s->af != ANDROID_CONTROL_AF_STATE_FOCUSED_LOCKED) {
            s->af = ANDROID_CONTROL_AF_STATE_ACTIVE_SCAN;
            s->af_wait = Q10_SCAN;
        }
        return;
    }
    if (s->af_wait > 0 && --s->af_wait > 0)
        return;
    if (s->af == ANDROID_CONTROL_AF_STATE_ACTIVE_SCAN)
        s->af = ANDROID_CONTROL_AF_STATE_FOCUSED_LOCKED;
    else if (s->af == ANDROID_CONTROL_AF_STATE_PASSIVE_SCAN)
        s->af = ANDROID_CONTROL_AF_STATE_PASSIVE_FOCUSED;
}

static int set(camera_metadata_t *m, uint32_t tag, const void *data, size_t count)
{
    camera_metadata_entry_t e;

    if (find_camera_metadata_entry(m, tag, &e) == 0)
        return update_camera_metadata_entry(m, e.index, data, count, NULL);
    return add_camera_metadata_entry(m, tag, data, count);
}

camera_metadata_t *q10_result(const struct q10_camera *cam, const camera_metadata_t *settings, struct q10_state *s,
                              int64_t time_ns)
{
    camera_metadata_t *m = allocate_camera_metadata(get_camera_metadata_entry_count(settings) + 16,
                                                    get_camera_metadata_data_count(settings) + 256);
    uint8_t ae, awb, af, flash = ANDROID_FLASH_STATE_UNAVAILABLE, lens = ANDROID_LENS_STATE_STATIONARY;
    uint8_t depth = Q10_DEPTH, flicker = ANDROID_STATISTICS_SCENE_FLICKER_NONE;
    int bad;

    if (m == NULL)
        return NULL;
    bad = append_camera_metadata(m, settings);
    focus(s, settings);
    if (s->frames < Q10_SETTLE)
        s->frames++;
    ae = s->frames < Q10_SETTLE ? ANDROID_CONTROL_AE_STATE_SEARCHING : ANDROID_CONTROL_AE_STATE_CONVERGED;
    awb = s->frames < Q10_SETTLE ? ANDROID_CONTROL_AWB_STATE_SEARCHING : ANDROID_CONTROL_AWB_STATE_CONVERGED;
    af = cam->front ? ANDROID_CONTROL_AF_STATE_INACTIVE : (uint8_t)s->af;
    bad |= set(m, ANDROID_CONTROL_AE_STATE, &ae, 1);
    bad |= set(m, ANDROID_CONTROL_AF_STATE, &af, 1);
    bad |= set(m, ANDROID_CONTROL_AWB_STATE, &awb, 1);
    bad |= set(m, ANDROID_FLASH_STATE, &flash, 1);
    bad |= set(m, ANDROID_LENS_STATE, &lens, 1);
    bad |= set(m, ANDROID_REQUEST_PIPELINE_DEPTH, &depth, 1);
    bad |= set(m, ANDROID_SENSOR_TIMESTAMP, &time_ns, 1);
    bad |= set(m, ANDROID_STATISTICS_SCENE_FLICKER, &flicker, 1);
    if (bad) {
        free_camera_metadata(m);
        return NULL;
    }
    sort_camera_metadata(m);
    return m;
}
