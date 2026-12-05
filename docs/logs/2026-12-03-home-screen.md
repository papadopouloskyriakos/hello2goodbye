# 2026-12-03: a home screen for the remote

Device: Android 17 from eMMC, SELinux enforcing. Input for these tests: key events injected with
`input keyevent` (the same key codes the IR remote's key table produces), screenshots with
`screencap`.

## Problem

The build's home screen was AOSP's Launcher3 in its tablet form: an empty workspace, a Google
search bar (there is no Google app in this build), four apps in the dock, and every other app,
Zoom included, in a drawer that opens with an upward swipe. With D-pad keys, Enter or Tab nothing
on the home screen took focus or opened, so with the remote alone Zoom could not be reached.

## Change

A small home app of our own, `android/device/solaborate/hello/home/` (`Hello2goodbyeHome`,
package `org.hello2goodbye.home`, SDK APIs only):

- the time and date at the top, then every app that has a launcher entry as a large tile (icon
  and name), in alphabetical order, six per row on the TV;
- the D-pad moves a frame from tile to tile, OK opens the app, MENU (or a long click) opens the
  app's page in Settings, where it can be stopped or uninstalled; a pointer click opens the app;
- Back on the home screen does nothing; Home while already home goes back to the first tile;
- the list follows installs and removals.

It is a privileged app on the product partition with priority 2 on its HOME filter. Android
resolves the home screen to the HOME activity with the highest priority, and the role controller
uses the same rule for the default home app (`HomeRoleBehavior.getFallbackHolderAsUser`); only
privileged apps may raise that priority. Launcher3 stays installed: it provides the recent apps
screen and the taskbar.

## Tests

As an app installed with `adb install` and made the home app with `cmd role add-role-holder`
(no partition written):

- tiles, clock and date shown; RIGHT, RIGHT, DOWN moved the frame to the expected tile;
- OK on Clock opened the Clock app, Back returned to the home screen, Back there did nothing,
  MENU opened the Clock's page in Settings, Home returned;
- the first layout clipped the sixth column at the right edge by about 12 dp; the tiles now fill
  their column (`stretchMode="columnWidth"`).

Installed in the product image (the image differs from the installed one only in this app and the
build date in `build.prop`, compared file by file against `/product` on the device):

- `pm path`: `/product/priv-app/Hello2goodbyeHome/Hello2goodbyeHome.apk`, flags `SYSTEM`,
  `PRIVILEGED`, `PRODUCT`;
- after the reboot the device started on the new home screen; the home role still named
  Launcher3, which had held it before. `cmd role remove-role-holder android.app.role.HOME
  com.android.launcher3` made the role controller fall back to `org.hello2goodbye.home`, which is
  what a freshly installed system chooses;
- the recent apps key opens Launcher3's recent apps screen over the new home screen, and Home
  returns to it; no crashes in the log.

Not yet done: pressing the real remote's keys and moving a real air mouse over it (needs a person
at the device).

## Phone and Messaging removed

The tiles also showed Phone and Messaging. The HELLO has no telephony, and the product makefile
meant to leave it out, but it inherited AOSP's `aosp_product.mk`, which adds AOSP's telephony
product apps. The product partition is now composed like AOSP's own `generic_no_telephony.mk`
(`handheld_product.mk`), plus the parts of `aosp_product.mk` that are not about telephony
(sounds, ringtone defaults, Photo Table, the wallpaper picker).

The new product image differs from the installed one by: no Dialer, Messaging (with its two
native libraries) and IMS entitlement apps, their permission files, the APN list, and one property
the vendor partition already overrides (`ro.com.android.dataroaming`). The system, system_ext and
vendor build outputs did not change.

After installing it: boot to `boot_completed` in 52 s, SELinux enforcing, the three packages gone
(`pm path` empty), no default phone or SMS app, the home screen without the two tiles, no crashes.

## Screen timeout for a fresh install

AOSP's default turns the screen off after one minute without input; on the HELLO that also
switches off the HDMI signal, so the TV loses its picture between two button presses. The unit
used here never showed it, because the screen had been set to stay on at runtime for testing.
The build now carries an overlay for SettingsProvider
(`android/device/solaborate/hello/overlay-settings/`) that sets the default to 30 minutes.
SettingsProvider reads the default only when it creates its databases, on the first boot of a
fresh install or after a factory reset; settings already stored are not changed.

