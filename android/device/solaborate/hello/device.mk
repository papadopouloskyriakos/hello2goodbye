# SPDX-License-Identifier: Apache-2.0
HELLO_DEVICE_PATH := device/solaborate/hello
FIREFLY_DEVICE_PATH := device/firefly/rk3288

PRODUCT_SHIPPING_API_LEVEL := 37
PRODUCT_USE_DYNAMIC_PARTITIONS := false
PRODUCT_BUILD_SUPER_PARTITION := false
PRODUCT_BUILD_BOOT_IMAGE := true
PRODUCT_BUILD_RAMDISK_IMAGE := true
PRODUCT_BUILD_VENDOR_BOOT_IMAGE := false
PRODUCT_BUILD_INIT_BOOT_IMAGE := false
PRODUCT_BUILD_RECOVERY_IMAGE := false
PRODUCT_BUILD_USERDATA_IMAGE := true
PRODUCT_OTA_ENFORCE_VINTF_KERNEL_REQUIREMENTS := false

PRODUCT_PACKAGES += \
    init_first_stage \
    ramdisk-build.prop \
    toolbox_ramdisk \
    init.zygote32.rc

PRODUCT_COPY_FILES += \
    $(HELLO_DEVICE_PATH)/prebuilts/zImage:kernel \
    $(HELLO_DEVICE_PATH)/init/fstab.hello:$(TARGET_COPY_OUT_RAMDISK)/fstab.hello \
    $(HELLO_DEVICE_PATH)/init/fstab.hello:$(TARGET_COPY_OUT_VENDOR)/etc/fstab.hello \
    $(HELLO_DEVICE_PATH)/init/init.hello.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/hw/init.hello.rc \
    $(HELLO_DEVICE_PATH)/init/ueventd.hello.rc:$(TARGET_COPY_OUT_VENDOR)/etc/ueventd.rc \
    $(HELLO_DEVICE_PATH)/permissions/hello-hardware.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/hello-hardware.xml

# 1920x1080 at 240 dpi = 1280x720 dp: apps see a large-screen tablet and use their tablet
# layouts; text stays readable across a room.
PRODUCT_VENDOR_PROPERTIES += \
    ro.zygote=zygote32 \
    ro.sf.lcd_density=240 \
    ro.com.android.dataroaming=false \
    ro.config.batteryless=true

# adb on the USB port by default: the build adds persist.sys.usb.config=adb to the system
# build.prop of debuggable builds by itself. (Set from the vendor build.prop it was denied:
# vendor_init may not set system properties.)

PRODUCT_PACKAGES += \
    android.hardware.health-service.example \
    android.hardware.power-service.example \
    android.hardware.memtrack-service.example \
    android.hardware.lights-service.hello \
    android.hardware.security.keymint-service.nonsecure \
    com.android.hardware.gatekeeper.nonsecure \
    com.android.hardware.audio \
    hello-audio-route \
    tinyplay \
    tinymix \
    tinypcminfo \
    tinycap

PRODUCT_PACKAGES += hello-bootwatch
PRODUCT_PACKAGES_DEBUG += hello-diag.sh

# Home screen for a meeting room (home/): the video call apps, today's video meetings from the
# calendar and a field for meeting links, light and dark skin, usable with the IR remote's D-pad
# or a pointer. It replaces Launcher3 (Quickstep), which is left out of the build (home/Android.bp
# overrides): without a navigation bar, Launcher3's taskbar code crashed at every start
# (2026-12-05). There is no recent apps screen; the home screen lists every app.
PRODUCT_PACKAGES += Hello2goodbyeHome
PRODUCT_COPY_FILES += \
    $(HELLO_DEVICE_PATH)/permissions/privapp-permissions-hello2goodbye-home.xml:$(TARGET_COPY_OUT_PRODUCT)/etc/permissions/privapp-permissions-hello2goodbye-home.xml \
    $(HELLO_DEVICE_PATH)/permissions/default-permissions-hello2goodbye-home.xml:$(TARGET_COPY_OUT_PRODUCT)/etc/default-permissions/default-permissions-hello2goodbye-home.xml

# Fresh-install settings for a TV-top device (overlay-settings/): the screen stays on for 30
# minutes without input instead of one.
PRODUCT_PACKAGES += Hello2goodbyeSettingsDefaults
# Notification access for the home app's incoming-call light (overlay-framework/)
PRODUCT_PACKAGES += Hello2goodbyeFrameworkDefaults

