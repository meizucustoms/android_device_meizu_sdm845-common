/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/strings.h>
#include <android/binder_status.h>

namespace aidl {
namespace vendor {
namespace lineage {
namespace livedisplay {

// Display device of the panel, see the kernel dsi_display vendor attributes
#define MZ_DSI_DISPLAY "/sys/devices/platform/soc/soc:qcom,dsi-display@17/"

// A 0/1 sysfs node backing a LiveDisplay feature
class SysfsToggle {
  public:
    explicit SysfsToggle(const char* path) : path_(path) {}

    ndk::ScopedAStatus get(bool* enabled) const {
        std::string buf;
        if (!::android::base::ReadFileToString(path_, &buf)) {
            PLOG(ERROR) << "Failed to read " << path_;
            return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
        }

        *enabled = ::android::base::Trim(buf) == "1";
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus set(bool enabled) const {
        if (!::android::base::WriteStringToFile(enabled ? "1" : "0", path_)) {
            PLOG(ERROR) << "Failed to write " << path_;
            return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
        }

        return ndk::ScopedAStatus::ok();
    }

  private:
    const char* path_;
};

}  // namespace livedisplay
}  // namespace lineage
}  // namespace vendor
}  // namespace aidl
