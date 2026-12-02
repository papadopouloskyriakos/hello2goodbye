# 2026-12-02 - offline edit of the system image (prepared, NOT yet flashed)

Goal: get an ADB shell on stock and make Win+Enter land on the stock Android launcher. Prepared on the owner's laptop from `backups/2026-12-01-stock/parts/system.img` with `debugfs -w` (no root, no mount). Output: `~/hello2goodbye/work/system-mod.img`, SHA-256 `7500f2c34176ffbd62efb1ef268068a4932637720ef0799258b9b330da1bea26`.

## Why these edits are enough (checked in the backup first)

- No dm-verity: the fstab mounts `/system` with `wait,resize,check`; the `verify` line is commented out.
- `default.prop` (boot ramdisk): `ro.debuggable=1`, `ro.secure=1`, `persist.sys.usb.config=adb`. `build.prop`: `ro.adb.secure=0`, `persist.sys.usb.config=mtp,adb`. Settings DB: `adb_enabled=1`. So adbd already starts at boot with no authorisation prompt and `adb root` is allowed; it only lacked a TCP port. Developer options are shown by default on a userdebug build.
- The Home default is stored in userdata as `com.solaborate.hellolauncher/.activities.MainActivity`, chosen from the set {that, `com.android.launcher3/.Launcher`}. Launcher3 is installed and not disabled. With the Solaborate launcher package gone, Launcher3 is the only Home activity and becomes the default without a prompt.
- APK names are misleading: `/system/app/SolaborateHello` is the **launcher** (`com.solaborate.hellolauncher`, declares HOME); `/system/app/HelloLauncher` is the **main Hello app** (`com.solaborate.hello`). `HelloIME` is `com.android.adbkeyboard`. `TestingApp` is `com.android.ledscolortool`.

## Edits (system partition only)

1. `/build.prop`: three lines appended - a blank line, a comment, and `service.adb.tcp.port=5555`. Owner, mode and SELinux label restored to the original (`0:0`, `0644`, `u:object_r:system_file:s0`).
2. `/system/app/SolaborateHello/` removed (one file, `SolaborateHello.apk`, 24 MB). A copy is kept at `backups/removed-apps/com.solaborate.hellolauncher-SolaborateHello.apk`.

Deliberately left alone: the main Hello app, `TestingApp`, `HelloCast`, `WinStartService` (they may drive the LED ring, tilt motor, mics and casting - needed as reference), and `HelloUpdater` / `SilentAPKInstaller` (to be disabled reversibly with `pm disable` once a shell exists). userdata, boot, kernel and the bootloader are untouched.

## Verification of the image

- `e2fsck -fn`: same single message as the untouched original (`Inode 7, i_size ...`, the resize-inode quirk of Android-built ext4); nothing new.
- Filesystem feature flags unchanged; image size unchanged (1,610,612,736 bytes).
- Exactly **10 of 393,216** 4 KiB blocks differ from stock (list in `work/changed-blocks.txt`).

## Flash plan (needs rockusb loader mode; first write to the device)

1. `ld`, `rfi` to confirm the device and flash size.
2. Write-path test with no net change: write one *original* block back to its own location, read it back, compare.
3. Write the 10 changed blocks (`wl <0x92000 + block*8> <4096-byte file>`), or the whole partition if per-block writes misbehave.
4. Read the whole system partition back (sector 0x92000, 0x300000 sectors) and compare its SHA-256 with `system-mod.img`. On mismatch, write the stock `system.img` back and verify.
5. Unplug the A-to-A cable, boot normally, `adb connect <ip>:5555`.

Rollback: write `backups/2026-12-01-stock/parts/system.img` to sector 0x92000.

## Flashed 2026-12-02 00:53-00:57 CET - first write to the device

- Pre-check: 9 of the 10 target blocks on the device matched the backup. Block 0 differed only in superblock bookkeeping (last-mount time, write time, mount count, kilobytes-written), from the normal boots since the backup.
- No-change test write of block 100 (original content): blocks 99-101 read back identical to the backup, confirming `wl <sector> <file>` addresses the same sectors as `rl`.
- Wrote the 10 changed 4 KiB blocks at sector `0x92000 + block*8`; each read back identical.
- Whole system partition read back: SHA-256 `7500f2c3...1bea26`, byte-identical to `system-mod.img`.
- `kpanic`, `boot` and `parameter` partitions read back identical to the backup.

Getting into loader mode took several attempts this time (RES + power); the laptop side was verified healthy throughout, so the RES press/timing is the unreliable part.
