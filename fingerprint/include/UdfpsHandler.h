/*
 * Copyright (C) 2022,2025 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <stdint.h>
#include "fingerprint.h"

class UdfpsHandler {
  public:
    virtual ~UdfpsHandler() = default;

    virtual void init(fingerprint_device_t* device) {};
    virtual void onFingerDown(uint32_t x, uint32_t y, float minor, float major) {};
    virtual void onFingerUp() {};

    virtual void onAcquired(int32_t result, int32_t vendorCode) {};
    virtual void onAuthenticationSucceeded() {};
    virtual void onAuthenticationFailed() {};
    virtual void cancel() {};

    /*
     * Called before the fingerprint HAL starts an enrollment or authentication,
     * with the arguments it gets.
     */
    virtual void onEnroll(const hw_auth_token_t* hat, uint32_t gid) {};
    virtual void onAuthenticate(uint64_t operationId, uint32_t gid) {};

    /* Called for every message of the fingerprint HAL, returns true to drop it. */
    virtual bool onNotify(const fingerprint_msg_t* msg) { return false; };

    /* Returns true if the handler finished the enrollment already, see post_enroll(). */
    virtual bool onRevokeChallenge() { return false; };
};

struct UdfpsHandlerFactory {
    UdfpsHandler* (*create)();
    void (*destroy)(UdfpsHandler* handler);
};

UdfpsHandlerFactory* getUdfpsHandlerFactory();
