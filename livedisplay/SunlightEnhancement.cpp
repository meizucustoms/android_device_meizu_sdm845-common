/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "vendor.lineage.livedisplay-service.meizu"

#include "SunlightEnhancement.h"

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/strings.h>

using ::android::base::ReadFileToString;
using ::android::base::Trim;
using ::android::base::WriteStringToFile;

namespace aidl {
namespace vendor {
namespace lineage {
namespace livedisplay {

namespace {
// Panel outdoor mode (kernel "sunnyscreen"), see dsi_panel_set_sunnyscreen()
constexpr const char* kSunnyscreenPath =
        "/sys/devices/platform/soc/soc:qcom,dsi-display@17/sunnyscreen";
}  // anonymous namespace

ndk::ScopedAStatus SunlightEnhancement::getEnabled(bool* _aidl_return) {
    std::string buf;
    if (!ReadFileToString(kSunnyscreenPath, &buf)) {
        PLOG(ERROR) << "Failed to read " << kSunnyscreenPath;
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }

    *_aidl_return = Trim(buf) == "1";
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus SunlightEnhancement::setEnabled(bool enabled) {
    if (!WriteStringToFile(enabled ? "1" : "0", kSunnyscreenPath)) {
        PLOG(ERROR) << "Failed to write " << kSunnyscreenPath;
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }

    return ndk::ScopedAStatus::ok();
}

}  // namespace livedisplay
}  // namespace lineage
}  // namespace vendor
}  // namespace aidl
