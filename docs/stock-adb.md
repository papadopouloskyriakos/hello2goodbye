# Opening up the stock system

This gives you a root shell over the network on the stock Android 5.1.1 and makes the stock
Android launcher the home screen. It changes two things in the system partition and nothing
else. Verified 2026-12-02 on one unit.

Why it works: the stock build is a debug build. ADB is already enabled and needs no
authorisation, root is allowed, and the system partition has no verified boot. The only things
missing are a network port for ADB and a way past the Solaborate launcher. The USB port cannot
be used for ADB out of the box because the firmware forces it to host mode.

After this, anyone on your network can get a root shell on the device on port 5555 without a
password. Keep it on a network you trust.

## Before you start

- Make a full backup: [backup.md](backup.md). You need the `system` partition image from it.
- A Linux PC with `rkdeveloptool`, `debugfs` and `e2fsck` (package `e2fsprogs`) and `python3`.
- The HELLO on Ethernet, so you can reach it afterwards.

## 1. Prepare the edited image

Work on a copy. `debugfs` edits the image file directly; no root and no mounting needed.

    cp system.img system-mod.img

    debugfs -R "dump /build.prop build.prop.orig" system-mod.img
    cp build.prop.orig build.prop.new
    printf '\nservice.adb.tcp.port=5555\n' >> build.prop.new

    cat > edit.dbg <<'END'
    rm /build.prop
    write build.prop.new /build.prop
    sif /build.prop uid 0
    sif /build.prop gid 0
    sif /build.prop mode 0100644
    ea_set /build.prop security.selinux u:object_r:system_file:s0\000
    rm /app/SolaborateHello/SolaborateHello.apk
    rmdir /app/SolaborateHello
    END
    debugfs -w -f edit.dbg system-mod.img

Notes:

- `/system/app/SolaborateHello` is the launcher (package `com.solaborate.hellolauncher`).
  The folder named `HelloLauncher` is the main Hello application; leave it alone.
- With the Solaborate launcher gone, the stock launcher (`Launcher3`) is the only home screen
  and Android uses it without asking.
- Keep a copy of the removed APK from your backup if you ever want it back.

Check the result:

    debugfs -R "cat /build.prop" system-mod.img | tail -2
    e2fsck -fn system-mod.img

`e2fsck` reports one message about inode 7 on the untouched stock image as well. That one is
normal for Android-built filesystems. Anything else is not.

## 2. See what changed

    scripts/changed-blocks.py system.img system-mod.img > changed-blocks.txt
    wc -l changed-blocks.txt

On the reference unit this was 10 blocks out of 393,216.

## 3. Write the changed blocks

Put the device in flashing mode ([hardware.md](hardware.md#flashing-mode)). The system
partition starts at sector `0x92000`; one 4 KiB block is 8 sectors.

    SYS=$((0x92000))
    for b in $(cat changed-blocks.txt); do
        dd if=system-mod.img of=blk.bin bs=4096 skip=$b count=1 status=none
        rkdeveloptool wl $((SYS + b*8)) blk.bin
    done

Before the loop, it is worth proving the write path with a block that does not change: read
one block from the device, check it equals the same block of your backup, write it back, read
it again and compare.

Writing the whole 1.5 GiB image in one `wl` command should also work. Not tested.

## 4. Verify

Read the whole partition back and compare it with the edited image. Remember that the read
length is in bytes:

    for i in 0 1 2 3 4 5; do
        rkdeveloptool rl $((SYS + i*524288)) $((524288*512)) part$i.bin
    done
    cat part[0-5].bin | cmp - system-mod.img && echo identical

If it is not identical, write the original `system.img` blocks back the same way.

## 5. Boot and connect

Unplug the USB cable, then power-cycle the device without pressing RES. Give it a minute.

    adb connect <device-ip>:5555
    adb shell su 0 id

The first command prints `connected`, the second prints `uid=0(root)`.

## Useful next steps

Switch off the vendor's updater and silent installer (reversible with `pm enable`):

    adb shell su 0 pm disable com.solaborate.helloappsupdater
    adb shell su 0 pm disable com.solaborate.hello.install_apk_silently

Switch the OTG port to device mode until the next reboot (0 auto, 1 host, 2 device):

    adb shell 'su 0 sh -c "echo 2 > /sys/bus/platform/drivers/usb20_otg/force_usb_mode"'

## Undo

Write the original system partition back from your backup, using the same block method with
the two images swapped, or the whole partition.