# Camera: pipeline setup and 3A (hello-camerad), presented to apps through AOSP's external camera
# service, patched for the ISP's multi-planar NV12 output (android/aosp-patches)
PRODUCT_PACKAGES += \
    hello-camerad \
    android.hardware.camera.provider-V1-external-service
PRODUCT_COPY_FILES += \
    $(HELLO_DEVICE_PATH)/camera/external_camera_config.xml:$(TARGET_COPY_OUT_VENDOR)/etc/external_camera_config.xml \
    $(HELLO_DEVICE_PATH)/camera/media_profiles_V1_0.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_profiles_V1_0.xml \
    frameworks/native/data/etc/android.hardware.camera.front.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.camera.front.xml

# Wi-Fi (station only)
PRODUCT_PACKAGES += \
    android.hardware.wifi-service \
    wpa_supplicant
PRODUCT_VENDOR_PROPERTIES += \
    wifi.interface=wlan0
PRODUCT_COPY_FILES += \
    $(HELLO_DEVICE_PATH)/wifi/wpa_supplicant.conf:$(TARGET_COPY_OUT_VENDOR)/etc/wifi/wpa_supplicant.conf \
    frameworks/native/data/etc/android.hardware.wifi.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.wifi.xml

# Bluetooth: AP6356S on UART0 (hci_bcm, patch file brcm/BCM4356A2.hcd), AOSP HAL over the kernel's
# HCI user channel, as on AOSP's db845c. Profiles default to off; start with LE and HID host
# (keyboards, air-mice). Audio profiles wait until the Bluetooth audio path is checked.
PRODUCT_PACKAGES += android.hardware.bluetooth-service.default
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.bluetooth.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.bluetooth.xml \
    frameworks/native/data/etc/android.hardware.bluetooth_le.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.bluetooth_le.xml
PRODUCT_PRODUCT_PROPERTIES += \
    bluetooth.profile.gatt.enabled=true \
    bluetooth.profile.hid.host.enabled=true

# Shared memory through memfd: the mainline kernel has no ashmem. From the product build.prop,
# which init applies with its own rights (vendor_init may not set it; from init.hello.rc it was
# denied).
PRODUCT_PRODUCT_PROPERTIES += sys.use_memfd=true

# Log buffer sizes cannot be raised from the build: Android 17's logd ignores ro.logd.size* and
# persist.logd.size* except on automotive and desktop builds (system/logging/logd/LogSize.cpp,
# b/196856709) and keeps 256 KiB per buffer. For a longer log, run `logcat -G 4M` (until reboot).

# Codec2 services: FFmpeg with the RK3288 hardware decoder (from the Firefly port), and the
# hardware H.264 encoder (codec2/). The vendor codec list includes both.
PRODUCT_PACKAGES += \
    android.hardware.media.c2-service-firefly \
    firefly-vpu-probe \
    firefly-hwdecode \
    android.hardware.media.c2-service-hello
PRODUCT_COPY_FILES += \
    $(HELLO_DEVICE_PATH)/codec2/media_codecs.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_codecs.xml \
    $(FIREFLY_DEVICE_PATH)/media/media_codecs_firefly.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_codecs_firefly.xml \
    $(HELLO_DEVICE_PATH)/codec2/media_codecs_hello.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_codecs_hello.xml

# Input surfaces (screen recording, MediaRecorder from a surface) made by the framework, as on
# AOSP's reference boards (cuttlefish, dragonboard, yukawa, goldfish). The default asks for the
# OMX input surface, and with no OMX service screenrecord crashed in CCodec::createInputSurface.
PRODUCT_VENDOR_PROPERTIES += debug.stagefright.c2inputsurface=-1

