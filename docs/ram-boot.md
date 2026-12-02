# Running U-Boot and mainline Linux from RAM

This starts a current U-Boot and a mainline Linux kernel on a HELLO entirely from RAM, over the
USB cable. Nothing is written to the eMMC: unplug the power and the device boots its stock system
again. It is a development tool for the Android port, and a safe way to try new kernels.

Status: verified 2026-12-02 on one unit. U-Boot starts, shows its console on HDMI, sees the eMMC
and the microSD card, and accepts commands over fastboot. A Linux 6.18 kernel started this way
reached a shell with all four cores, 2 GB of RAM, eMMC, microSD and Ethernet working. The kernel's
own display driver did not work yet in that test (see "Known problems").

## How it works

The RK3288's boot ROM has a USB download mode ("mask ROM"). In it a PC can send two small programs
that the ROM runs from on-chip memory and RAM: first a DDR memory initialiser, then a second stage.

1. The stock bootloader is asked to restart into mask ROM mode (`rkdeveloptool reboot-maskrom`);
   no button and no shorting of pins is needed.
2. The PC sends a file built from Rockchip's published DDR initialiser and a U-Boot payload
   (`rkdeveloptool db`).
3. U-Boot starts and waits for the PC over USB, using the fastboot protocol. Writing to storage is
   compiled out of this U-Boot.
4. The PC uploads a kernel and a device tree into RAM and starts the kernel.

Two things had to be solved to make step 2 work. The boot ROM does not run the second stage at
address 0, where U-Boot's first stage expects to be, so a 256-byte shim
([../bootloader/reloc-shim.S](../bootloader/reloc-shim.S)) copies it there first. And the stock
bootloader leaves a "download mode" flag set when it restarts into mask ROM, which made U-Boot hand
control straight back to the ROM; the U-Boot patch ignores that flag in this RAM-started build.

## What you need

- A Linux PC with `rkdeveloptool`, `fastboot` and the build tools listed in the scripts.
- The USB-A to USB-A cable and a way into loader mode: see [hardware.md](hardware.md#flashing-mode).
  If your stock system is opened up ([stock-adb.md](stock-adb.md)), `adb reboot loader` over the
  network does the same without the button.
- An HDMI monitor is useful: U-Boot prints its console there.

## Steps

1. Build the RAM bootloader (about a minute):

       bootloader/build-ram-uboot.sh

   Output: `bootloader/out/hello-ram-uboot-loader.bin`.

2. Build the test kernel (a few minutes on a fast machine):

       kernel/build-test-kernel.sh

   Output in `kernel/out/`: `zImage`, `rk3288-hello.dtb`, `rk3288-hello-fbdebug.dtb`. The kernel
   carries a small built-in system: it gets an address by DHCP and offers a root shell on telnet
   port 23 and a status page at `http://<address>/cgi-bin/status` with the kernel log.

3. Put the HELLO in loader mode, then start U-Boot from RAM:

       scripts/ram-boot-uboot.sh bootloader/out/hello-ram-uboot-loader.bin

   With the opened-up stock system on your network you can skip the button:
   `HELLO_ADB=<address>:5555 scripts/ram-boot-uboot.sh ...`

4. Start the kernel:

       scripts/boot-kernel-over-usb.sh kernel/out/zImage kernel/out/rk3288-hello-fbdebug.dtb \
           "console=ttyS2,115200n8 console=tty1 loglevel=7 clk_ignore_unused pd_ignore_unused"

5. Find the device on your network (a new DHCP lease) and open the status page.

To go back to stock, unplug the power for a few seconds and plug it back in.

## Which device tree

- `rk3288-hello-fbdebug.dtb`: the kernel keeps the picture U-Boot set up and uses it as its
  console; its own display driver is switched off. Use this one for now, with
  `clk_ignore_unused pd_ignore_unused` on the command line.
- `rk3288-hello.dtb`: the full description, including the kernel's own display driver. Not working
  yet.

## Known problems

- With the kernel's own display driver enabled, the test did not come up. Not yet understood.
- The first successful test stopped answering after a few minutes. The likely cause, now fixed in
  the device tree, is that the Firefly values for the power chip's rails differ from the HELLO's
  and Linux switched off rails it did not know were needed. Not yet re-tested.
- Wi-Fi, sound, camera and the LED ring are not working on the mainline kernel yet.
- A test that hangs can need a power cycle. The scripts arm the hardware watchdog before starting
  the kernel, and the test system restarts into the stock bootloader's USB mode by itself if nobody
  logs in within 15 minutes, but a kernel that switches off the board's power cannot recover by itself.
