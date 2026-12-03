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

