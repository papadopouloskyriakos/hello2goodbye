# 2026-12-03: first boot on empty data partitions (fresh install)

Device: Android 17 from eMMC, SELinux enforcing, with Google Play services and the Play Store
added (see [2026-12-03-google-apps.md](2026-12-03-google-apps.md)).

## Why

Several settings on the test HELLO had first been made by hand at runtime, and the build was
changed afterwards to make them its defaults: the home app, the call light's notification
access, the screen timeout, the disabled lock screen. A runtime setting survives every update,
so the test device could not show whether those defaults work. A new install, a reset, or a
data partition that has to be formatted after damage (it is mounted with `errors=panic`) goes
through that path, and so does anyone who installs from this repository.

## Method

1. The `metadata` and `userdata` partitions were copied to the PC through the RAM U-Boot's eMMC
   export (the same way `flashing.md` updates partitions), each read twice; both reads had the
   same SHA-256.
2. Both partitions were formatted empty with `mkfs.ext4`, as `android/write-emmc.sh` does on an
   install, and the HELLO booted.
3. The checks below ran over USB adb. adb works on empty data because the build carries the
   PC's adb key in `/product/etc/security/adb_keys` (`HELLO_ADB_KEY` in `extract-files.sh`).
4. The copies were written back and read back (identical), and the HELLO booted with its old
   state: installed apps, account, saved networks and settings compared equal to a record taken
   before step 1.

## Result

First boot: `sys.boot_completed` 258 s after the eMMC export ended (Android compiles every app
once). The HELLO came up on its own home screen, with no setup wizard.

| Check | Result |
|---|---|
| SELinux | Enforcing, no denials, no app crashes, no native crashes |
| Home screen | `org.hello2goodbye.home` holds the home role and is on screen; with no call app installed it says how to get one (All apps, then the Play Store) and shows "No network connection" |
| Call light | the home app's notification listener is allowed without any setting (`config_defaultListenerAccessPackages`) |
| Screen timeout | 30 minutes (`def_screen_off_timeout`) |
| Lock screen | disabled |
| WebView | the built-in one (Google's must be installed and chosen, see [2026-12-03-webview.md](2026-12-03-webview.md)) |
| H.264 encoder service, light HAL, camera | running; one camera |

Found, and changed in the same build (verified on the installed system; the Wi-Fi default only
applies to a new settings database, through the same overlay as the screen timeout above):

- Wi-Fi was off. A HELLO without an Ethernet cable then needs the Wi-Fi switch found before any
  network can be chosen. Now on from the first boot (`def_wifi_on`).
- Before a browser is installed, the home screen's browser button read "WebView Shell", the name
  of AOSP's WebView test app. It now reads "Web browser" in that case, and the browser's own name
  otherwise.

Left as they are:

- Time zone GMT until set in Settings > System > Date & time (automatic time zone needs location
  services).
- The home screen reloads its lists when an app is installed or removed, but a change of the
  default browser shows on its browser button only after the home app restarts.

Verified 2026-12-03.
