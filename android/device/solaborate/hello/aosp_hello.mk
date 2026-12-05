# SPDX-License-Identifier: Apache-2.0
#
# Solaborate HELLO (first generation): RK3288, 2 GiB RAM, attached to a TV over HDMI and used for
# video calls. Large-screen (tablet) profile, not Android TV: the meeting apps are phone and tablet
# apps, and an Android TV build would hide them (see docs/android-port.md).
#
# Composed from AOSP's handheld building blocks without telephony. generic_system.mk is not used:
# it is meant for generic system images and enforces their layout rules.
$(call inherit-product, $(SRC_TARGET_DIR)/product/handheld_system.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/languages_default.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/handheld_system_ext.mk)
# Product partition as in AOSP's generic_no_telephony.mk (handheld_product.mk), plus the parts of
# aosp_product.mk that are not about telephony. aosp_product.mk itself adds the Phone (Dialer) and
# Messaging apps and an APN list, which have nothing to work with on the HELLO.
$(call inherit-product, $(SRC_TARGET_DIR)/product/handheld_product.mk)
$(call inherit-product-if-exists, frameworks/base/data/sounds/AllAudio.mk)
PRODUCT_PRODUCT_PROPERTIES += \
    ro.config.ringtone?=Ring_Synth_04.ogg \
    ro.config.notification_sound?=pixiedust.ogg
PRODUCT_PACKAGES += \
    initial-package-stopped-states-aosp.xml \
    PhotoTable \
    preinstalled-packages-platform-aosp-product.xml \
    ThemePicker
$(call inherit-product, $(SRC_TARGET_DIR)/product/media_vendor.mk)
$(call inherit-product, device/solaborate/hello/device.mk)

# Public release (android/release/build-release.sh sets HELLO_RELEASE=true): nothing in the images
# that may not be redistributed (no Google apps, no files from a stock backup, no adb key), and no
# root debugging: a userdebug build with ro.debuggable=0, so adbd is off until it is switched on in
# Developer options, and the network adb and flight recorder of debuggable builds
# (bootwatch/hello-bootwatch.rc) stay off. The release installer adds the unit's own files.
ifeq ($(HELLO_RELEASE),true)
HELLO_GAPPS := false
PRODUCT_NOT_DEBUGGABLE_IN_USERDEBUG := true
endif

# Optional Google apps: only when MindTheGapps is present at vendor/gapps (see gapps.mk).
# HELLO_GAPPS=false builds without them even then.
ifneq ($(wildcard vendor/gapps/arm/Android.bp),)
HELLO_GAPPS ?= true
endif
ifeq ($(HELLO_GAPPS),true)
$(call inherit-product, device/solaborate/hello/gapps.mk)
endif

PRODUCT_PACKAGES += \
    netutils-wrapper-1.0 \
    libaudiopolicyengineconfigurable \
    libpolicy-subsystem \
    android.software.credentials.prebuilt.xml \
    LiveWallpapersPicker

PRODUCT_NAME := aosp_hello
PRODUCT_DEVICE := hello
PRODUCT_BRAND := hello2goodbye
PRODUCT_MODEL := HELLO
PRODUCT_MANUFACTURER := Solaborate
PRODUCT_CHARACTERISTICS := tablet
PRODUCT_LOCALES := en_US