$(call inherit-product, $(SRC_TARGET_DIR)/product/updatable_apex.mk)
# App heap sizes for 2 GB of RAM. The Firefly port's 1 GB profile gives apps 80 MB, below the 96 MB
# that CTS (ActivityManagerMemoryClassTest) requires for an extra-large screen at 240 dpi, which is
# what the HELLO reports on a 1920x1080 TV (1280x720 dp).
$(call inherit-product, frameworks/native/build/tablet-10in-xhdpi-2048-dalvik-heap.mk)
# Low-memory killer: when memory is merely short (below lmkd's high watermark, no thrashing or swap
# shortage) take only cached apps (adj 900 and up), not the previous-app range from 701. lmkd adds
# each zone's lowmem reserve to its watermarks (system/memory/lmkd/lmkd.cpp calc_zone_watermarks);
# on this 32-bit board the Normal zone holds 40 MB in reserve against the 1.25 GiB HighMem zone,
# which the kernel's reclaim does not aim for, so lmkd found memory short with ~1 GB of file cache
# and killed the hidden WebView renderer of Google's sign-in page (adj 701; 2026-12-03).
PRODUCT_VENDOR_PROPERTIES += ro.lmk.lowmem_min_oom_score=900
$(call inherit-product, $(FIREFLY_DEVICE_PATH)/graphics/graphics.mk)
# With no TV on the HDMI port, drm_hwcomposer keeps the primary display as a placeholder. Our patch
# (aosp-patches/drm_hwcomposer-0001) gives it the last mode the TV ran in; this is the size before
# any TV was seen, so that apps lay out as on the TV and get no configuration change when it comes.
PRODUCT_VENDOR_PROPERTIES += ro.vendor.hwc.drm.headless_mode=1920x1080
# ALSA ring twice the audio HAL's buffer (4 periods of 512 frames for 1024-frame HAL buffers,
# system/media alsa_utils profile_fill_builtin_device_info): the primary stream reads and writes ALSA
# directly from a thread without real-time priority (aosp-patches/hardware-interfaces-0005), and a
# capture ring only one buffer deep is overwritten whenever that thread is late by a few ms.
PRODUCT_VENDOR_PROPERTIES += ro.hardware.audio.tinyalsa.period_size_multiplier=2

# Boot animation: the hello2goodbye wordmark (bootanimation/make-bootanimation.py)
PRODUCT_COPY_FILES += \
    $(HELLO_DEVICE_PATH)/bootanimation/bootanimation.zip:$(TARGET_COPY_OUT_PRODUCT)/media/bootanimation.zip

DEVICE_PACKAGE_OVERLAYS += $(HELLO_DEVICE_PATH)/overlay
PRODUCT_AAPT_CONFIG := normal large xlarge hdpi xhdpi
PRODUCT_AAPT_PREF_CONFIG := hdpi

PRODUCT_SYSTEM_PROPERTIES += ro.adb.secure=1
PRODUCT_PRODUCT_PROPERTIES += ro.setupwizard.mode=DISABLED
# A shared meeting-room device: no lock screen. Read when the lock settings database is created
# (first boot with a fresh /data); LockSettingsService.
PRODUCT_PRODUCT_PROPERTIES += ro.lockscreen.disable.default=true

PRODUCT_COPY_FILES += \
    $(HELLO_DEVICE_PATH)/audio/audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_policy_configuration.xml \
    $(HELLO_DEVICE_PATH)/audio/audio_effects_config.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_effects_config.xml \
    frameworks/av/services/audiopolicy/config/bluetooth_audio_policy_configuration_7_0.xml:$(TARGET_COPY_OUT_VENDOR)/etc/bluetooth_audio_policy_configuration_7_0.xml \
    frameworks/av/services/audiopolicy/config/r_submix_audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/r_submix_audio_policy_configuration.xml \
    frameworks/av/services/audiopolicy/config/audio_policy_volumes.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_policy_volumes.xml \
    frameworks/av/services/audiopolicy/config/default_volume_tables.xml:$(TARGET_COPY_OUT_VENDOR)/etc/default_volume_tables.xml \
    $(HELLO_DEVICE_PATH)/input/gpio_ir_recv.kl:$(TARGET_COPY_OUT_VENDOR)/usr/keylayout/gpio_ir_recv.kl

# Fixed landscape: the HELLO always drives a TV.
PRODUCT_SYSTEM_PROPERTIES += \
    persist.sys.rotation=landscape \
    ro.surface_flinger.primary_display_orientation=ORIENTATION_0 \
    persist.device_config.activity_manager.max_cached_processes=8 \
    persist.device_config.activity_manager.max_phantom_processes=16

# Device-specific files taken from the owner's own stock backup (Wi-Fi firmware and calibration);
# see android/extract-files.sh. Not distributed: a release build leaves them out, and its
# installer adds them from the unit it installs on (android/release/).
ifneq ($(HELLO_RELEASE),true)
$(call inherit-product-if-exists, vendor/solaborate/hello/hello-vendor.mk)
endif
