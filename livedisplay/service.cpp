/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "vendor.lineage.livedisplay-service.meizu"

#include "AntiFlicker.h"
#include "DisplayModes.h"
#include "SunlightEnhancement.h"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

using aidl::vendor::lineage::livedisplay::AntiFlicker;
using aidl::vendor::lineage::livedisplay::DisplayModes;
using aidl::vendor::lineage::livedisplay::SunlightEnhancement;

template <typename T>
static void addService() {
    std::shared_ptr<T> service = ndk::SharedRefBase::make<T>();
    const std::string instance = std::string(T::descriptor) + "/default";
    binder_status_t status =
            AServiceManager_addService(service->asBinder().get(), instance.c_str());
    CHECK_EQ(status, STATUS_OK) << "Failed to add service " << instance << " " << status;
}

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(0);

    addService<AntiFlicker>();
    addService<DisplayModes>();
    addService<SunlightEnhancement>();

    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;  // should not reach
}
