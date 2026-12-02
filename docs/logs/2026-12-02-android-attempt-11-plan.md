# Android 17 bring-up, attempt 11: instrumentation only (plan, written before the run)

Status: Not run yet. Written 2026-12-02 before touching the device, as the first cycle under the
revised method (hypothesis, expected evidence and refuting result recorded in advance).

## State after attempt 10 (from the network console log)

- Second-stage init runs, NetBpfLoad loads every program (interpreter, `jit:0`).
- `vendor.graphics.allocator` (minigbm) exits with status 1, 156 times in about 10 minutes.
  SurfaceFlinger and zygote are restarted with it, so system_server never stays up.
- adbd starts, USB adb never appears on the host.
- A `crash_dump32` process ran at 321 s, so a tombstone should be on the card.
- The first kernel line that reached the network console is at 15.8 s; earlier lines are lost.
- About 4 minutes of every boot went to decompressing APEX packages into an empty userdata.

## Change set (instrumentation only; kernel, system images and bootloader unchanged)

| Change | Where |
|---|---|
| Flight recorder `hello-diag.sh`: kernel log from 0 s, logcat of all buffers, display/USB/service state every 30 s, to `/data/vendor/hello/diag/boot-N/` | vendor (debug builds only) |
| adb also over TCP port 5555 (`service.adb.tcp.port`), host key still required | vendor rc (debug builds only) |
| Boot-watch restart can be stopped by `/data/vendor/hello/keep-running` | vendor |
| `log_buf_len=4M`; kernel IP configuration on eth0 (`ip=:::::eth0:dhcp`) so the board is reachable even if the framework never starts | extlinux command line |
| Card writer keeps userdata (`HELLO_KEEP_DATA=1`): records survive, APEX decompression is not repeated | `android/write-sd-card.sh` |
| Before writing, the previous boot's records are copied off the card read-only | `android/read-card-evidence.sh` |

## Questions and what would answer them

1. Does a DRM card node driven by `rockchip` exist under Android? Evidence: `/dev/dri`, `/sys/class/drm/card*/device/driver`, `devices_deferred`, kernel log from 0 s. Expected (hypothesis H1): no rockchip card; `devices_deferred` or the kernel log names the missing supplier. Refuted if a rockchip card node exists: then the allocator log line in logcat decides.
2. Why does the allocator exit? Evidence: its logcat lines ("Failed to initialize driver" or others).
3. Where does USB adb stop? Evidence: `sys.usb.*` properties, `g1/UDC`, `ffs.adb/ready`, `/sys/class/udc/*/state`.
4. What crashed at 321 s in attempt 10? Evidence: the tombstone copied before writing.

If the recorder files are missing, the instrumentation itself failed; the network console (init messages about `vendor.hello-diag`) then shows why.

Rollback: none needed on the HELLO (eMMC untouched; the card is the only medium written). Card images of attempt 10 are kept on the laptop.
