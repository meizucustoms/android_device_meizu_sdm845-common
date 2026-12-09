#!/usr/bin/env -S PYTHONPATH=../../../tools/extract-utils python3
#
# SPDX-FileCopyrightText: 2025 The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#

import struct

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


def blob_fixup_imx380_1080p60(ctx, file, file_path, *args, **kwargs):
    # ParameterParser binary: 64-byte descriptors {id, name, ?, offset, size}
    # at 0xC4, data at 0x2B484. Sensor mode N uses ids 0x12 + 0x180 * N.
    with open(file_path, 'rb') as f:
        data = bytearray(f.read())

    table, base = 0xC4, 0x2B484
    desc = {}
    for o in range(table, base, 64):
        (i,) = struct.unpack_from('<I', data, o)
        name = data[o + 4 : o + 52].split(b'\0')[0].decode()
        off, size = struct.unpack_from('<2I', data, o + 56)
        desc[i] = (name, base + off, size)

    def regs(mode):
        name, off, size = desc[0x17 + 0x180 * mode]
        assert name == 'regSetting'
        result = {}
        for k in range(size // 40):
            entry = struct.unpack_from('<10I', data, off + 4 + k * 40)
            result[entry[1]] = desc[entry[3]][1]
        return result

    def patch(off, fmt, old, new):
        assert struct.unpack_from(fmt, data, off) == old
        struct.pack_into(fmt, data, off, *new)

    # Mode 2 (2024x1520@30, unused) becomes the 1280x720@120 HFR mode 3
    regs2, regs3 = regs(2), regs(3)
    for addr, off in regs3.items():
        data[regs2[addr] : regs2[addr] + 4] = data[off : off + 4]
    mode2, mode3 = 0x2BBE1, 0x2BC55  # frameRate of the resolution data
    data[mode2 - 28 : mode2 + 8] = data[mode3 - 28 : mode3 + 8]
    stream2, stream3 = desc[0x314][1], desc[0x494][1]
    data[stream2 : stream2 + 64] = data[stream3 : stream3 + 64]
    patch(desc[0x493][1], '<I', (0,), (1,))  # mode 2 capability: HFR

    # Mode 3 becomes a non-binned 3840x2160@60 crop (the 4K mode 1 window)
    # of the full size mode 0 readout. The sensor needs a 25% faster pixel
    # clock for it (PLL 1200 -> 1500 MHz) and a 5609 Mbps CSI link. Drop its
    # PDAF stream, PD processing can't keep up with 60 fps.
    regs0, regs1 = regs(0), regs(1)
    window = [*range(0x0344, 0x0350), *range(0x0408, 0x0410), *range(0x38B4, 0x38BC)]
    for addr, off in regs3.items():
        src = regs1[addr] if addr in window else regs0[addr]
        data[off : off + 4] = data[src : src + 4]
    for addr, value in {
        0x0307: 0xFA,  # PLL multiplier: 200 -> 250
        0x030F: 0x99, 0x0820: 0x15, 0x0821: 0xE9,  # CSI rate: 5609 Mbps
        0x0340: 0x08, 0x0341: 0xA8,  # frame length lines: 2216
        0x0202: 0x08, 0x0203: 0x80,  # coarse integration time
    }.items():
        struct.pack_into('<I', data, regs3[addr], value)
    patch(mode3 - 36, '<I', (2,), (1,))  # stream count: no PDAF
    patch(mode3 - 28, '<2I', (2976, 1344), (4512, 2216))  # line/frame length
    patch(mode3 - 12, '<3I', (240000000, 2, 2), (560900000, 1, 1))  # pixel clock, binning
    patch(mode3, '<d', (120.0,), (60.01,))  # frameRate
    patch(stream3 + 8, '<4I', (368, 396, 1280, 720), (96, 432, 3840, 2160))
    patch(stream3 + 48, '<I', (1280,), (3840,))  # PDAF stream width
    patch(desc[0x613][1], '<I', (1,), (0,))  # mode 3 capability: NORMAL

    with open(file_path, 'wb') as f:
        f.write(data)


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
    'system_ext/etc/permissions/qcrilhook.xml': blob_fixup()
        .regex_replace('/product/framework/', '/system_ext/framework/'),
    'system_ext/lib/libwfdmmsrc_system.so': blob_fixup()
        .add_needed('libgui_shim.so'),
    'system_ext/lib/libwfdservice.so': blob_fixup()
        .replace_needed('android.media.audio.common.types-V2-cpp.so', 'android.media.audio.common.types-V4-cpp.so'),
    'system_ext/lib64/lib-imsvideocodec.so': blob_fixup()
        .add_needed('libgui_shim.so'),
    'system_ext/lib64/libwfdnative.so': blob_fixup()
        .add_needed('libbinder_shim.so')
        .add_needed('libinput_shim.so'),
    'vendor/lib64/vendor.qti.hardware.fm@1.0_vendor.so': blob_fixup()
        .add_needed('libhidlbase_shim.so')
        .add_needed('libbase_shim.so'),
    'vendor/bin/pm-service': blob_fixup()
        .add_needed('libutils-v33.so'),
    'vendor/bin/cnss-daemon': blob_fixup()
        .sig_replace('E1 0B 1D 32 E2 07 1F 32', 'A1 09 80 52 E2 07 1F 32'),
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
        'vendor/lib/libmms_hal_vstab.so',
        'vendor/lib/libmms_warper_vstab.so',
        'vendor/lib64/libgf_ca.so',
    ): blob_fixup()
        .replace_needed('libstdc++.so', 'libstdc++_vendor.so'),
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
        .replace_needed('libhidlbase.so', 'libhidlbase-v32.so')
        .replace_needed('libstdc++.so', 'libstdc++_vendor.so'),
    'vendor/bin/hw/vendor.qti.hardware.ifaa@1.0-service': blob_fixup()
        .remove_needed('libhidltransport.so')
        .remove_needed('libhwbinder.so')
        .replace_needed('libhidlbase.so', 'libhidlbase-v32.so'),
    'vendor/lib/soundfx/libequalizerMz.so': blob_fixup()
        # Linked but unused
        .remove_needed('libaudioclient.so')
        .remove_needed('libmedia.so'),
    'vendor/lib64/libgf_hal.so': blob_fixup()
        .replace_needed('libstdc++.so', 'libstdc++_vendor.so')
        .binary_regex_replace(b'/data/gf_data/', b'/data/vendor//'),
    (
        'vendor/lib/libmms_hal_vstab.so',
        'vendor/lib/libmms_warper_vstab.so',
    ): blob_fixup()
        .add_needed('libui_shim.so')
        .remove_needed('libandroid.so'),
    'vendor/lib64/hw/fingerprint.syna.sdm845.so': blob_fixup()
        .binary_regex_replace(b'/data/fpdata', b'/data/vendor'),
    'vendor/etc/camera/camxoverridesettings.txt': blob_fixup()
        .regex_replace(r'enableOISOptimization=TRUE\n?$', 'enableOISOptimization=TRUE\nmaxNonHfrFps=60\n'),
    'vendor/lib/camera/com.qti.sensormodule.primax_imx380.bin': blob_fixup()
        .call(blob_fixup_imx380_1080p60, need_tmp_dir=False),
    'vendor/lib/camera/com.qti.tuned.primax_imx380.bin': blob_fixup()
        # Swap the sensor mode 2 and 3 tuning nodes along with the modes
        .sig_replace('54 00 00 00 01 00 03 00', '54 00 00 00 01 00 02 00')
        .sig_replace('6C 00 00 00 01 00 02 00', '6C 00 00 00 01 00 03 00'),
    'vendor/lib/hw/com.qti.chi.override.so': blob_fixup()
        # Select the 60 fps sensor mode for up to 2160x1216 wide streams
        .sig_replace('FF E7 DF F8 04 08 78 44 1E F0 0A FF DF F8 00 E8 FE 44 69 46 C1 F8 04 E0 4F F4 BE 7E C1 F8 00 E0 DF F8 F0 17 79 44 DF F8 EC E7 FE 44 06 22 20 90 10 46 72 46 20 9B 23 F0 C0 FA',
                     '1D E0 04 46 5C 98 FF F7 F4 FA 02 28 12 D0 5C 99 0B 68 49 68 B3 F5 07 6F 0C D8 B1 F5 98 6F 09 D8 03 EB C3 00 C1 EB 01 11 88 42 03 D3 63 98 D8 30 59 90 CF E2 00 2C 4E D0 43 E0')
        .sig_replace('D4 F7 A9 FD 00 F0 33 FC 00 28 0A D0', 'D4 F7 A9 FD 00 F0 33 FC A1 E7 0A D0'),
    'vendor/lib/camera/components/com.inv.node.eis.so': blob_fixup()
        .binary_regex_replace(b'system/etc/vstab_db_0_1080p_video_30fps.config',
                              b'vendor/etc/vstab_db_0_1080p_video_30fps.config')
        .binary_regex_replace(b'system/etc/vstab_db_0_1080p_video_60fps.config',
                              b'vendor/etc/vstab_db_0_1080p_video_60fps.config')
        .binary_regex_replace(b'system/etc/vstab_db_0_4k_video_30fps.config',
                              b'vendor/etc/vstab_db_0_4k_video_30fps.config')
        .binary_regex_replace(b'system/etc/vstab_db_0_720p_video_30fps.config',
                              b'vendor/etc/vstab_db_0_720p_video_30fps.config')
        .binary_regex_replace(b'system/etc/vstab_db_1_1080p_video_30fps.config',
                              b'vendor/etc/vstab_db_1_1080p_video_30fps.config')
        .binary_regex_replace(b'system/etc/vstab_db_1_720p_video_30fps.config',
                              b'vendor/etc/vstab_db_1_720p_video_30fps.config'),
    'vendor/lib/soundfx/liblivemusicMz.so': blob_fixup()
        .add_needed('liblog.so'),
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
    'vendor/lib64/sensors.ssc.so': blob_fixup()
        .sig_replace('4A CD FF 97', '76 00 00 14'),
    ('vendor/lib64/libwvhidl.so', 'vendor/lib64/mediadrm/libwvdrmengine.so'): blob_fixup()
        .add_needed('libcrypto_shim.so'),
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
