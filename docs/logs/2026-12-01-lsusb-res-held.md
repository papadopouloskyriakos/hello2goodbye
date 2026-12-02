# 2026-12-01 23:35 CET - USB enumeration with RES held at power-on

Host: owner's Linux laptop, HELLO connected by USB-A to USB-A cable via the dock hub chain. Command: `lsusb`, plus kernel log.

```
Bus 003 Device 084: ID 2207:320a Fuzhou Rockchip Electronics Company RK3288 in Mask ROM mode
```

```
usb 3-6.1.3.1: new high-speed USB device number 84 using xhci_hcd
usb 3-6.1.3.1: New USB device found, idVendor=2207, idProduct=320a, bcdDevice= 1.00
usb 3-6.1.3.1: New USB device strings: Mfr=0, Product=0, SerialNumber=0
```

Notes:
- `2207:320a` is the Rockchip RK3288 rockusb ID. The same ID is used for both mask-ROM mode and loader mode; the "in Mask ROM mode" text comes from the USB ID database, not from the device. Which mode it is in is still to be determined (`rkdeveloptool ld` reports `Maskrom` or `Loader`).
- Two earlier `lsusb` runs the same evening (23:2x-23:3x), before this attempt, showed no Rockchip device.

## 23:4x - rkdeveloptool ld (no root needed)

```
DevNo=1	Vid=0x2207,Pid=0x320a,LocationID=301	Loader
```

The device is in **loader mode**, not mask-ROM: the stock bootloader is intact and is what answers on USB. `rfi`, `rci`, `rcb`, `ppt` failed with "creating comm object failed" because the USB device node is root-owned; a udev rule is needed.

## 23:39 - flash info (after udev rule)

```
Flash Info:
	Manufacturer: SAMSUNG, value=00
	Flash Size: 7456 MB
	Flash Size: 15269888 Sectors
	Block Size: 512 KB
	Page Size: 2 KB
Chip Info:  41 30 32 33 34 31 30 32 33 31 38 30 30 30 32 56
```

`rcb` returned "Reading capabilities failed" and `ppt` printed nothing (no GPT; expected for an older Rockchip `parameter`-style layout). Immediately afterwards the loader stopped answering every command (`td`, `rfi`, `rci` all time out) while still enumerated. It needs a power cycle with RES held. Avoid `rcb` and `ppt` on this unit.
