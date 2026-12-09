#!/usr/bin/env -S PYTHONPATH=../../../tools/extract-utils python3
#
# SPDX-FileCopyrightText: 2025 The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#

import os

from extract_utils.fixups_blob import (
    blob_fixup,
    blob_fixups_user_type,
)
from extract_utils.fixups_lib import (
    lib_fixup_remove,
    lib_fixups,
    lib_fixups_user_type,
)
from extract_utils.main import (
    ExtractUtils,
    ExtractUtilsModule,
)
from extract_utils.utils import import_module

pp_patch = import_module(
    'fixups_pp', os.path.join(os.path.dirname(__file__), 'fixups_pp.py')
).pp_patch

namespace_imports = [
    'device/meizu/sdm845-common',
    'hardware/qcom-caf/sdm845',
    'hardware/qcom-caf/wlan',
    'vendor/qcom/opensource/commonsys-intf/display',
    'vendor/qcom/opensource/commonsys/display',
    'vendor/qcom/opensource/dataservices',
    'vendor/qcom/opensource/display',
]


def lib_fixup_vendor_suffix(lib: str, partition: str, *args, **kwargs):
    return f'{lib}_{partition}' if partition == 'vendor' else None


# Mode 2 (2024x1520@30, unused) becomes the 1280x720@120 HFR mode 3. Mode 3
# becomes a non-binned 3840x2160@60 crop (the 4K mode 1 window) of the full
# size mode 0 readout. The sensor needs a 25% faster pixel clock for it (PLL
# 1200 -> 1500 MHz) and a 5609 Mbps CSI link. Drop its PDAF stream, PD
# processing can't keep up with 60 fps.
IMX380_60FPS = [
    ('copy_mode', 2, 3),
    ('capability', 2, 1),
    ('expect', 3, {'streams': 2, 'line_length': 2976, 'frame_length': 1344, 'pixel_clock': 240000000, 'hbin': 2, 'vbin': 2, 'fps': 120.0, 'x': 368, 'y': 396, 'width': 1280, 'height': 720}),
    ('regs_from', 3, 0, None),
    ('regs_from', 3, 1, (0x0344, 0x0345, 0x0346, 0x0347, 0x0348, 0x0349, 0x034A, 0x034B, 0x034C, 0x034D, 0x034E, 0x034F, 0x0408, 0x0409, 0x040A, 0x040B, 0x040C, 0x040D, 0x040E, 0x040F, 0x38B4, 0x38B5, 0x38B6, 0x38B7, 0x38B8, 0x38B9, 0x38BA, 0x38BB)),
    ('regs', 3, {0x0307: 0xFA, 0x030F: 0x99, 0x0820: 0x15, 0x0821: 0xE9, 0x0340: 0x08, 0x0341: 0xA8, 0x0202: 0x08, 0x0203: 0x80}),
    ('record', 3, {'streams': 1, 'line_length': 4512, 'frame_length': 2216, 'pixel_clock': 560900000, 'hbin': 1, 'vbin': 1, 'fps': 60.01}),
    ('stream', 3, 0, {'x': 96, 'y': 432, 'width': 3840, 'height': 2160}),
    ('stream', 3, 1, {'width': 3840}),
    ('capability', 3, 0),
]


# Mode 2 (2560x1920@24 binned, unused) becomes a non-binned 3840x2160@60
# crop of the mode 1 readout, at the VT clock of mode 0. Drop the PDAF
# stream, PD processing can't keep up with 60 fps.
IMX350_60FPS = [
    ('expect', 2, {'width': 2560, 'height': 1920, 'line_length': 7984, 'frame_length': 2088, 'hbin': 2, 'vbin': 2, 'streams': 1}),
    ('regs_from', 2, 1, (0x0202, 0x0203, 0x0303, 0x0307, 0x030B, 0x030D, 0x030F, 0x0340, 0x0341, 0x0342, 0x0343, 0x0344, 0x0347, 0x0348, 0x034A, 0x034B, 0x034C, 0x034D, 0x034E, 0x034F, 0x0409, 0x040B, 0x040C, 0x040D, 0x040E, 0x040F, 0x0820, 0x0821, 0x0900, 0x0901, 0x3040, 0x3041, 0x3237, 0x3616, 0x3617, 0x3900, 0x3901, 0x3C00, 0x3C01, 0x3C0A, 0x3E37, 0x3F0B, 0x3F3A, 0x3F3B, 0x3F4D, 0x3F79, 0x3F7A, 0x3F7B, 0x4B81, 0x5617, 0x562B, 0x562D, 0x97C1, 0xB612, 0xB613, 0xB614, 0xB615, 0xB618, 0xB619, 0xB61A, 0xB61B)),
    ('regs', 2, {0x0307: 0x5B}),
    ('regs16', 2, {0x0340: 2234, 0x0346: 800, 0x034A: 2959, 0x0408: 304, 0x040A: 0, 0x040C: 3840, 0x040E: 2160, 0x034C: 3840, 0x034E: 2160, 0x0202: 2000}),
    ('record', 2, {'line_length': 6208, 'frame_length': 2234, 'pixel_clock': 560000000, 'hbin': 1, 'vbin': 1, 'fps': 60.05}),
    ('stream', 2, 0, {'x': 592, 'y': 800, 'width': 3840, 'height': 2160}),
]


