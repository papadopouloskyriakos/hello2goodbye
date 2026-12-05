# Board wiring

How the parts of the HELLO are connected to the RK3288, read from the stock device tree
(decompiled from the `resource` partition), the stock camera configuration and the running
stock kernel. This is the reference for writing a mainline device tree.

Verified 2026-12-02 on one unit, board `vBox_Hello_Ver1.1`. GPIO names are Rockchip style:
bank, port letter, pin.

## Buses

| Bus | Devices |
|---|---|
| I2C0 (`ff650000`) | SYR827 @0x40 (vdd_arm), SYR828 @0x41 (vdd_gpu), ACT8846 PMIC @0x5a, HYM8563 RTC @0x51 |
| I2C1 (`ff140000`) | SN3731 LED driver @0x74, PCF8563 RTC @0x51 |
| I2C2 (`ff660000`) | RT3261 audio codec @0x1c |
| I2C3 | camera sensor (IMX317) |
| I2C4 (`ff160000`) | MMA8452 accelerometer @0x1d, voice DSP @0x41; RK1000 @0x40 / @0x42 in the stock tree, no answer |
| UART0 (`ff180000`) | Bluetooth HCI |
| UART2 | debug console (stock uses the Rockchip FIQ debugger on it) |
| I2S (`ff890000`) | shared by the codec and HDMI audio |
| SDMMC (`ff0c0000`) | microSD slot, 4-bit, card detect GPIO6_C6 |
| SDIO0 (`ff0d0000`) | Wi-Fi |
| eMMC (`ff0f0000`) | 8-bit, HS200 |

A device tree entry for an RK808 PMIC exists in the stock tree, but its probe fails on the
unit: the board uses the ACT8846.

## GPIO assignments

| Function | GPIO | Active |
|---|---|---|
| Wi-Fi power enable (WL_REG_ON) | GPIO4_D4 | high |
| Wi-Fi host wake | GPIO4_D6 | high |
| Bluetooth power | GPIO4_D3 | high |
| Bluetooth reset | GPIO4_D5 | high |
| Bluetooth wake | GPIO4_D2 | high |
| Bluetooth host wake | GPIO4_D7 | high |
| Bluetooth UART RTS | GPIO4_C3 | |
| Ethernet PHY reset | GPIO4_B0 | low |
| Ethernet PHY interrupt | GPIO0_B1 | low |
| Camera sensor power enable | GPIO0_C1 | high |
| Camera interface (ISP) control | GPIO7_B5 | high |
| Audio codec enable | GPIO0_B3 | high (owned by the codec driver as `realtek,ldo1-en-gpios`: 400 ms wait before the chip ID read, needed after a start from cold power) |
| Microphone module enable ("xfm-en") | GPIO5_B6 | high |
| Microphone module reset ("xfm-reset") | GPIO5_B1 | high |
| Speaker amplifier control | GPIO7_B7 | low |
| Headset detect | GPIO7_A7 | low |
| Power key | GPIO0_A5 | low |
| Second button ("receive" in the stock tree; position on the case unknown) | GPIO7_B2 | low |
| microSD card detect | GPIO6_C6 | |
| USB host port power enable | GPIO7_B4 | |
| USB OTG port power enable | GPIO0_B4 | |
| Accelerometer interrupt | GPIO0_A6 | |
| PMIC (ACT8846) power hold | GPIO0_B2 | high; low powers the board off |
| PMIC (ACT8846) VSEL / sleep | GPIO7_A1 | high while running |
| LED ring board power (SN3731 on I2C1) | GPIO7_B1 | low |

The stock pinctrl node also drives six pins from boot (`init-gpios`; Rockchip's 3.10 driver
uses the flag as the output level): GPIO8_A1 low, GPIO7_B1 low, GPIO4_B0 low, GPIO7_A2 high,
GPIO0_C1 high, GPIO7_A5 high. GPIO8_A1 and GPIO7_A2 have no known purpose; GPIO7_A5 is the RK1000
codec node's `spk_ctl_io` ([logs/2026-12-03-led-ring.md](logs/2026-12-03-led-ring.md)).

On the running stock system GPIO5_B1 (Linux GPIO 169) is exported to user space as an output
set to 1, so the microphone module is held out of reset by software.

