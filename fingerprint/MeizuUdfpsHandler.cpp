/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "UdfpsHandler.meizu_sdm845"

#include "UdfpsHandler.h"

#include <android-base/file.h>
#include <android-base/logging.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <dlfcn.h>
#include <mutex>
#include <thread>
#include <unistd.h>

/*
 * HBM handshake of the Synaptics in-display sensor on the Meizu 16th /
 * 16th Plus. Flyme's FingerprintService drives it through the
 * vendor.synaptics.fingerprint.interfaces.extensions@1.0::ISteller HIDL
 * interface, which fingerprint.syna.so implements with its stellerNotify()
 * extension. Here it is driven directly from the UDFPS callbacks.
 */

namespace {

/* real paths behind /sys/class/meizu/lcm/display and /sys/class/meizu/fp */
constexpr const char* kHbmPath = "/sys/devices/platform/soc/soc:qcom,dsi-display@17/hbm";
constexpr const char* kQosPath = "/sys/devices/platform/soc/soc:steller/qos_set";

/* Index of stellerNotify in the table returned by getExtensions() */
constexpr int kStellerNotifyIndex = 10;

/*
 * Let HBM reach the panel (next DDIC frame) before the sensor starts capturing.
 * Not much longer: the Synaptics module only waits about 120 ms after the
 * finger down for NOTIFY_HBM_ON and captures without it otherwise.
 */
constexpr useconds_t kHbmSettleUs = 40 * 1000;

/*
 * The kernel enters HBM in the frame that shows the UDFPS dim layer (the
 * pressed layer drawn by SystemUI). Wait for that instead of switching HBM
 * on early, which flashes the screen until SystemUI draws the pressed layer
 * (slow on the first touch after locking). Fall back to switching it on
 * ourselves if the dim layer never shows up.
 */
constexpr useconds_t kKernelHbmPollUs = 5 * 1000;
constexpr useconds_t kKernelHbmTimeoutUs = 300 * 1000;

/* ISteller::notifyStatus */
enum NotifyStatus : uint32_t {
    NOTIFY_FINGER_DETECTED = 1,
    NOTIFY_FINGER_REMOVED = 2,
    NOTIFY_SCREEN_ON = 3,
    NOTIFY_SCREEN_OFF = 4,
    NOTIFY_HBM_ON = 5,
    NOTIFY_HBM_OFF = 6,
    NOTIFY_AUTH_TYPE = 7,
};

/* events from fingerprint.syna.so */
enum SynaEventId : int32_t {
    EVT_HBM_ON_REQUEST = 0x579,
    EVT_HBM_OFF_REQUEST = 0x57a,
    EVT_AUX_TEMPLATE_STATUS = 0x57b,
};

struct SynaEvent {
    int32_t type;
    int32_t id;
    int32_t len;
    void* data;
};

typedef int (*SynaEventCb)(SynaEvent* event, void* cookie);
typedef int (*StellerNotifyFn)(void* device, uint32_t status, uint32_t value, SynaEventCb cb,
                               void* cookie);

}  // anonymous namespace

class MeizuUdfpsHandler : public UdfpsHandler {
  public:
    MeizuUdfpsHandler() { mWorker = std::thread(&MeizuUdfpsHandler::workerLoop, this); }

    ~MeizuUdfpsHandler() {
        queue(Action::QUIT);
        if (mWorker.joinable()) {
            mWorker.join();
        }
        setHbm(false);
    }

    void init(fingerprint_device_t* device) {
        mDevice = device;

        const hw_module_t* module = device ? device->common.module : nullptr;
        if (!module || !module->dso) {
            LOG(ERROR) << "No fingerprint module handle";
            return;
        }

        auto getExtensions = reinterpret_cast<void** (*)()>(dlsym(module->dso, "getExtensions"));
        if (!getExtensions) {
            LOG(ERROR) << "getExtensions not found: " << dlerror();
            return;
        }

        void** extensions = getExtensions();
        if (!extensions || !extensions[kStellerNotifyIndex]) {
            LOG(ERROR) << "No steller extension";
            return;
        }

        mStellerNotify = reinterpret_cast<StellerNotifyFn>(extensions[kStellerNotifyIndex]);

        /* Goodix captures right away and ignores NOTIFY_HBM_ON */
        mNotifyAfterHbm = dlsym(module->dso, "GoodixNotify") != nullptr;

        /* The module assumes the screen is on until told otherwise */
        queue(Action::NOTIFY, NOTIFY_SCREEN_ON);
    }