# Mode 1 (2304x1728 2x2 binned, the native resolution of the quad Bayer
# sensor) at 60 fps: half the line length at the same VT clock, and the
# output PLL divider from 4 to 2 (1080 Mbps per lane) to carry it
S5K3T1SP_60FPS = [
    ('expect', 1, {'width': 2304, 'height': 1728, 'line_length': 13104, 'frame_length': 2034, 'pixel_clock': 270000000}),
    ('regs', 1, {0x0342: 0x1998, 0x0312: 0x01}),
    ('record', 1, {'line_length': 6552, 'min_hblank': 4224, 'pixel_clock': 540000000, 'fps': 60.0}),
]


lib_fixups: lib_fixups_user_type = {
    **lib_fixups,
    (
        'ld-android',
        'libwifi-hal-ctrl',
    ): lib_fixup_remove,
    (
        'com.qualcomm.qti.dpm.api@1.0',
        'com.qualcomm.qti.imscmservice@1.0',
        'com.qualcomm.qti.imscmservice@2.0',
        'com.qualcomm.qti.imscmservice@2.1',
        'com.qualcomm.qti.imscmservice@2.2',
        'com.qualcomm.qti.uceservice@2.0',
        'com.qualcomm.qti.uceservice@2.1',
        'libmmosal',
        'vendor.qti.hardware.data.cne.internal.api@1.0',
        'vendor.qti.hardware.data.cne.internal.constants@1.0',
        'vendor.qti.hardware.data.cne.internal.server@1.0',
        'vendor.qti.hardware.data.connection@1.0',
        'vendor.qti.hardware.data.connection@1.1',
        'vendor.qti.hardware.data.dynamicdds@1.0',
        'vendor.qti.hardware.data.iwlan@1.0',
        'vendor.qti.hardware.data.qmi@1.0',
        'vendor.qti.hardware.fm@1.0',
        'vendor.qti.hardware.radio.ims@1.0',
        'vendor.qti.hardware.radio.ims@1.1',
        'vendor.qti.hardware.radio.ims@1.2',
        'vendor.qti.hardware.radio.ims@1.3',
        'vendor.qti.hardware.radio.ims@1.4',
        'vendor.qti.hardware.wifidisplaysession@1.0',
        'vendor.qti.ims.callinfo@1.0',
        'vendor.qti.ims.rcsconfig@1.0',
    ): lib_fixup_vendor_suffix,
}

