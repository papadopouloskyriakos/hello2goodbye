# Running U-Boot and mainline Linux from RAM

This starts a current U-Boot and a mainline Linux kernel on a HELLO entirely from RAM, over the
USB cable. Nothing is written to the eMMC: unplug the power and the device boots its stock system
again. It is a development tool for the Android port, and a safe way to try new kernels.

Status: verified 2026-12-02 on one unit. U-Boot starts, shows its console on HDMI, sees the eMMC
and the microSD card, and accepts commands over fastboot. A Linux 6.18 kernel started this way
runs stably with all four cores, 2 GB of RAM, eMMC, microSD, Ethernet, HDMI through the kernel's
own display driver, the temperature sensors, the sound card, Wi-Fi (interface up) and the camera.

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

       scripts/boot-kernel-over-usb.sh kernel/out/zImage kernel/out/rk3288-hello.dtb

5. Find the device on your network (a new DHCP lease) and open the status page.

To go back to stock, unplug the power for a few seconds and plug it back in.

## Which device tree

- `rk3288-hello.dtb`: the full description, including the kernel's own display driver. Use this
  one.
- `rk3288-hello-fbdebug.dtb`: for debugging: the kernel keeps the picture U-Boot set up and uses
  it as its console, with its own display driver switched off.

## The test system

The test kernel carries a small system in RAM. Once it has an address from DHCP:

- `http://<address>/cgi-bin/status`: kernel version, power rails, temperatures, sound, Wi-Fi,
  camera device nodes and the full kernel log.
- `http://<address>/cgi-bin/camera?10`: sets up the camera pipeline (sensor, ISP, main path at
  1920x1080) and saves one frame, after 10, to `http://<address>/frame.nv12` (raw NV12).
  Convert it with `ffmpeg -f rawvideo -pix_fmt nv12 -s 1920x1080 -i frame.nv12 frame.png`.
- `http://<address>/cgi-bin/loader`: restarts into the stock bootloader's USB mode, ready for the
  next test.
- `http://<address>/cgi-bin/pstore`: the kernel log of the previous run, if it crashed.
- telnet port 23: a root shell (no password; use only on your own network).

Without a telnet login it restarts into the bootloader's USB mode by itself after 15 minutes.

## Known problems

- Without `hello-camerad` (android/device/solaborate/hello/camera) running, the camera picture
  has no automatic exposure or white balance and looks green and dark. It builds as a static
  program for the test system with `arm-linux-gnueabihf-gcc -static -O2 hello-camerad.c -lm`
  (kernel UAPI headers from `make headers_install`).
- Wi-Fi needed several attempts at timing calibration before it came up at 100 MHz; association
  is not tested yet.
- Bluetooth, the LED ring, the IR remote and the microphone level are not tested on the mainline
  kernel yet.
- A kernel that switches off the board's power cannot recover by itself and needs a power cycle.
  The device tree keeps the power-hold line high; do not change that.