    void onFingerDown(uint32_t /*x*/, uint32_t /*y*/, float /*minor*/, float /*major*/) {
        android::base::WriteStringToFile("1", kQosPath);
        /*
         * The module only asks for HBM (EVT_HBM_ON_REQUEST) while
         * authenticating; enrollment relies on the caller lighting the
         * spot, so switch HBM on for every touch.
         */
        /*
         * Only tell the module about the finger once HBM is up: Goodix
         * captures right away, and the Synaptics module only waits ~120 ms
         * for NOTIFY_HBM_ON, less than SystemUI takes to show the pressed
         * layer that the kernel enters HBM with while enrolling or when the
         * display has to leave doze first (~200 ms).
         */
        /*
         * Tag the work with this touch, so it is dropped if the finger is
         * lifted before it runs: lighting HBM and reporting a finger after
         * that makes the sensor capture an empty spot (GF_ERROR_TOO_FAST).
         */
        const uint32_t touch = ++mTouch;
        mFingerDown = true;
        queue(Action::HBM_WAIT, 0, 0, touch);
        if (mNotifyAfterHbm || mEnrolling) {
            queue(Action::SETTLE, 0, 0, touch);
            queue(Action::NOTIFY, NOTIFY_FINGER_DETECTED, 0, touch);
            if (!mNotifyAfterHbm) {
                queue(Action::NOTIFY, NOTIFY_HBM_ON, 0, touch);
            }
        } else {
            queue(Action::NOTIFY, NOTIFY_FINGER_DETECTED, 0, touch);
            queue(Action::HBM_ON, 0, 0, touch);
        }
    }

    /* Enrollment gets the finger only once HBM is up, see onFingerDown() */
    void onEnroll() { mEnrolling = true; }

    void onAuthenticate() { mEnrolling = false; }

    void onFingerUp() {
        /* Goodix may have been told already, see releaseFinger() */
        if (mFingerDown.exchange(false) || !mNotifyAfterHbm) {
            queue(Action::NOTIFY, NOTIFY_FINGER_REMOVED);
        }
        queue(Action::HBM_OFF);
    }

    /*
     * Once the session is over the framework drops onPointerUp ("received
     * during client: null"), so don't wait for it to switch HBM off.
     */
    void onAuthenticationSucceeded() { releaseFinger(); }

    void onAuthenticationFailed() { queue(Action::HBM_OFF); }

    void onEnrollmentFinished() { releaseFinger(); }

    void cancel() { releaseFinger(); }

  private:
    /*
     * The Goodix TA keeps the finished operation until it sees the finger
     * leave, and only then takes the next enrollment or authentication, so
     * the first touch of the next one went to the old one. The framework
     * doesn't report the finger up once the operation is over, so tell the
     * TA right away.
     */
    void releaseFinger() {
        if (mNotifyAfterHbm && mFingerDown.exchange(false)) {
            queue(Action::NOTIFY, NOTIFY_FINGER_REMOVED);
        }
        queue(Action::HBM_OFF);
    }

    enum class Action { NOTIFY, HBM_ON, HBM_WAIT, SETTLE, HBM_OFF, QUIT };
    struct Work {
        Action action;
        uint32_t status;
        uint32_t value;
        uint32_t touch;  // finger down this work belongs to, 0 for none
    };

    static int eventCallback(SynaEvent* event, void* cookie) {
        auto* self = static_cast<MeizuUdfpsHandler*>(cookie);

        if (!event || !self) {
            return -1;
        }

        switch (event->id) {
            case EVT_HBM_ON_REQUEST:
                LOG(INFO) << "HBM on requested";
                self->queue(Action::HBM_ON);
                break;
            case EVT_HBM_OFF_REQUEST:
                LOG(INFO) << "HBM off requested";
                self->queue(Action::HBM_OFF);
                break;
            case EVT_AUX_TEMPLATE_STATUS:
                LOG(DEBUG) << "aux template status";
                break;
            default:
                LOG(WARNING) << "Unhandled steller event 0x" << std::hex << event->id;
                break;
        }

        return 0;
    }