blob_fixups: blob_fixups_user_type = {
    'system_ext/bin/wfdservice': blob_fixup()
        .add_needed('libwfdservice_shim.so'),
    'system_ext/lib/libwfdmmsrc_system.so': blob_fixup()
        .add_needed('libgui_shim.so'),
    'system_ext/lib/libwfdservice.so': blob_fixup()
        .replace_needed('android.media.audio.common.types-V2-cpp.so', 'android.media.audio.common.types-V4-cpp.so'),
    'system_ext/lib64/lib-imsvideocodec.so': blob_fixup()
        .add_needed('libgui_shim.so'),
    'system_ext/lib64/libwfdnative.so': blob_fixup()
        .add_needed('libbinder_shim.so')
        .add_needed('libinput_shim.so'),
    'vendor/bin/cnss-daemon': blob_fixup()
        .sig_replace('E1 0B 1D 32 E2 07 1F 32', 'A1 09 80 52 E2 07 1F 32'),
    'vendor/bin/hw/vendor.qti.hardware.ifaa@1.0-service': blob_fixup()
        .remove_needed('libhidltransport.so')
        .remove_needed('libhwbinder.so')
        .replace_needed('libhidlbase.so', 'libhidlbase-v32.so'),
    'vendor/bin/pm-service': blob_fixup()
        .add_needed('libutils-v33.so'),
    'vendor/etc/camera/camxoverridesettings.txt': blob_fixup()
        .regex_replace(r'enableOISOptimization=TRUE\n?$', 'enableOISOptimization=TRUE\nmaxNonHfrFps=60\n'),
    'vendor/lib/camera/com.qti.sensormodule.ofilm_s5k3t1sp.bin': blob_fixup()
        .call(pp_patch, S5K3T1SP_60FPS, need_tmp_dir=False),
    'vendor/lib/camera/com.qti.sensormodule.primax_imx350.bin': blob_fixup()
        .call(pp_patch, IMX350_60FPS, need_tmp_dir=False),
    'vendor/lib/camera/com.qti.sensormodule.primax_imx380.bin': blob_fixup()
        .call(pp_patch, IMX380_60FPS, need_tmp_dir=False),
    'vendor/lib/camera/com.qti.tuned.primax_imx380.bin': blob_fixup()
        # Swap the sensor mode 2 and 3 tuning nodes along with the modes
        .sig_replace('54 00 00 00 01 00 03 00', '54 00 00 00 01 00 02 00')
        .sig_replace('6C 00 00 00 01 00 02 00', '6C 00 00 00 01 00 03 00'),
    'vendor/lib/camera/components/com.inv.node.eis.so': blob_fixup()
        .binary_regex_replace(b'system/etc/vstab_db_0_1080p_video_30fps.config',
                              b'vendor/etc/vstab_db_0_1080p_video_30fps.config')
        .binary_regex_replace(b'system/etc/vstab_db_0_4k_video_30fps.config',
                              b'vendor/etc/vstab_db_0_4k_video_30fps.config')
        .binary_regex_replace(b'system/etc/vstab_db_0_720p_video_30fps.config',
                              b'vendor/etc/vstab_db_0_720p_video_30fps.config'),
    (
        'vendor/lib/hw/camera.qcom.so',
        'vendor/lib64/libfastcvdsp_stub.so',
        'vendor/lib64/libscveBlobDescriptor_stub.so',
        'vendor/lib64/libscveCommon.so',
        'vendor/lib64/libscveCommon_stub.so',
        'vendor/lib64/libscveObjectTracker_stub.so',
        'vendor/lib64/libsns_low_lat_stream_stub.so',
        'vendor/lib64/libssc_default_listener.so',
    ): blob_fixup()
        .clear_symbol_version('remote_handle64_close')
        .clear_symbol_version('remote_handle64_invoke')
        .clear_symbol_version('remote_handle64_open')
        .clear_symbol_version('remote_handle_close')
        .clear_symbol_version('remote_handle_invoke')
        .clear_symbol_version('remote_handle_open')
        .clear_symbol_version('remote_register_buf'),
    'vendor/lib/hw/com.qti.chi.override.so': blob_fixup()
        # Select the 60 fps sensor mode for video up to 2160x1216, and for
        # other streams of that size with an aspect ratio of at least 8:5
        .sig_replace('FF E7 DF F8 04 08 78 44 1E F0 0A FF DF F8 00 E8 FE 44 69 46 C1 F8 04 E0 4F F4 BE 7E C1 F8 00 E0 DF F8 F0 17 79 44 DF F8 EC E7 FE 44 06 22 20 90 10 46 72 46 20 9B 23 F0 C0 FA',
                     '1D E0 04 46 5C 98 FF F7 F4 FA 02 28 12 D0 5C 99 0B 68 49 68 B3 F5 07 6F 0C D8 B1 F5 98 6F 09 D8 03 EB 83 00 14 B9 C9 00 88 42 03 D3 63 98 D8 30 59 90 CF E2 00 2C 4E D0 43 E0')
        .sig_replace('D4 F7 A9 FD 00 F0 33 FC 00 28 0A D0', 'D4 F7 A9 FD 00 F0 33 FC A1 E7 0A D0')
        # IsMatchingFrameRate: accept modes at least as fast as requested,
        # faster ones only up to 2160 wide (4K and photos keep 30 fps modes)
        .sig_replace('80 B5 88 B0 0A 46 03 46 07 90 06 91 00 20 05 90 04 90 07 99 91 ED 0E 0A B8 EE 40 0A 8D ED 05 0A 06 99 D1 ED 06 0B B7 EE E0 0B 8D ED 04 0A 9D ED 05 0A 9D ED 04 1A 30 EE 41 0A',
                     '0A 68 83 6B 00 20 B2 F5 07 6F 03 D9 1E 2B 08 BF 01 20 70 47 00 EE 10 3A B8 EE 40 0A D1 ED 06 0B B7 EE E0 1B 31 EE 40 0A B6 EE 00 1A B4 EE C1 0A F1 EE 10 FA 48 BF 01 20 70 47')
        # Don't skip sensor mode 2 of the aux camera, its 60 fps mode
        .sig_replace('9D F8 5E 01 C0 07 00 28 05 D0 FF E7 51 98 02 28 01 D1',
                     '9D F8 5E 01 C0 07 00 28 05 D0 FF E7 51 98 FF 28 01 D1'),
    (
        'vendor/lib/libarcsoft_aiscenedetection.so',
        'vendor/lib/libarcsoft_dualcam_refocus.so',
        'vendor/lib/libarcsoft_hdr_detection.so',
        'vendor/lib/libarcsoft_low_light_hdr.so',
        'vendor/lib/libarcsoft_makeup.so',
        'vendor/lib/libdualcam_optical_zoom_control.so',
        'vendor/lib/libdualcam_video_optical_zoom.so',
        'vendor/lib/libmms_gyro_vstab.so',
        'vendor/lib/libmms_gyro_vstab_auth.so',
        'vendor/lib64/libgf_ca.so',
    ): blob_fixup()
        .replace_needed('libstdc++.so', 'libstdc++_vendor.so'),
    (
        'vendor/lib/libmms_hal_vstab.so',
        'vendor/lib/libmms_warper_vstab.so',
    ): blob_fixup()
        .replace_needed('libstdc++.so', 'libstdc++_vendor.so')
        .add_needed('libui_shim.so')
        .remove_needed('libandroid.so'),
    'vendor/lib64/hw/fingerprint.goodix.sdm845.so': blob_fixup()
        # Linked but unused
        .remove_needed('libbacktrace.so')
        .remove_needed('libkeymaster_messages.so')
        .remove_needed('ld-android.so')
        .remove_needed('libkeystore_binder.so')
        .remove_needed('liblzma.so')
        .remove_needed('libsoftkeymaster.so')
        .remove_needed('libsoftkeymasterdevice.so')
        .remove_needed('libunwind.so')
        .replace_needed('libstdc++.so', 'libstdc++_vendor.so'),
    'vendor/lib64/hw/fingerprint.syna.sdm845.so': blob_fixup()
        .binary_regex_replace(b'/data/fpdata', b'/data/vendor'),
    'vendor/lib64/libgf_hal.so': blob_fixup()
        .replace_needed('libstdc++.so', 'libstdc++_vendor.so')
        .binary_regex_replace(b'/data/gf_data/', b'/data/vendor//'),
    (
        'vendor/lib64/libgoodixhwfingerprint.so',
        'vendor/lib64/libvendor.goodix.hardware.biometrics.fingerprint@2.1.so',
    ): blob_fixup()
        # Linked but unused
        .remove_needed('libbacktrace.so')
        .remove_needed('libkeymaster_messages.so')
        .remove_needed('ld-android.so')
        .remove_needed('libkeystore_binder.so')
        .remove_needed('liblzma.so')
        .remove_needed('libsoftkeymaster.so')
        .remove_needed('libsoftkeymasterdevice.so')
        .remove_needed('libunwind.so')
        .remove_needed('libhidltransport.so')
        .remove_needed('android.hidl.base@1.0.so')
        .replace_needed('libstdc++.so', 'libstdc++_vendor.so')
        .replace_needed('libhidlbase.so', 'libhidlbase-v32.so'),
    (
        'vendor/lib64/libwvhidl.so',
        'vendor/lib64/mediadrm/libwvdrmengine.so',
    ): blob_fixup()
        .add_needed('libcrypto_shim.so'),
    'vendor/lib64/sensors.ssc.so': blob_fixup()
        .sig_replace('4A CD FF 97', '76 00 00 14'),
}  # fmt: skip

module = ExtractUtilsModule(
    'sdm845-common',
    'meizu',
    blob_fixups=blob_fixups,
    lib_fixups=lib_fixups,
    namespace_imports=namespace_imports,
)

if __name__ == '__main__':
    utils = ExtractUtils.device(module)
    utils.run()