Source for the two PMIC lines: the stock device tree lists them as the ACT8846 `gpios`, and
Rockchip's 3.10 ACT8846 driver treats entry 0 as the sleep line and entry 1 as the power-hold
line, driving both high. On the Firefly-RK3288, GPIO0_B2 is instead the temperature sensor's
over-temperature output, so the mainline Firefly device tree cannot be used unchanged.

## Ethernet

RK3288 GMAC, RGMII, 125 MHz clock supplied to the SoC (`clock_in_out = "input"`),
`rx_delay = 0x10`. The `tx_delay` value did not decode cleanly from the decompiled tree; the
Firefly-RK3288 reference design, which shares this wiring, uses 0x30.

## Camera

| Item | Value |
|---|---|
| Sensor | Sony IMX317 |
| Control bus | I2C3, address 0x1a, 16-bit register addresses |
| Master clock | 24 MHz, from the SoC's CIF_CLKOUT pin (GPIO2_B3, function 1; stock pin group `isp_mipi`) |
| Data | MIPI CSI-2, 2 lanes, RAW10 |
| D-PHY | index 1 in the stock configuration (the shared TX1/RX1 PHY), not RX0 |
| Power enable | GPIO0_C1, active high |
| Reset and power-down pins | not connected |
| Autofocus motor, flash | none |

The D-PHY index matters for the port: the public RK3288 `rkisp1` patches were made for RX0.
[../kernel/patches/0001-phy-rockchip-dphy-rx0-add-rk3288-tx1rx1.patch](../kernel/patches/0001-phy-rockchip-dphy-rx0-add-rk3288-tx1rx1.patch)
adds TX1/RX1 as a receiver. Its test interface sits in the MIPI CSI host block at 0xff968000
(registers 0x30 and 0x34), the rest is in the GRF; the sequence follows Rockchip's BSP driver.
Verified 2026-12-02: the sensor streams 1920x1080 through the ISP on Linux 6.18.

## Audio

- RT3261-family codec on I2C2, two DAI links to the one I2S controller (I2S and DSP-A formats).
- One microphone signal arrives on codec input IN2, differential. See
  [logs/2026-12-02-microphone-path.md](logs/2026-12-02-microphone-path.md).
- The stock tree gives the codec node enable and reset lines for an "XFM" part. Together with
  the single mono signal and the separate shielded sub-circuit visible on the board, this
  points to a microphone-array front-end module that combines the capsules before the codec.
  That front end is a Conexant CX2092x-family voice DSP on I2C4 at 0x41, firmware 6.120.0.0,
  whose output routing can pass single microphones; whether the XFM lines belong to it is open
  (a 200 ms low pulse on the reset line did not reset it)
  ([logs/2026-12-03-microphone-dsp.md](logs/2026-12-03-microphone-dsp.md)). RK1000 at 0x40 and
  0x42 does not answer (probably not fitted).
- HDMI audio and S/PDIF are separate sound cards on the same I2S controller.

## Power rails (ACT8846)

| Rail | Voltage | Note |
|---|---|---|
| act_dcdc1 | 1.2 V | DDR |
| vccio | 3.3 V | I/O |
| vdd_logic | 0.7 to 1.5 V | |
| act_dcdc4 | 2.5 V | |
| vccio_sd | 2.8 V | |
| act_ldo2 | 1.05 V | |
| act_ldo3 | 1.8 V | Wi-Fi power and SDIO reference |
| act_ldo4, act_ldo5 | 3.3 V | |
| act_ldo6 | 1.1 V | |
| vcc_18 | 1.8 V | |
| act_ldo8 | 1.85 V | |
| vdd_arm (SYR827) | 0.7125 to 1.5 V | CPU |
| vdd_gpu (SYR828) | 0.7125 to 1.5 V | GPU |

Which rail feeds the camera sensor's analog, digital and I/O supplies is not established.

## Other

- IR receiver on PWM0 (`ff680000`), decoded by the Rockchip remote driver; three key tables
  for user codes 0xf708, 0xff00 and 0x1dcc.
- USB: OTG controller `ff580000` (forced to host mode on stock), host controllers at
  `ff540000`, `ff500000` and `ff520000`.
- HDMI: `ff980000`; CEC and HDCP are disabled in the stock tree.
