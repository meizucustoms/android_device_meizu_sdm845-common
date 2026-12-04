/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "vendor.lineage.touch-service.meizu_sdm845"

#include "TouchscreenGesture.h"

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/stringprintf.h>

#include <cstdlib>
#include <map>
#include <mutex>

namespace aidl {
namespace vendor {
namespace lineage {
namespace touch {

namespace {

// Gesture mask of the kernel mz_gesture hub (/sys/class/meizu/tp)
constexpr const char* kGestureControlPath = "/sys/devices/platform/mx-gs/gesture_control";

struct GestureInfo {
    int32_t keycode;
    const char* name;
    uint32_t bit;
};

// Key codes and mask bits match the kernel mz_gesture hub
const std::map<int32_t, GestureInfo> kGestureInfoMap = {
        {0, {0x282, "One finger up swipe", 2}},
        {1, {0x283, "One finger down swipe", 3}},
        {2, {0x280, "One finger left swipe", 0}},
        {3, {0x281, "One finger right swipe", 1}},
        {4, {0x291, "Letter C", 8}},
        {5, {0x290, "Letter E", 7}},
        {6, {0x293, "Letter M", 10}},
        {7, {0x294, "Letter O", 11}},
        {8, {0x295, "Letter S", 12}},
        {9, {0x296, "Letter V", 13}},
        {10, {0x292, "Letter W", 9}},
        {11, {0x29a, "Letter Z", 14}},
};

std::mutex gMaskLock;

}  // anonymous namespace

ndk::ScopedAStatus TouchscreenGesture::getSupportedGestures(std::vector<Gesture>* _aidl_return) {
    std::vector<Gesture> gestures;

    for (const auto& [id, info] : kGestureInfoMap) {
        gestures.push_back({id, info.name, info.keycode});
    }

    *_aidl_return = gestures;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus TouchscreenGesture::setGestureEnabled(const Gesture& gesture, bool enabled) {
    const auto it = kGestureInfoMap.find(gesture.id);
    if (it == kGestureInfoMap.end()) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }

    std::lock_guard<std::mutex> lock(gMaskLock);

    std::string buf;
    if (!android::base::ReadFileToString(kGestureControlPath, &buf)) {
        PLOG(ERROR) << "Failed to read " << kGestureControlPath;
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }

    uint32_t mask = std::strtoul(buf.c_str(), nullptr, 16);
    if (enabled) {
        mask |= 1u << it->second.bit;
    } else {
        mask &= ~(1u << it->second.bit);
    }

    if (!android::base::WriteStringToFile(android::base::StringPrintf("%x", mask),
                                          kGestureControlPath)) {
        PLOG(ERROR) << "Failed to write " << kGestureControlPath;
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }

    return ndk::ScopedAStatus::ok();
}

}  // namespace touch
}  // namespace lineage
}  // namespace vendor
}  // namespace aidl
