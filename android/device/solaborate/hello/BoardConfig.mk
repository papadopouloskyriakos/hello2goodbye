# SPDX-License-Identifier: Apache-2.0
#
# Board configuration for the Solaborate HELLO. Graphics (Mesa Panfrost, minigbm, drm_hwcomposer)
# and the Codec2 FFmpeg service come from the Firefly-RK3288 Android port, which must be installed
# into the same tree (device/firefly/rk3288). Audio uses AOSP's default HAL (device.mk).
HELLO_DEVICE_PATH := device/solaborate/hello
FIREFLY_DEVICE_PATH := device/firefly/rk3288

include build/make/target/board/BoardConfigMainlineCommon.mk

TARGET_ARCH := arm
TARGET_ARCH_VARIANT := armv7-a-neon
TARGET_CPU_VARIANT := cortex-a15
TARGET_CPU_ABI := armeabi-v7a
TARGET_CPU_ABI2 := armeabi
TARGET_SUPPORTS_32_BIT_APPS := true
TARGET_SUPPORTS_64_BIT_APPS := false
TARGET_ENABLE_MEDIADRM_64 := false

TARGET_BOARD_PLATFORM := rk3288
TARGET_BOOTLOADER_BOARD_NAME := solaborate-hello
TARGET_NO_BOOTLOADER := true
TARGET_NO_RECOVERY := true
TARGET_NO_KERNEL := false
# Built by `kernel/build-test-kernel.sh --android` in the hello2goodbye repository.
TARGET_PREBUILT_KERNEL := $(HELLO_DEVICE_PATH)/prebuilts/zImage
BOARD_PREBUILT_DTBIMAGE_DIR := $(HELLO_DEVICE_PATH)/prebuilts

# U-Boot loads zImage, ramdisk.img and the device tree from a FAT partition through extlinux.
BOARD_BOOT_HEADER_VERSION := 2
BOARD_INCLUDE_DTB_IN_BOOTIMG := true
BOARD_KERNEL_BASE := 0x00000000
BOARD_KERNEL_PAGESIZE := 4096
BOARD_KERNEL_OFFSET := 0x02008000
BOARD_RAMDISK_OFFSET := 0x06000000
BOARD_DTB_OFFSET := 0x01f00000
BOARD_MKBOOTIMG_ARGS += --header_version $(BOARD_BOOT_HEADER_VERSION)
BOARD_MKBOOTIMG_ARGS += --kernel_offset $(BOARD_KERNEL_OFFSET)
BOARD_MKBOOTIMG_ARGS += --ramdisk_offset $(BOARD_RAMDISK_OFFSET)
BOARD_MKBOOTIMG_ARGS += --dtb_offset $(BOARD_DTB_OFFSET)
# Only for boot.img, which the HELLO does not boot: the command line in use is the APPEND line of
# extlinux.conf, written by android/write-emmc.sh.
BOARD_KERNEL_CMDLINE := console=ttyS2,115200n8 console=tty1
BOARD_KERNEL_CMDLINE += androidboot.hardware=hello
BOARD_KERNEL_CMDLINE += androidboot.verifiedbootstate=orange androidboot.flash.locked=0
BOARD_KERNEL_CMDLINE += firmware_class.path=/vendor/firmware
# ISP main path behaves like a webcam for the camera service (kernel/patches/0002)
BOARD_KERNEL_CMDLINE += rockchip_isp1.webcam_mode=1
BOARD_RAMDISK_USE_LZ4 := false
BOARD_USES_GENERIC_KERNEL_IMAGE :=
BOARD_BOOTIMAGE_PARTITION_SIZE := 67108864

# Static GPT partitions, names matching init/fstab.hello. No AVB, A/B, dynamic partitions or
# encryption in this alpha.
BOARD_AVB_ENABLE := false
BOARD_USES_SYSTEM_OTHER_ODEX := false
BOARD_FLASH_BLOCK_SIZE := 4096
TARGET_USERIMAGES_USE_EXT4 := true
TARGET_USERIMAGES_SPARSE_EXT_DISABLED := true
BOARD_SYSTEMIMAGE_FILE_SYSTEM_TYPE := ext4
# 1024 MiB: the system files take about 700 MB. Until 2026-12-03 it was 1536 MiB; the space went to
# product, which holds the optional Google apps (see android/README.md).
BOARD_SYSTEMIMAGE_PARTITION_SIZE := 1073741824
TARGET_COPY_OUT_SYSTEM_EXT := system_ext
BOARD_SYSTEM_EXTIMAGE_FILE_SYSTEM_TYPE := ext4
BOARD_SYSTEM_EXTIMAGE_PARTITION_SIZE := 268435456
TARGET_COPY_OUT_PRODUCT := product
BOARD_PRODUCTIMAGE_FILE_SYSTEM_TYPE := ext4
BOARD_PRODUCTIMAGE_PARTITION_SIZE := 939524096
TARGET_COPY_OUT_VENDOR := vendor
BOARD_VENDORIMAGE_FILE_SYSTEM_TYPE := ext4
BOARD_VENDORIMAGE_PARTITION_SIZE := 268435456
BOARD_USES_METADATA_PARTITION := true
BOARD_USERDATAIMAGE_FILE_SYSTEM_TYPE := ext4
BOARD_USERDATAIMAGE_PARTITION_SIZE := 4294967296

# Wi-Fi: AP6356S (BCM4356) with the mainline brcmfmac driver, plain nl80211. The vendor HAL and the
# supplicant's driver-command library are AOSP's generic nl80211 ones from the emulator.
BOARD_WLAN_DEVICE := emulator
BOARD_HOSTAPD_DRIVER := NL80211
BOARD_WPA_SUPPLICANT_DRIVER := NL80211
BOARD_HOSTAPD_PRIVATE_LIB := //device/generic/goldfish/wifi/wpa_supplicant_8_lib:lib_driver_cmd_simulated
BOARD_WPA_SUPPLICANT_PRIVATE_LIB := //device/generic/goldfish/wifi/wpa_supplicant_8_lib:lib_driver_cmd_simulated
WPA_SUPPLICANT_VERSION := VER_0_8_X
WIFI_DRIVER_FW_PATH_PARAM := "/dev/null"
WIFI_DRIVER_FW_PATH_STA := "/dev/null"
WIFI_DRIVER_FW_PATH_AP := "/dev/null"
WIFI_HAL_INTERFACE_COMBINATIONS := {{{STA}, 1}}

BOARD_HAVE_BLUETOOTH := true

DEVICE_MANIFEST_FILE := $(FIREFLY_DEVICE_PATH)/manifest.xml
DEVICE_MANIFEST_FILE += $(HELLO_DEVICE_PATH)/camera/android.hardware.camera.provider-V1-external-service.xml
DEVICE_MATRIX_FILE := $(FIREFLY_DEVICE_PATH)/compatibility_matrix.xml
DEVICE_FRAMEWORK_COMPATIBILITY_MATRIX_FILE += $(FIREFLY_DEVICE_PATH)/media/framework-compatibility-matrix.xml
DEVICE_FRAMEWORK_COMPATIBILITY_MATRIX_FILE += $(HELLO_DEVICE_PATH)/codec2/framework-compatibility-matrix.xml
BOARD_VENDOR_SEPOLICY_DIRS += $(FIREFLY_DEVICE_PATH)/sepolicy/vendor
BOARD_VENDOR_SEPOLICY_DIRS += $(HELLO_DEVICE_PATH)/sepolicy

include $(FIREFLY_DEVICE_PATH)/graphics/BoardConfigGraphics.mk
