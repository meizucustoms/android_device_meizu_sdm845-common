/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 *
 * Legacy sensors sub-HAL exposing the finger-on-sensor event of the
 * Meizu touch firmware as "org.lineageos.sensor.udfps", so SystemUI can
 * wake up the under-display fingerprint sensor while the screen is off.
 * Based on hardware/xiaomi/sensors/v1/udfps_hal.cpp.
 */

#define LOG_TAG "sensors.udfps_meizu"

#include <cutils/properties.h>
#include <errno.h>
#include <fcntl.h>
#include <hardware/sensors.h>
#include <log/log.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <utils/SystemClock.h>

#include <atomic>

// Finger on the fingerprint sensor, written by the kernel mz_gesture hub
static const char kFodStatusPath[] = "/sys/devices/platform/mx-gs/fod_status";
// "x|y|radius" of the sensor in display pixels
static const char kSensorLocationProp[] = "persist.vendor.fingerprint.sensor_location";

static struct sensor_t udfps_sensor = {
        .name = "UDFPS Sensor",
        .vendor = "The LineageOS Project",
        .version = 1,
        .handle = 0,
        .type = SENSOR_TYPE_DEVICE_PRIVATE_BASE + 1,
        .maxRange = 2048.0f,
        .resolution = 1.0f,
        .power = 0,
        .minDelay = -1,
        .fifoReservedEventCount = 0,
        .fifoMaxEventCount = 0,
        .stringType = "org.lineageos.sensor.udfps",
        .requiredPermission = "",
        .maxDelay = 0,
        .flags = SENSOR_FLAG_ONE_SHOT_MODE | SENSOR_FLAG_WAKE_UP,
        .reserved = {},
};

struct udfps_context_t {
    sensors_poll_device_1_t device;
    int fd;
    std::atomic<bool> enabled;
    int x, y, radius;
};

static int udfps_read_state(int fd) {
    char buf[16] = {};

    if (lseek(fd, 0, SEEK_SET) < 0 || read(fd, buf, sizeof(buf) - 1) < 0) {
        ALOGE("Failed to read %s: %d", kFodStatusPath, -errno);
        return -errno;
    }

    return atoi(buf);
}

static int udfps_wait_event(int fd, int timeout) {
    struct pollfd fds = {
            .fd = fd,
            .events = POLLERR | POLLPRI,
            .revents = 0,
    };
    int rc;

    do {
        rc = poll(&fds, 1, timeout);
    } while (rc < 0 && errno == EINTR);

    return rc;
}

static int udfps_close(struct hw_device_t* dev) {
    udfps_context_t* ctx = reinterpret_cast<udfps_context_t*>(dev);

    if (ctx) {
        close(ctx->fd);
        delete ctx;
    }

    return 0;
}

static int udfps_activate(struct sensors_poll_device_t* dev, int handle, int enabled) {
    udfps_context_t* ctx = reinterpret_cast<udfps_context_t*>(dev);

    if (!ctx || handle) {
        return -EINVAL;
    }

    ctx->enabled = enabled;

    return 0;
}

static int udfps_setDelay(struct sensors_poll_device_t* dev, int handle, int64_t /* ns */) {
    udfps_context_t* ctx = reinterpret_cast<udfps_context_t*>(dev);

    if (!ctx || handle) {
        return -EINVAL;
    }

    return 0;
}

static int udfps_poll(struct sensors_poll_device_t* dev, sensors_event_t* data, int /* count */) {
    udfps_context_t* ctx = reinterpret_cast<udfps_context_t*>(dev);

    if (!ctx) {
        return -EINVAL;
    }

    for (;;) {
        int rc = udfps_wait_event(ctx->fd, -1);
        if (rc < 0) {
            ALOGE("Failed to poll %s: %d", kFodStatusPath, -errno);
            return -errno;
        }

        // Only finger down events of an active one-shot sensor matter
        if (udfps_read_state(ctx->fd) > 0 && ctx->enabled.exchange(false)) {
            break;
        }
    }

    memset(data, 0, sizeof(sensors_event_t));
    data->version = sizeof(sensors_event_t);
    data->sensor = udfps_sensor.handle;
    data->type = udfps_sensor.type;
    data->timestamp = ::android::elapsedRealtimeNano();
    data->data[0] = ctx->x;
    data->data[1] = ctx->y;
    data->data[3] = ctx->radius * 2;  // major
    data->data[4] = ctx->radius * 2;  // minor

    return 1;
}

static int udfps_batch(struct sensors_poll_device_1* /* dev */, int /* handle */, int /* flags */,
                       int64_t /* period_ns */, int64_t /* max_ns */) {
    return 0;
}

static int udfps_flush(struct sensors_poll_device_1* /* dev */, int /* handle */) {
    return -EINVAL;
}

static int open_sensors(const struct hw_module_t* module, const char* /* name */,
                        struct hw_device_t** device) {
    udfps_context_t* ctx = new udfps_context_t();
    char location[PROPERTY_VALUE_MAX];

    ctx->device.common.tag = HARDWARE_DEVICE_TAG;
    ctx->device.common.version = SENSORS_DEVICE_API_VERSION_1_3;
    ctx->device.common.module = const_cast<hw_module_t*>(module);
    ctx->device.common.close = udfps_close;
    ctx->device.activate = udfps_activate;
    ctx->device.setDelay = udfps_setDelay;
    ctx->device.poll = udfps_poll;
    ctx->device.batch = udfps_batch;
    ctx->device.flush = udfps_flush;
    ctx->enabled = false;

    property_get(kSensorLocationProp, location, "");
    if (sscanf(location, "%d|%d|%d", &ctx->x, &ctx->y, &ctx->radius) != 3) {
        ALOGW("Invalid %s: '%s'", kSensorLocationProp, location);
        ctx->x = ctx->y = ctx->radius = 0;
    }

    ctx->fd = open(kFodStatusPath, O_RDONLY);
    if (ctx->fd < 0) {
        ALOGE("Failed to open %s: %d", kFodStatusPath, -errno);
        delete ctx;

        return -ENODEV;
    }

    // Arm sysfs_notify() polling
    udfps_read_state(ctx->fd);

    *device = &ctx->device.common;

    return 0;
}

static struct hw_module_methods_t udfps_module_methods = {
        .open = open_sensors,
};

static int udfps_get_sensors_list(struct sensors_module_t*, struct sensor_t const** list) {
    *list = &udfps_sensor;

    return 1;
}

static int udfps_set_operation_mode(unsigned int mode) {
    return !mode ? 0 : -EINVAL;
}

struct sensors_module_t HAL_MODULE_INFO_SYM = {
        .common = {.tag = HARDWARE_MODULE_TAG,
                   .version_major = 1,
                   .version_minor = 0,
                   .id = SENSORS_HARDWARE_MODULE_ID,
                   .name = "Meizu UDFPS Sensor module",
                   .author = "The LineageOS Project",
                   .methods = &udfps_module_methods,
                   .dso = NULL,
                   .reserved = {0}},
        .get_sensors_list = udfps_get_sensors_list,
        .set_operation_mode = udfps_set_operation_mode,
};