    void queue(Action action, uint32_t status = 0, uint32_t value = 0, uint32_t touch = 0) {
        {
            std::lock_guard<std::mutex> lock(mLock);
            mQueue.push_back({action, status, value, touch});
        }
        mCond.notify_one();
    }

    void workerLoop() {
        while (true) {
            Work work;
            {
                std::unique_lock<std::mutex> lock(mLock);
                mCond.wait(lock, [this] { return !mQueue.empty(); });
                work = mQueue.front();
                mQueue.pop_front();
            }

            if (work.touch && !isCurrentTouch(work.touch)) {
                continue;
            }

            switch (work.action) {
                case Action::NOTIFY:
                    notify(work.status, work.value);
                    break;
                case Action::HBM_WAIT:
                    waitForHbm(work.touch);
                    break;
                case Action::SETTLE:
                    usleep(kHbmSettleUs);
                    break;
                case Action::HBM_ON:
                    waitForHbm(work.touch);
                    if (work.touch && !isCurrentTouch(work.touch)) {
                        break;
                    }
                    usleep(kHbmSettleUs);
                    /* the module drops HBM again if told before the finger */
                    notify(NOTIFY_HBM_ON, 0);
                    break;
                case Action::HBM_OFF:
                    setHbm(false);
                    break;
                case Action::QUIT:
                    return;
            }
        }
    }

    void notify(uint32_t status, uint32_t value) {
        if (!mStellerNotify || !mDevice) {
            return;
        }

        int ret = mStellerNotify(mDevice, status, value, eventCallback, this);
        if (ret) {
            LOG(ERROR) << "stellerNotify(" << status << ", " << value << ") failed: " << ret;
        }
    }

    bool isCurrentTouch(uint32_t touch) { return mFingerDown && mTouch == touch; }

    void waitForHbm(uint32_t touch) {
        if (mHbm) {
            return;
        }
        if (waitForKernelHbm(touch)) {
            mHbm = true;
            LOG(INFO) << "HBM on (dim layer)";
        } else if (!touch || isCurrentTouch(touch)) {
            setHbm(true);
        } else {
            LOG(INFO) << "Finger lifted before HBM, skipping";
        }
    }

    bool waitForKernelHbm(uint32_t touch) {
        for (useconds_t waited = 0; waited < kKernelHbmTimeoutUs; waited += kKernelHbmPollUs) {
            std::string state;
            if (android::base::ReadFileToString(kHbmPath, &state) && state[0] == '1') {
                return true;
            }
            if (touch && !isCurrentTouch(touch)) {
                return false;
            }
            usleep(kKernelHbmPollUs);
        }
        LOG(WARNING) << "UDFPS dim layer didn't show up, switching HBM on";
        return false;
    }

    void setHbm(bool on) {
        if (mHbm == on) {
            return;
        }

        if (!android::base::WriteStringToFile(on ? "1" : "0", kHbmPath)) {
            LOG(ERROR) << "Failed to write " << kHbmPath;
            return;
        }
        mHbm = on;
        LOG(INFO) << "HBM " << (on ? "on" : "off");
    }

    fingerprint_device_t* mDevice = nullptr;
    StellerNotifyFn mStellerNotify = nullptr;
    bool mNotifyAfterHbm = false;
    std::atomic<bool> mEnrolling = false;
    std::atomic<bool> mFingerDown = false;
    std::atomic<uint32_t> mTouch = 0;
    bool mHbm = false;

    std::mutex mLock;
    std::condition_variable mCond;
    std::deque<Work> mQueue;
    std::thread mWorker;
};

static UdfpsHandler* create() {
    return new MeizuUdfpsHandler();
}

static void destroy(UdfpsHandler* handler) {
    delete handler;
}

static UdfpsHandlerFactory sFactory = {
        .create = create,
        .destroy = destroy,
};

UdfpsHandlerFactory* getUdfpsHandlerFactory() {
    return &sFactory;
}
