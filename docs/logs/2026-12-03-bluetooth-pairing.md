# 2026-12-03: Bluetooth pairing

Device: Android 17 from eMMC, SELinux enforcing; Bluetooth through AOSP's HAL over the kernel's
HCI user channel (AP6356S, BCM4356A2 patch file). Partner: the Linux PC used for the tests
(BlueZ, `bluetoothctl`), a few metres away. Device names and addresses are left out here.

## Method

1. On the HELLO, Settings' "Pair new device" screen
   (`am start -a android.settings.BLUETOOTH_PAIRING_SETTINGS`): the HELLO became discoverable
   (`dumpsys bluetooth_manager`: `SCAN_MODE_CONNECTABLE_DISCOVERABLE`) and listed nearby devices.
2. On the PC: `scan on` for 15 s (the HELLO showed up), `scan off`, `pair <HELLO>`.
3. Both sides showed the same six-digit number (Secure Simple Pairing, numeric comparison). The PC
   answered `yes`; on the HELLO a small script waited for Settings' pairing dialog, found its Pair
   button with `uiautomator dump` and tapped it, as a person with a pointer would.

## Result

- First two attempts: the link came up (`Connected: yes` on the PC), both sides showed the
  number, but nobody confirmed on the HELLO within its 32 s, so it failed with an authentication
  error (HCI reason 5), and the HELLO said so in a dialog. Expected without confirmation.
- Third attempt: `Pairing successful` on the PC (`Paired: yes`, `Bonded: yes`), and the HELLO
  listed one bonded device, shown as a computer under Saved devices.

Afterwards the pairing was removed on both sides (PC: `remove`, pairable and discoverable off;
HELLO: Saved devices, device details, Forget, Forget device; bonded devices 0).

Not covered: connecting a profile. The build enables only GATT and HID host so far, so the next
real test is a Bluetooth keyboard, mouse or remote.
