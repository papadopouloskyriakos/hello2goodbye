# 2026-12-03: buttons, standby, and two boot steps that failed under SELinux enforcing

Device: Android 17 from eMMC, SELinux enforcing. Nobody was at the device: no button was
pressed by hand; key presses were injected (`input keyevent`, `sendevent`).

## Second button on the case

The stock device tree has two buttons under `rockchip,key`:

```
power-key   { gpios = <gpio0 5 GPIO_ACTIVE_LOW>;  linux,code = <116>; label = "power";   gpio-key,wakeup; }
receive-key { gpios = <gpio7 10 GPIO_ACTIVE_LOW>; linux,code = <183>; label = "receive"; gpio-key,wakeup; }
```

GPIO0_A5 was already the power key (as on the Firefly). GPIO7_B2 is now a second `gpio-keys`
entry with KEY_F13 (183) and `wakeup-source`. Where this button sits on the case is not known.

```
getevent -lp:  gpio-keys  KEY (0001): KEY_POWER  KEY_F13
GPIO7 EXT bit 10 = 1   (not pressed)
```

Android has no layout file for `gpio-keys`, so `Generic.kl` applies: 116 is POWER, 183 is F13.

## Two init steps that failed in every enforcing boot

The init log listed every failed command. Two of them were ours:

```
init: Command 'write /sys/power/wake_lock hello_bringup' ... failed: ... Operation not permitted
init: [libfs_mgr] Unable to open zram conf comp device /sys/block/zram0/max_comp_streams
init: Command 'swapon_all /vendor/etc/fstab.hello' ... failed: fs_mgr_swapon_all() failed
```

**Wakelock.** `init.hello.rc` holds a kernel wakelock so that the system never suspends: system
suspend has not been tested on this board (its PMIC sleep wiring differs from the Firefly's, and a
resume that hangs would only be ended by the watchdog, 90 s later). Under enforcing the write
failed from the first enforcing boot on, so suspend had become possible; none happened
(`/sys/power/suspend_stats/success` 0). Writing `/sys/power/wake_lock` needs write access to the
file and the capability `block_suspend`. The device policy had a `dontaudit` for that capability,
so no denial was logged. Fix: allow both for `vendor_init` (AOSP allows the same for `init`).

**Swap.** fs_mgr writes `max_comp_streams` only when the fstab sets it; Linux 6.18's zram no longer
has that file, so the option was removed. The next boot showed the second fault:

```
avc: denied { read write } for comm="mkswap" name="zram0" scontext=u:r:toolbox:s0
     tcontext=u:object_r:ram_device:s0 tclass=blk_file permissive=0
```

AOSP labels `/dev/block/zram*` `ram_device`; its `toolbox.te` asks devices to label swap devices
`swap_block_device` in their own `file_contexts`. Done for `/dev/block/zram0`.

Result (boot of 07:07):

```
/sys/power/wake_lock:    hello_bringup
/sys/power/wakeup_count: read blocks (timeout 3 s), i.e. suspend is impossible
/proc/swaps:             /dev/block/zram0  partition  524284  2140  -2
```

No denial from `vendor_init` or `toolbox`; the denials left at boot are the four AOSP-side ones
listed in [2026-12-03-selinux.md](2026-12-03-selinux.md).

## Standby

With the wakelock held, the power key only puts Android to sleep:

```
input keyevent 26 (POWER):    mWakefulness=Asleep  HDMI-A-1 dpms Off, disabled   suspend count 0, adb works
input keyevent 224 (WAKEUP):  mWakefulness=Awake   HDMI-A-1 dpms On              home screen at 1920x1080
```

With the HDMI output disabled, the TV sees no signal; whether it then goes to standby depends on
the TV (HDMI-CEC is not used). The bench display was not watched.

## Remote power button

The HELLO remote's power button (Linux KEY_POWER through the kernel map `rc-hello`) had been left
unmapped in `gpio_ir_recv.kl` until standby had been tested. Before the change, KEY_POWER injected
into the remote's input device (`sendevent`, `gpio_ir_recv`) did nothing.

`gpio_ir_recv.kl` now maps 116 to POWER, and 183 and 184 (stock: call and end call) to F13 and
F14 as in `Generic.kl`. Result (boot of 07:13), the same injection twice:

```
before:      Awake   dpms On    suspend count 0
1st POWER:   Asleep  dpms Off   suspend count 0
2nd POWER:   Awake   dpms On    suspend count 0
KeyLayoutFile: /vendor/usr/keylayout/gpio_ir_recv.kl
```

Still to do by hand: press the remote's power button and both case buttons; find where the second
button is.
