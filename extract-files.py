#!/usr/bin/env -S PYTHONPATH=../../../tools/extract-utils python3
#
# SPDX-FileCopyrightText: 2025 The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#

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
