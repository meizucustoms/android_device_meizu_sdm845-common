/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "UdfpsHandler.meizu_sdm845"

#include "UdfpsHandler.h"

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/properties.h>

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
    /*
     * notifyAfterHbm: the module captures as soon as it hears of the finger and
     * ignores NOTIFY_HBM_ON, so it has to wait for HBM.
     */
    explicit MeizuUdfpsHandler(bool notifyAfterHbm = false) : mNotifyAfterHbm(notifyAfterHbm) {
        mWorker = std::thread(&MeizuUdfpsHandler::workerLoop, this);
    }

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
    void onEnroll(const hw_auth_token_t* /*hat*/, uint32_t /*gid*/) { mEnrolling = true; }

    void onAuthenticate(uint64_t /*operationId*/, uint32_t /*gid*/) { mEnrolling = false; }

    void onFingerUp() {
        mFingerDown = false;
        queue(Action::NOTIFY, NOTIFY_FINGER_REMOVED);
        queue(Action::HBM_OFF);
    }

    /*
     * Once the session is over the framework drops onPointerUp ("received
     * during client: null"), so don't wait for it to switch HBM off.
     */
    void onAuthenticationSucceeded() { queue(Action::HBM_OFF); }

    void onAuthenticationFailed() { queue(Action::HBM_OFF); }

    void cancel() { queue(Action::HBM_OFF); }

    /* Like the ends of an authentication, the end of an enrollment drops onPointerUp */
    bool onNotify(const fingerprint_msg_t* msg) {
        if (msg->type == FINGERPRINT_TEMPLATE_ENROLLING &&
            msg->data.enroll.samples_remaining == 0) {
            queue(Action::HBM_OFF);
        }
        return false;
    }

  protected:
    enum class Action { NOTIFY, HBM_ON, HBM_WAIT, SETTLE, HBM_OFF, QUIT };
    struct Work {
        Action action;
        uint32_t status;
        uint32_t value;
        uint32_t touch;  // finger down this work belongs to, 0 for none
    };

    void queue(Action action, uint32_t status = 0, uint32_t value = 0, uint32_t touch = 0) {
        {
            std::lock_guard<std::mutex> lock(mLock);
            mQueue.push_back({action, status, value, touch});
        }
        mCond.notify_one();
    }

    fingerprint_device_t* mDevice = nullptr;
    const bool mNotifyAfterHbm;
    std::atomic<bool> mFingerDown = false;

  private:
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

    StellerNotifyFn mStellerNotify = nullptr;
    std::atomic<bool> mEnrolling = false;
    std::atomic<uint32_t> mTouch = 0;
    bool mHbm = false;

    std::mutex mLock;
    std::condition_variable mCond;
    std::deque<Work> mQueue;
    std::thread mWorker;
};

/*
 * The Goodix module (fingerprint.goodix.so) and its TA need some help to keep
 * their operation in step with the framework.
 */
class GoodixUdfpsHandler : public MeizuUdfpsHandler {
  public:
    GoodixUdfpsHandler() : MeizuUdfpsHandler(true) {}

    void onFingerUp() {
        /* Told already, see releaseFinger() */
        if (mFingerDown.exchange(false)) {
            queue(Action::NOTIFY, NOTIFY_FINGER_REMOVED);
        }
        queue(Action::HBM_OFF);
    }

    void onAuthenticationSucceeded() { releaseFinger(); }

    void cancel() {
        setOperation(Operation::NONE);
        releaseFinger();
    }

    void onEnroll(const hw_auth_token_t* hat, uint32_t gid) {
        MeizuUdfpsHandler::onEnroll(hat, gid);
        mPostEnrollPending = false;
        mPostEnrollDone = false;
        resetOperation();
        {
            std::lock_guard<std::mutex> lock(mOperationLock);
            mEnrollToken = *hat;
            mGid = gid;
            mRestarts = 0;
        }
        setOperation(Operation::ENROLL);
    }

    void onAuthenticate(uint64_t operationId, uint32_t gid) {
        MeizuUdfpsHandler::onAuthenticate(operationId, gid);
        finishEnrollment();
        resetOperation();
        {
            std::lock_guard<std::mutex> lock(mOperationLock);
            mOperationId = operationId;
            mGid = gid;
            mRestarts = 0;
        }
        setOperation(Operation::AUTHENTICATE);
    }

    bool onNotify(const fingerprint_msg_t* msg) {
        if (checkOperation(msg)) {
            return true;
        }

        switch (msg->type) {
            case FINGERPRINT_ERROR:
                if (mResetting && msg->data.error == FINGERPRINT_ERROR_CANCELED) {
                    LOG(DEBUG) << "Dropping the error of the operation reset";
                    return true;
                }
                setOperation(Operation::NONE);
                break;
            case FINGERPRINT_TEMPLATE_ENROLLING:
                if (msg->data.enroll.samples_remaining == 0) {
                    mPostEnrollPending = true;
                    setOperation(Operation::NONE);
                    releaseFinger();
                }
                break;
            case FINGERPRINT_AUTHENTICATED:
                if (msg->data.authenticated.finger.fid != 0) {
                    setOperation(Operation::NONE);
                }
                break;
            default:
                break;
        }
        return false;
    }

    bool onRevokeChallenge() {
        mPostEnrollPending = false;
        return mPostEnrollDone.exchange(false);
    }

