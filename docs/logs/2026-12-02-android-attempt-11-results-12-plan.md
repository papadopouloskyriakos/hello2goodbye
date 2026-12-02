# Android 17 bring-up: attempt 11 results, attempt 12 plan

## Attempt 11 (instrumentation only), result

Verified 2026-12-02 from the flight recorder files copied off the card (kernel log from 0 s,
logcat, 28 state snapshots) and from the crash records of attempt 10.

1. **No display card.** `/dev/dri` holds `card0` and `renderD128`, both from `panfrost` (the GPU).
   The kernel display driver failed at 2.5 s:
   ```
   rk_iommu ff930300.iommu: Page fault at 0x7e5e5a00 of type read
   rk_iommu ff930300.iommu: Enable stall request timed out, status: 0x00004b
   rockchip-vop ff930000.vop: [drm:vop_bind] *ERROR* failed to get pm runtime: -110
   rockchip-drm display-subsystem: probe with driver rockchip-drm failed with error -110
   ```
   0x7e5e5a00 lies in U-Boot's framebuffer (0x7e000000, 1920x1080x32). U-Boot leaves the big VOP
   scanning it out; the VOP's IOMMU is switched on at 2.07 s while that scanout runs, faults,
   and cannot stall the busy master. minigbm then finds no "rockchip" card and the allocator
   exits 1 in a loop (hypothesis H1 confirmed).
2. **Regression found.** Every test boot since the camera nodes were added to the device tree
   shows the same fault and no display card; the HDMI "Pass" in `docs/verification.md` predates
   that change. In the camera-less boot the VOP IOMMU was first enabled by the display driver
   itself, after U-Boot's scanout had been stopped. The reference port's U-Boot also enables
   HDMI, but its board has no camera nodes.
3. **USB adb impossible:** `dwc2 ff580000.usb: dwc2_core_reset: HANG! Soft Reset timeout` and
   `probe with driver dwc2 failed with error -16`. Cause in U-Boot v2024.01
   `drivers/usb/phy/rockchip_usb2_phy.c`: `otg_phy_off()`, run when USB-disk mode ends, puts the
   OTG PHY in suspend under software control; Linux does not undo it and gets no PHY clock. The
   fastboot path (all kernel test boots, where the controller probed fine) never runs it.
4. The 50 crash records of attempt 10 are all the external camera provider:
   `Error while registering ext camera provider service: -3` (not declared in the VINTF manifest).
   Not a boot blocker; fixed later.
5. Recorder bug: its eth0 address check printed `none` although the kernel had a DHCP address.
6. With userdata kept, Android reached post-fs-data at 36 s instead of 304 s.

## Attempt 12: change set (U-Boot only; kernel, device tree and Android images unchanged)

| Change | Expected evidence |
|---|---|
| U-Boot for microSD boots built without video (`VIDEO`, `FDT_SIMPLEFB` off), so no scanout runs at handover | no `rk_iommu ... Page fault`; `rockchip-drm ... Initialized rockchip`; `/dev/dri/card1` bound to rockchip; allocator stays up |
| `otg_phy_off()` returns the PHY to hardware control instead of suspending it | `dwc2 ff580000.usb` probes; `/sys/class/udc/ff580000.usb` exists; USB adb enumerates on the laptop |

The two changes act on separate subsystems with separate evidence, so they are tested together.
Refuted if the page fault persists without a U-Boot scanout (then look at the kernel's power
domain and IOMMU ordering with the camera nodes), or if dwc2 still times out (then the kernel's
PHY driver is not powering the PHY).

Rollback: the previous U-Boot images are kept; nothing on the eMMC is written.
