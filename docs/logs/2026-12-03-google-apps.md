# 2026-12-03: Google Meet, Google Play services and a new partition split

Device: Android 17 from eMMC, SELinux enforcing.

## Google Meet without Google Play services

The build contains no Google Play services. Google Meet was expected to need them; this was
tested with the current release instead of assumed.

- Package: Google Meet 385.0.1017135894 (2026-11-09, package `com.google.android.apps.tachyon`),
  32-bit ARM split, from a third-party mirror. Before installing it, its signature was checked:
  every part verifies (APK signature schemes v2, v3 and v3.1, one signer) and carries a Google
  Play source stamp. The signing certificate's SHA-1 `a0bc09af...` is the one microG lists for
  this package (`KnownGooglePackages.kt`) and Amnesty's MVT lists as Google's; the source stamp
  certificate's SHA-256 `3257d599...` appears as a Google release key in Google's own
  `private-compute-services` repository.
- It installs as a 32-bit app. On start every Google Play services call fails with
  `SERVICE_INVALID` ("requires the Google Play Store, but it is missing", configuration,
  sign-in and logging services); the app then closes its window after about one second
  without showing anything. Same on a second start.

So the Meet app does need Google Play services. It was uninstalled again.

## Room for the Google apps

MindTheGapps provides Google's apps for Android 17 on 32-bit ARM
(`MindTheGapps/17.0.0-arm`, and the build tree `MindTheGapps/vendor_gapps`, branch
`cinnamonbun`); the LineageOS wiki names it as the Google apps package for its builds. The core
needed here (Google Play services as an APEX, the Play Store, the services framework, calendar and
contacts sync) takes about 250 MB in the product partition, which had 207 MB free (384 MiB, of
which Android's WebView takes 89 MB). The system partition had 817 MB free (1536 MiB, 684 MB
used).

The boundary between the two moved: system 1024 MiB, product 896 MiB. Because the order is boot,
system, system_ext, product, vendor, metadata, userdata, shrinking system and growing product by
the same amount leaves product's end in place: vendor, metadata and the user data are not touched.
`android/move-emmc-boundary.sh` rewrites only the three partition entries (keeping every partition
and disk identifier), then writes the three images and reads them back.

- Dry run first, on a disk image file with the old layout and images of the real sizes: the new
  table came out as computed, moving back restored the original table byte for byte, and an image
  too large for its new partition was refused before anything was written.
- Images: the system image cannot be shrunk in place (AOSP builds it with deduplicated blocks,
  `shared_blocks`), so it was packed again at 1024 MiB from the same build output. Compared file
  by file with the installed one: the same 2207 files; different are the two `build.prop` files
  (build date) and the Wi-Fi APEX, in which only `wpa_supplicant_mainline` differs. That is the
  Wi-Fi patch already in the vendor `wpa_supplicant`
  (`android/aosp-patches/wpa_supplicant-0001-plain-akm-without-pmf.patch`) compiled into the
  second, on-demand supplicant Android 17 carries in the Wi-Fi module; it does not run on the
  HELLO. The product image at 896 MiB differs from the installed one only in `build.prop`.
- Result: table and the three images read back identical; Android up 51 s after the end of the
  write, `/` 0.9 GB with 679 MB used, `/product` 882 MB with 736 MB free, vendor and userdata at
  their old positions; SELinux enforcing without denials; camera recording with sound, Wi-Fi scan,
  Bluetooth and Zoom as before.

Also checked: the HELLO starts without the microSD card in its slot (the card was the rescue
medium of the first installation; nothing on it was mounted any more). Boot time as before.

## Google apps built in

`android/device/solaborate/hello/gapps.mk` takes a core subset of MindTheGapps' build tree
(`vendor_gapps`, branch `cinnamonbun`, commit 68db0aa of 2026-11-27): Google Play services as the
APEX `com.google.android.gmssystem` (Play services 26.11.36 inside), the Google Services
Framework, the Play Store, calendar and contacts sync, the partner setup service, and the
permission, configuration and overlay files that belong to them. Not taken: the Google app,
speech services, TalkBack, Family Link, Wellbeing, setup wizard and backup restore.

- Signatures checked before the build: the Play Store, contacts sync and partner setup are signed
  with the certificate microG and Amnesty's MVT list as "Google Android", the services framework
  and calendar sync with the one listed as "Google", and the Play services app inside the APEX
  with the one listed as Google's rotated Play services key.
