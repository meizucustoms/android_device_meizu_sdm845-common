/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <aidl/vendor/lineage/livedisplay/BnSunlightEnhancement.h>

#include "SysfsToggle.h"

namespace aidl {
namespace vendor {
namespace lineage {
namespace livedisplay {

// Panel outdoor mode (kernel "sunnyscreen")
class SunlightEnhancement : public BnSunlightEnhancement {
  public:
    ndk::ScopedAStatus getEnabled(bool* _aidl_return) override { return node_.get(_aidl_return); }
    ndk::ScopedAStatus setEnabled(bool enabled) override { return node_.set(enabled); }

  private:
    const SysfsToggle node_{MZ_DSI_DISPLAY "sunnyscreen"};
};

}  // namespace livedisplay
}  // namespace lineage
}  // namespace vendor
}  // namespace aidl
