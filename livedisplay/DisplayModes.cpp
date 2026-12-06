/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "vendor.lineage.livedisplay-service.meizu"

#include "DisplayModes.h"
#include "SysfsToggle.h"

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/properties.h>
#include <android-base/strings.h>

#include <array>
#include <cstdlib>

using ::android::base::GetIntProperty;
using ::android::base::ReadFileToString;
using ::android::base::SetProperty;
using ::android::base::Trim;
using ::android::base::WriteStringToFile;

namespace aidl {
namespace vendor {
namespace lineage {
namespace livedisplay {

namespace {

constexpr const char* kLutPath = MZ_DSI_DISPLAY "lut";
constexpr const char* kDefaultModeProp = "persist.vendor.display.lut_mode";
// Dynamic until the user picks another mode
constexpr int32_t kDefaultMode = 0;

// Mode id is the panel LUT index, names match the LineageParts translations
const std::array<DisplayMode, 4> kModes = {{
        {0, "Dynamic"},
        {1, "Standard"},
        {2, "Photography"},
        {3, "Adaptive"},
}};

bool isValid(int32_t id) {
    return id >= 0 && id < static_cast<int32_t>(kModes.size());
}

int32_t getDefaultId() {
    int32_t id = GetIntProperty(kDefaultModeProp, kDefaultMode);
    return isValid(id) ? id : kDefaultMode;
}

bool applyMode(int32_t id) {
    if (!WriteStringToFile(std::to_string(id), kLutPath)) {
        PLOG(ERROR) << "Failed to write " << kLutPath;
        return false;
    }
    return true;
}

}  // anonymous namespace

DisplayModes::DisplayModes() {
    // The kernel boots with Standard, restore the user choice
    applyMode(getDefaultId());
}

ndk::ScopedAStatus DisplayModes::getDisplayModes(std::vector<DisplayMode>* _aidl_return) {
    _aidl_return->assign(kModes.begin(), kModes.end());
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus DisplayModes::getCurrentDisplayMode(DisplayMode* _aidl_return) {
    std::string buf;
    int32_t id = getDefaultId();

    if (ReadFileToString(kLutPath, &buf)) {
        int32_t current = std::atoi(Trim(buf).c_str());
        if (isValid(current)) id = current;
    } else {
        PLOG(ERROR) << "Failed to read " << kLutPath;
    }

    *_aidl_return = kModes[id];
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus DisplayModes::getDefaultDisplayMode(DisplayMode* _aidl_return) {
    *_aidl_return = kModes[getDefaultId()];
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus DisplayModes::setDisplayMode(int32_t modeID, bool makeDefault) {
    if (!isValid(modeID)) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }

    if (!applyMode(modeID)) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }

    if (makeDefault && !SetProperty(kDefaultModeProp, std::to_string(modeID))) {
        LOG(ERROR) << "Failed to set " << kDefaultModeProp;
    }

    return ndk::ScopedAStatus::ok();
}

}  // namespace livedisplay
}  // namespace lineage
}  // namespace vendor
}  // namespace aidl
