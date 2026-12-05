# SPDX-License-Identifier: Apache-2.0
#
# Optional Google apps (Google Play services, Play Store) from MindTheGapps, built into the
# product partition. Used only when the owner has put MindTheGapps' build tree at vendor/gapps
# (branch cinnamonbun for Android 17; see android/README.md). Google's apps are not part of
# hello2goodbye and are never distributed with it.
#
# MindTheGapps' own arm/arm-vendor.mk adds everything it carries (the Google app, speech
# services, TalkBack, Family Link, Wellbeing, setup wizard, backup restore: about 700 MB). For a
# meeting-room device only the core is taken here; the rest can be installed from the Play Store.

PRODUCT_SOONG_NAMESPACES += \
    vendor/gapps/arm \
    vendor/gapps/common \
    vendor/gapps/overlay

# Google Play services (delivered as an APEX), Google Services Framework, Play Store
PRODUCT_PACKAGES += \
    com.google.android.gmssystem.prodvic \
    GoogleServicesFramework \
    Phonesky

# Calendar and contacts sync for a Google account (meeting rooms live in calendars), and the
# partner setup service some Google apps expect
PRODUCT_PACKAGES += \
    GoogleCalendarSyncAdapter \
    GoogleContactsSyncAdapter \
    GooglePartnerSetup

# Location from Wi-Fi networks, which Google Play services provide (the HELLO has no GPS). Apps
# asking for location (Teams) imply this feature, and the Play Store hides them without it.
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.location.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.location.xml

# Calendar permissions for Google's calendar sync adapter, which MindTheGapps does not grant
PRODUCT_COPY_FILES += \
    device/solaborate/hello/permissions/default-permissions-hello2goodbye-gapps.xml:$(TARGET_COPY_OUT_PRODUCT)/etc/default-permissions/default-permissions-hello2goodbye-gapps.xml

# Permissions, system configuration and overlays that belong to the apps above
PRODUCT_PACKAGES += \
    allowed_apex_com.google.android.gmssystem.xml \
    default-permissions-google.xml \
    default-permissions-mtg.xml \
    gapps.rc \
    gms_fsverity_cert.der \
    google-hiddenapi-package-allowlist.xml \
    google.xml \
    privapp-permissions-google-product.xml \
    privapp-permissions-google-system_ext.xml \
    privapp-permissions-mtg.xml \
    sysconfig-mtg.xml \
    GmsOverlay \
    GmsSettingsOverlay \
    GmsSettingsProviderOverlay