- Content compared file by file with the installed images: the product image gained exactly the
  18 files of the list above (plus `build.prop`), system_ext the services framework and its
  permission file (plus `build.prop`); the system image did not change.
- Android's allowlist for privileged permissions is not enforced on this build
  (`ro.control_privapp_permissions` unset), so a gap in it would not have stopped the boot.

Result after writing product and system_ext (`update-emmc-partitions.sh`, read back):

- Boot as fast as before (Android up 52 s after the write finished). SELinux enforcing, no
  denials, no crashes. The Play services APEX is active and its processes run; free memory after
  boot about 1.1 GB as before.
- Check-in with Google succeeded within a minute of the first start ("Checkin Succeeded").
- Sign-in with a Google account that has 2-Step Verification: the account was added after the
  owner confirmed the prompt on their phone. No separate registration of the device as
  uncertified was needed.
- The Play Store installed Google Meet 385.0 (32-bit), which starts and stays open. No other app
  was pulled from the account.

## Low-memory killer and the sign-in page

The first sign-in attempt failed after the password page: the low-memory killer (`lmkd`) ended
the hidden WebView renderer of the sign-in page (adj 701) with the reason "low watermark is
breached", and Google's sign-in showed an error. In the same two minutes it ended 14 processes
(Settings, parts of Play services, the media provider), while about 1 GB of memory was file cache.

Cause, from `system/memory/lmkd/lmkd.cpp`: for the plain low-memory case (memory below lmkd's high
watermark, no thrashing, swap not short) lmkd kills from adj 701 up
(`ro.lmk.lowmem_min_oom_score`, default "all cached apps excluding the last active app"). Its
watermark is the sum over all zones of the zone's high watermark plus its largest lowmem reserve
(`calc_zone_watermarks`). On the HELLO's 32-bit kernel the Normal zone keeps 10232 pages (40 MB)
in reserve against the 1.25 GiB HighMem zone (`lowmem_reserve_ratio` 32), which the kernel's own
reclaim does not aim for; lmkd's high watermark came to 96 MB of free memory, and free memory sat
around it.

Fix: `ro.lmk.lowmem_min_oom_score=900` (vendor property in `device.mk`): in that case lmkd takes
only cached apps. The other kill reasons (thrashing, swap short, critical pressure) are unchanged.
Tested first as a runtime property (`setprop` plus `lmkd.reinit`): the second sign-in attempt went
through.

## Play Store: Teams and Zoom were hidden

The Play Store showed "Your device isn't compatible with this version" for Microsoft Teams,
although Teams ships 32-bit ARM code. `aapt2 dump badging` lists the features an app requires,
including those implied by its permissions and screens:

- Teams 2026202302: `android.hardware.screen.portrait` (some activities are portrait-only) and
  `android.hardware.location` (it asks for location), besides `faketouch`, `microphone` and
  `wifi`, which the HELLO declares.
- Zoom 7.2.5: `android.hardware.screen.portrait`.
- Google Meet: neither, which is why the Play Store offered it.

The HELLO declared only `screen.landscape` and no location. AOSP's own tablet profile
(`frameworks/native/data/etc/tablet_core_hardware.xml`) declares `screen.portrait`,
`location` and `location.network`; the build now does the same: `screen.portrait` always
(`permissions/hello-hardware.xml`; the TV stays landscape, and Android 17 shows portrait-only
screens letterboxed on a large landscape display), `location` and `location.network` only with
the Google apps (`gapps.mk`), which provide location from Wi-Fi networks.

After that the Play Store installed Teams 2026203802, Chrome 158 and Jitsi Meet 26.4.0, all as
32-bit apps, and showed Zoom as up to date (it was installed from Zoom's own download; the
Play Store takes over its updates because the signature is the same).

Cisco Webex stays "not compatible": the current releases are 64-bit only (the Play Store's
answer on a device that now meets Teams' requirements; third-party mirrors list only arm64
builds). Its web client in Chrome is the remaining way.

## Other video call apps on the Play Store (checked 2026-12-03, pages only, nothing installed)

| App | Play Store on the HELLO |
|---|---|
| Slack | installable |
| RingCentral | installable |
| Jitsi Meet | installable (installed) |
| Element | installable |
| WhatsApp, Signal, Telegram, Discord, Messenger, Viber | installable |
| Zoho Meeting | not compatible |
| Lark | not compatible |