  private:
    enum class Operation { NONE, ENROLL, AUTHENTICATE };

    /*
     * The TA keeps the finished operation until it sees the finger leave, and
     * only then takes the next enrollment or authentication, so the first touch
     * of the next one went to the old one. The framework doesn't report the
     * finger up once the operation is over, so tell the TA right away.
     */
    void releaseFinger() {
        if (mFingerDown.exchange(false)) {
            queue(Action::NOTIFY, NOTIFY_FINGER_REMOVED);
        }
        queue(Action::HBM_OFF);
    }

    /*
     * The module only returns to OPERATION_NONE on cancel. After an operation
     * that ended on its own (match, finished enrollment) the next enroll or
     * authenticate keeps the old operation in the TA: enrolling matches instead
     * and authenticating after an enrollment never succeeds until something
     * cancels. Cancel first; its CANCELED error is reported synchronously and
     * is not meant for the framework.
     */
    void resetOperation() {
        mResetting = true;
        mDevice->cancel(mDevice);
        mResetting = false;
    }

    /*
     * After an enrollment the TA rejects every authentication image with
     * GF_ERROR_BAD_PARAMS until post_enroll, which the module drops silently.
     * The framework only revokes the challenge once the keyguard authentication
     * that follows the enrollment has ended, so finish the enrollment before
     * it. The TA ignores post_enroll while the finished enrollment is still its
     * operation, so reset the operation first.
     */
    void finishEnrollment() {
        if (!mPostEnrollPending.exchange(false)) {
            return;
        }

        LOG(INFO) << "Finishing the enrollment before authenticating";
        resetOperation();
        mDevice->post_enroll(mDevice);
        mPostEnrollDone = true;
    }

    void setOperation(Operation operation) {
        std::lock_guard<std::mutex> lock(mOperationLock);
        mOperation = operation;
        mImageSeen = false;
    }

    /*
     * The TA sometimes keeps the previous operation although it accepted the
     * new one, until something cancels it again: an enrollment then matches
     * every touch, and an authentication after an enrollment rejects every
     * image with GF_ERROR_BAD_PARAMS, which the module drops, so the finger
     * only leaves again (vendor acquired 3) without any result. Cancel and
     * start the operation again then, like a user who backs out and retries,
     * instead of reporting failed attempts. Returns whether the message must
     * not reach the framework.
     */
    bool checkOperation(const fingerprint_msg_t* msg) {
        Operation restart = Operation::NONE;
        bool drop = false;
        {
            std::lock_guard<std::mutex> lock(mOperationLock);
            switch (mOperation) {
                case Operation::ENROLL:
                    if (msg->type == FINGERPRINT_AUTHENTICATED) {
                        drop = true;
                        restart = Operation::ENROLL;
                    }
                    break;
                case Operation::AUTHENTICATE:
                    if (msg->type == FINGERPRINT_AUTHENTICATED ||
                        (msg->type == FINGERPRINT_ACQUIRED &&
                         msg->data.acquired.acquired_info < FINGERPRINT_ACQUIRED_VENDOR_BASE)) {
                        mImageSeen = true;
                    } else if (msg->type == FINGERPRINT_ACQUIRED &&
                               msg->data.acquired.acquired_info ==
                                       FINGERPRINT_ACQUIRED_VENDOR_BASE + 3) {
                        if (!mImageSeen) {
                            restart = Operation::AUTHENTICATE;
                        }
                        mImageSeen = false;
                    }
                    break;
                default:
                    break;
            }
            if (restart != Operation::NONE && mRestarts++ >= 3) {
                restart = Operation::NONE;
            }
        }

        if (restart != Operation::NONE) {
            LOG(INFO) << "TA ignored the "
                      << (restart == Operation::ENROLL ? "enrollment" : "authentication")
                      << ", restarting it";
            /* Not from the module callback thread, which holds the module lock */
            std::thread(&GoodixUdfpsHandler::restartOperation, this, restart).detach();
        }
        return drop;
    }

    void restartOperation(Operation operation) {
        hw_auth_token_t token;
        uint64_t operationId;
        uint32_t gid;
        {
            std::lock_guard<std::mutex> lock(mOperationLock);
            if (mOperation != operation) {
                return;
            }
            token = mEnrollToken;
            operationId = mOperationId;
            gid = mGid;
            mImageSeen = false;
        }

        resetOperation();
        if (operation == Operation::ENROLL) {
            mDevice->enroll(mDevice, &token, gid, 60);
        } else {
            mDevice->authenticate(mDevice, operationId, gid);
        }
    }

    std::atomic<bool> mResetting = false;
    std::atomic<bool> mPostEnrollPending = false;
    std::atomic<bool> mPostEnrollDone = false;

    std::mutex mOperationLock;
    Operation mOperation = Operation::NONE;
    hw_auth_token_t mEnrollToken = {};
    uint64_t mOperationId = 0;
    uint32_t mGid = 0;
    bool mImageSeen = false;
    int mRestarts = 0;
};

static UdfpsHandler* create() {
    if (android::base::GetProperty("persist.vendor.sys.fp.vendor", "") == "goodix") {
        return new GoodixUdfpsHandler();
    }
    return new MeizuUdfpsHandler();
}

static void destroy(UdfpsHandler* handler) {
    delete handler;
}

extern "C" UdfpsHandlerFactory UDFPS_HANDLER_FACTORY = {
        .create = create,
        .destroy = destroy,
};
