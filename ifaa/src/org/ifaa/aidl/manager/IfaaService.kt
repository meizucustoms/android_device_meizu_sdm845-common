/*
 * SPDX-FileCopyrightText: 2022-2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.ifaa.aidl.manager

import android.app.Service
import android.content.Intent
import android.hardware.fingerprint.FingerprintManager
import android.os.Build
import android.os.IHwBinder
import android.os.SystemProperties
import android.provider.Settings
import android.util.Log
import org.json.JSONObject
import vendor.qti.hardware.ifaa.V1_0.ErrorCode
import vendor.qti.hardware.ifaa.V1_0.IIFAADevice

/*
 * IFAA (Alipay & co. biometric payments) on top of the Flyme IFAA HAL, which
 * hands the commands to the mzifaa trusted app. Flyme exposed the same calls
 * through org.ifaa.android.manager in its framework.
 */
class IfaaService : Service() {
    private var _ifaaDevice: IIFAADevice? = null

    private val ifaaDeviceDeathRecipient = IHwBinder.DeathRecipient {
        Log.i(LOG_TAG, "IFAA HAL died")
        _ifaaDevice = null
    }

    private val mBinder = object : IfaaManagerService.Stub() {
        override fun getSupportBIOTypes() = AUTH_TYPE_FINGERPRINT or AUTH_TYPE_OPTICAL_FINGERPRINT

        override fun startBIOManager(authType: Int) = when (authType) {
            AUTH_TYPE_FINGERPRINT -> {
                applicationContext.startActivity(
                    Intent(Settings.ACTION_SECURITY_SETTINGS).apply {
                        addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                    }
                )

                COMMAND_OK
            }

            else -> COMMAND_FAIL
        }

        // What Flyme reports, e.g. MEIZU-M1892; it identifies the device to IFAA
        override fun getDeviceModel() = "MEIZU-${Build.DEVICE.uppercase()}"

        override fun processCmd(param: ByteArray) = getIfaaDevice()?.let { ifaaDevice ->
            var receiveBuffer: ByteArray? = null

            try {
                ifaaDevice.processCmd(ArrayList(param.asList())) { status, result ->
                    if (status != ErrorCode.OK) {
                        Log.e(LOG_TAG, "processCmd: IFAA HAL returned $status")
                    }
                    receiveBuffer = result.toByteArray()
                }
            } catch (e: Exception) {
                Log.e(LOG_TAG, "processCmd: IFAA HAL call failed", e)
            }

            receiveBuffer
        }

        // Flyme implemented IFAA 3, the TA doesn't provide the v4 ID list
        override fun getVersion() = 3

        override fun getExtInfo(authType: Int, keyExtInfo: String) = when (keyExtInfo) {
            KEY_GET_SENSOR_LOCATION -> sensorLocation()
            else -> ""
        }

        override fun setExtInfo(authType: Int, keyExtInfo: String, valExtInfo: String) {
            // Do nothing
        }

        override fun getEnabled(bioType: Int) = when (bioType) {
            AUTH_TYPE_FINGERPRINT -> when (hasEnrolledFingerprints()) {
                true -> BIOMETRICS_AVAILABLE
                else -> BIOMETRICS_NONE_ENROLLED
            }

            else -> SCREEN_LOCK_NONE
        }

        override fun getIDList(bioType: Int) = IntArray(0)
    }

    override fun onBind(intent: Intent) = mBinder

    private fun getIfaaDevice() = _ifaaDevice ?: runCatching {
        IIFAADevice.getService(true)
    }.onSuccess {
        _ifaaDevice = it
        it.linkToDeath(ifaaDeviceDeathRecipient, 0)
    }.onFailure {
        Log.e(LOG_TAG, "Failed to get the IFAA HAL", it)
    }.getOrNull()

    private fun hasEnrolledFingerprints() = runCatching {
        getSystemService(FingerprintManager::class.java)?.hasEnrolledFingerprints() == true
    }.getOrDefault(false)

    /*
     * The UDFPS circle ("x|y|radius", the fingerprint HAL config) as the
     * rectangle IFAA apps draw their own fingerprint icon in.
     */
    private fun sensorLocation(): String {
        val location = SystemProperties.get(SENSOR_LOCATION_PROP, "")

        return try {
            val (x, y, radius) = location.split("|").map { it.trim().toInt() }

            JSONObject().apply {
                put("type", 0)
                put(
                    "fullView",
                    JSONObject().apply {
                        put("startX", x - radius)
                        put("startY", y - radius)
                        put("width", radius * 2)
                        put("height", radius * 2)
                        put("navConflict", true)
                    }
                )
            }.toString()
        } catch (e: Exception) {
            Log.e(LOG_TAG, "Invalid sensor location: $location", e)
            ""
        }
    }

    companion object {
        private val LOG_TAG = IfaaService::class.simpleName!!

        private const val AUTH_TYPE_FINGERPRINT = 1
        private const val AUTH_TYPE_OPTICAL_FINGERPRINT = 1.shl(2)

        private const val BIOMETRICS_AVAILABLE = 1000
        private const val BIOMETRICS_NONE_ENROLLED = 1002
        private const val SCREEN_LOCK_NONE = 1003

        private const val COMMAND_OK = 0
        private const val COMMAND_FAIL = -1

        private const val KEY_GET_SENSOR_LOCATION = "org.ifaa.ext.key.GET_SENSOR_LOCATION"

        private const val SENSOR_LOCATION_PROP = "persist.vendor.fingerprint.sensor_location"
    }
}