After installing the product image: `cmd overlay list com.android.providers.settings` shows the
overlay enabled, and `cmd overlay lookup` returns 1800000 for `def_screen_off_timeout`; boot as
before, no crashes. Not tested: an actual first boot with an empty data partition (this unit's
data was kept, and the build allows only one user, so a new user could not be created to get a
fresh settings database).


## Meeting-room layout with light and dark skins

The first version listed every app in one grid, so a video call needed the right tile among
Calendar, Clock, Files and the rest. The home screen now puts the video call apps first:

- the installed video call apps as large cards in the middle of the screen, in alphabetical order
  by the name people know them by (Google Meet, Jitsi Meet, Microsoft Teams, Zoom; Webex, Slack and
  RingCentral get a card too when installed); the first card has the focus, so OK on the remote
  opens it; up to four cards are large, five or more are smaller, five per row;
- a row of buttons below: the default web browser (for meetings that only have a web client), all
  apps (the earlier grid, now over the home screen; Back closes it), Settings, and a light/dark
  switch;
- time and date at the top right, and "No network connection" there when Android has no
  validated network;
- the project banner (`docs/img/banner.png`) behind everything, cropped to 16:9 from the left so
  the wordmark stays (`home/make-background.py`), drawn at 55 % opacity in the dark skin and 22 %
  in the light skin; cards and buttons are semi-transparent surfaces over it.

(Replaced on 2026-12-05 by the title-card design without the banner, see
[2026-12-05-home-screen-redesign.md](2026-12-05-home-screen-redesign.md); `make-background.py`
is gone from the repository.)

The light/dark switch changes the system theme (`UiModeManager.setNightMode`), so the call apps,
Settings and the taskbar follow, not only the home screen. That call needs the privileged
permission `MODIFY_DAY_NIGHT_MODE`; without it the system logs "Night mode locked" and changes
nothing, without an exception. The product partition now carries
`etc/permissions/privapp-permissions-hello2goodbye-home.xml`, which allows it for this app. If the
permission is missing (for example an `adb install` over the system app, which does not gain
privileged permissions the system copy lacks), the switch changes only the home screen's own theme.

Tests, installed in the product image (the image differs from the installed one in this app, the
permission file and the build date in `build.prop`, compared file by file), key events injected:

- boot to `boot_completed` about 60 s after the write, SELinux enforcing, `pm path` in
  `/product/priv-app`, `MODIFY_DAY_NIGHT_MODE: granted=true`, home role unchanged;
- four cards (Google Meet, Jitsi Meet, Microsoft Teams, Zoom) and the buttons Chrome, All apps,
  Settings and Light (dark skin active);
- DOWN and three times RIGHT moved the frame to the switch; OK changed the system mode to light
  (`cmd uimode night`: no; the taskbar turned light too); the focus stayed on the switch, which
  then read Dark; pressed again, the system mode returned to dark;
- All apps opened the grid with the first tile focused; Back closed it and focused All apps; Home
  focused the first card;
- no crashes; no SELinux denials from the home app.

Not yet done: the real remote and an air mouse, and how the apps' own screens look in the light
theme on the TV.

## No battery icon

The status bar showed an empty battery with a question mark on every screen: the HELLO has no
battery, and Android reports that as an unknown battery state. Android 17 draws the status bar
battery with a new component (`UnifiedBattery`, used when the `NewStatusBarIcons` flag is on),
which has no way to be hidden: the icon blocklist setting that hid the old battery view does not
reach it. Patch `android/aosp-patches/frameworks-base-0001-systemui-no-battery-icon-without-battery.patch`
makes it draw nothing in exactly that state (`BatteryManager` reports no battery present). A
device with a battery is not affected.

Installed (system_ext image: only `SystemUI.apk` and the build date differ): the status bar shows
the Ethernet and Wi-Fi icons and no battery, in both skins; no SystemUI crash, SELinux enforcing.

The same cycle tried to keep a longer main log (`ro.logd.size.main`). Android 17's logd ignores
log size properties except on automotive and desktop builds
(`system/logging/logd/LogSize.cpp`), so the buffer stayed at 256 KiB; the property was removed
again. `logcat -G` still changes the size until the next reboot.
