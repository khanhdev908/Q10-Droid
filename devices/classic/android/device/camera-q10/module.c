// SPDX-License-Identifier: Apache-2.0
// Copyright The bb2droid Authors

/*
 * BlackBerry Q10: camera.q10, the camera HAL module for the Q10's two cameras.
 *
 * Camera "0" is the rear one (V4L2 card q10-rear), "1" the front one (q10-front): kernel patch 0118, q20_cam=q10 on the
 * kernel command line. Without them the module offers no camera. Both hang on one camera processor, so each names the
 * other as conflicting and the camera service closes one before it opens the other.
 *
 * This version: the processor's 1024x768 preview for everything, pictures included. No flash and no torch.
 *
 * Loaded by android.hardware.camera.provider@2.4-service through hw_get_module("camera"). Module API 2.4, device API
 * 3.3. Log tag camera.q10 (logcat -s camera.q10).
 */
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include <hardware/camera_common.h>
#include <hardware/gralloc.h>
#include <hardware/hardware.h>
#include <log/log.h>

#include "q10_camera.h"

static struct q10_camera g_cams[2];
static int g_count;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct q10_camera *g_open;       /* the one that is in use */

static void look(void)
{
    static const char *const cards[] = {"q10-rear", "q10-front"};
    const hw_module_t *gralloc = NULL;
    int i, yuv = hw_get_module(GRALLOC_HARDWARE_MODULE_ID, &gralloc) == 0 &&
                 ((const gralloc_module_t *)gralloc)->lock_ycbcr != NULL;

    for (i = 0; i < 2; i++) {
        struct q10_camera *c = &g_cams[g_count];

        c->id = g_count;
        c->front = i;
        c->yuv = yuv;
        if (q10_video_find(cards[i], c->path, sizeof(c->path)) != 0) {
            ALOGE("no %s (q20_cam=q10 on the kernel command line, kernel patch 0118?)", cards[i]);
            continue;
        }
        c->about = q10_about(c);
        if (c->about == NULL)
            continue;
        ALOGI("camera %d: %s at %s", c->id, cards[i], c->path);
        g_count++;
    }
}

static int count(void)
{
    pthread_once(&g_once, look);
    return g_count;
}

static int get_info(int id, struct camera_info *info)
{
    static char ids[2][2] = {"0", "1"};
    static char *others[2][1] = {{ids[1]}, {ids[0]}};

    if (id < 0 || id >= count() || info == NULL)
        return -EINVAL;
    memset(info, 0, sizeof(*info));
    info->facing = g_cams[id].front ? CAMERA_FACING_FRONT : CAMERA_FACING_BACK;
    info->orientation = 0;
    info->device_version = CAMERA_DEVICE_API_VERSION_3_3;
    info->static_camera_characteristics = g_cams[id].about;
    info->resource_cost = 100;
    if (g_count == 2) {
        info->conflicting_devices = others[id];
        info->conflicting_devices_length = 1;
    }
    return 0;
}

static int set_callbacks(const camera_module_callbacks_t *callbacks)
{
    (void)callbacks;                    /* for torches and cameras that come and go */
    return 0;
}

/* Never called: no camera has a flash. -ENOSYS would not reach apps as an error they catch. */
static int set_torch(const char *id, bool on)
{
    (void)id;
    (void)on;
    return -EINVAL;
}

static int init(void)
{
    count();
    return 0;
}

static void closed(struct q10_camera *cam)
{
    pthread_mutex_lock(&g_lock);
    if (g_open == cam)
        g_open = NULL;
    pthread_mutex_unlock(&g_lock);
}

static int open_camera(const hw_module_t *module, const char *name, hw_device_t **device)
{
    int id, rc;

    if (name == NULL || device == NULL || name[0] < '0' || name[0] > '1' || name[1] != '\0')
        return -EINVAL;
    id = name[0] - '0';
    if (id >= count())
        return -EINVAL;
    pthread_mutex_lock(&g_lock);
    if (g_open != NULL) {
        rc = g_open == &g_cams[id] ? -EBUSY : -EUSERS;
    } else {
        rc = q10_device_open(&g_cams[id], module, device, closed);
        if (rc == 0)
            g_open = &g_cams[id];
    }
    pthread_mutex_unlock(&g_lock);
    if (rc != 0)
        ALOGE("camera %d does not open: %s", id, strerror(-rc));
    return rc;
}

static struct hw_module_methods_t k_methods = {
    .open = open_camera,
};

camera_module_t HAL_MODULE_INFO_SYM __attribute__((visibility("default"))) = {
    .common = {
        .tag = HARDWARE_MODULE_TAG,
        .module_api_version = CAMERA_MODULE_API_VERSION_2_4,
        .hal_api_version = HARDWARE_HAL_API_VERSION,
        .id = CAMERA_HARDWARE_MODULE_ID,
        .name = "BlackBerry Q10 cameras",
        .author = "The bb2droid Authors",
        .methods = &k_methods,
    },
    .get_number_of_cameras = count,
    .get_camera_info = get_info,
    .set_callbacks = set_callbacks,
    .set_torch_mode = set_torch,
    .init = init,
};
