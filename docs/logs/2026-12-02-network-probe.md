# 2026-12-02 00:15 CET - stock system on Ethernet

HELLO booted normally, Ethernet connected, DHCP lease reported by the owner. Probed from the owner's laptop on the same /24 (`ping`, `nmap -p-`, `curl`, `adb connect`). Read-only.

- Ping: 0% loss, ~0.7 ms. MAC OUI `f8:02:78`.
- `adb connect <ip>:5555`: connection refused.
- Open TCP ports: 5000, 7000, 7100, 7700, 49153, 55560, 55570.
  - 5000 / 7000 / 7700: `HTTP/1.1 501 Not Implemented` to a plain GET; 7100: `501 OK`. Typical of AirPlay/mirroring receivers (HelloCast, `com.waxrain.airplaydmr`).
  - 49153: `SERVER: Linux/3.10.0, UPnP/1.0, Intel SDK for UPnP devices /1.2` (DLNA renderer).
  - 55560 / 55570: HTTP, `404 Not Found` on `/`. Owner unknown (likely a Solaborate or cast service).
- HTTP `Date:` headers show the correct current time, so the device has working internet/NTP.

Also noted: with the USB A-to-A cable left connected during normal boot, the port did not enumerate as a device (host mode), and the laptop's dock hub showed repeated disconnects of other devices. Keep that cable for flashing mode only; see docs/hardware.md.
