<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright The bb2droid Authors -->

# BlackBerry Q10 port: what was found

A port of bb2droid to the BlackBerry Q10. It boots LineageOS 19.1 (Android 12L) from the microSD card or, since
2026-12-28, from files on the internal storage next to BB10 (see [Internal storage](#internal-storage)).
Everything here was seen on **one phone**: SQN100-3, board R085 Rev 16, BB10 10.3.3.3216, rooted with
AutoRoot. Nothing was tried on a Classic with these changes.

The facts were measured on the phone, or read from the programs of its own BB10 to make the hardware work with
Linux. No BlackBerry file, no disassembly and no value that belongs to one phone is in this repository.

## Status

| Part | State |
|---|---|
| Display, GPU, two cores | Work |
| Touch, keyboard, volume, mute and power keys | Work |
| Speaker, earpiece, microphone | Work |
| Wi-Fi, Bluetooth | Work |
| Rear and front camera (photo and video) | Work |
| Sensors, vibration, LED, keyboard light | Work |
| Battery gauge, charging with automatic stop when full | Work. A long charge from a nearly empty battery was not watched |
| Headset jack | Plug detection, stereo sound and the headset's microphone work; one headset tried. Button not checked |
| NFC | Reads a card (ISO-DEP, NFC-A) and its NDEF records; one card tried. Writing a tag and card emulation not tried |
| GPS | Works. First fix after 533 s at a window, without assistance data; accuracy 442 m, then 136 m a minute later. Not tried outdoors. The list of satellites used in the fix stays empty. Turn on Location Services in BB10 first |
| Modem | Radio on, baseband version read. **No SIM was available: calls, SMS, data and emergency calls are untested** |
| VoLTE | Missing |
| SELinux | Permissive |
| Suspend | None. The cores idle (WFI) and power is saved while the screen is off |

**Do not rely on this build for emergency calls.** The RIL of this branch passes emergency numbers to the modem
instead of refusing them, and that has only been run against the simulated modem.

## Internal storage

The method is giannoccarol's, from the fork <https://github.com/giannoccarol/bb2droid> (commit `8d550b4`), described
there in its document "emmc-install": Android's images are ordinary files in BB10's data partition
(`/var/bb2droid/emmc`). A map lists the sectors of those files, the first program of Linux makes device-mapper
devices from it, and the kernel lets writes through only to the sectors of `userdata.img` and `marker.img`. BB10,
its boot areas, NVRAM and the RPMB partition are never written.

What the Q10 needed on top:

- Its data partition starts at the same sector but has another size (patch 0169). With `q20_emmc=on` no write at all
  gets through.
- **BB10's `dd` refuses to seek to 2 GiB or beyond in a file** (`Invalid argument`), but writes on past that point.
  `installer/phone/emmc.sh` starts such a write at MiB 2047 and writes what is in between over itself. Without it
  the installation of a system image larger than 2 GiB stops with `why=write`.
- `fstab.classic.emmc` for the Android 12L tree, and `Q20_STORAGE=emmc` to build with it. `q20-boot.sh` finds the
  firmware area and the success marker in the two files instead of on the card.
- `bb10/boot-chooser-q10-emmc`: the fork's boot chooser with the Q10's screen wake. The fork's option to switch
  without waiting for the stock watchdog pet is left out in this branch: it always waits, up to 8 minutes.

First start on the phone (2026-12-28): 93 extents, all files compared with the storage before the switch, Android up
after about 3 minutes with a blank user area. Reads 33 MB/s and writes 19 MB/s through the BAM (8.6 MB/s reading by
PIO); 26702 transfers, 0 failed. A 200 MiB file read back the same. One phone, one start: not a long-term test.

## The same as on the Classic

- Both stock files in `devices/classic/bb10/tzwdt-firmware-profile.h` are identical, so the TrustZone watchdog
  profile fits as it is.
- The loader, the preserved-memory addresses in `settings.example` and the boot chooser's method.
- WCD9310 codec on SLIMbus, reset on PM GPIO 34, speaker amplifier on PM GPIO 18.
- BCM4334 with the same pins: Wi-Fi TLMM 42 and 79, Bluetooth TLMM 26-29, 38 and 80. Same firmware files, but
  another calibration file (see below).
- Sensors (LIS3DSH, AMI306R, MPU3050, BH1761/RPR-0400 family), vibration, LED and keyboard light drivers.

## Different on the Q10

### Handoff

The panel must still be lit when Linux takes over. BB10's lock screen goes dark after a few seconds, and the first
boot had a dark panel because of it. `bb10/boot-chooser-q10` wakes the screen every second until the handoff.
`bb10/boot-chooser-q10-emmc` compares the map of the image files just before the switch, which takes about ten
seconds, and the panel went dark in them once. It now wakes the screen from before that check until the handoff, and
reads the panel's reset line again right before it: with the panel off it does not switch.

### Display (patches 0158 and 0160)

- OLED on a 462 MHz DSI link. It is taken over in video mode: `q20_fb=clk+vsnap+vstop+smmu+dsi+mdp+logo+rddpm+video+fb`
  with `board_q20_display.rate=462`.
- In video mode a frame kick does nothing, so a buffer flip never changed the picture. The flip now programs RGB1 for
  the new buffer and waits for the vertical sync.
- Without the `fb` step there is no `/dev/graphics/fb0` and Android restarts in a loop.
- **Never use the `snap` step.** It reads MDP registers from 0x051000c8 on, and the phone resets.
- There is no `lcd-backlight`. The keys app dims in software (`Dimmer.java`, SurfaceFlinger colour matrix).

### Input (patch 0159)

- Touch: Atmel maXTouch at I2C 0x4a, no axis flipped or swapped.
- Its positions tremble by a few pixels. `q20-touchfuzz` sets a fuzz of 6 for the input device.
- Keyboard: the scanner often reports no key in the state BB10 leaves it. Switching it off and on once
  (`q20_kbd_restart=1`, with `q20_kbd_cycle=6`) fixes it.

### Battery and charging (patches 0161 and 0162)

- MAX17047 gauge with DesignCap 0x1108 (2180 mAh).
- BB10 leaves IBAT_MAX 1275 mA, IBAT_SAFE 1425 mA and VDD_MAX 4350 mV. The Q10 gets rows of its own that stay
  inside these.
- BB10 leaves charging off when the battery is full, so Linux must start it again later.

### Audio (patch 0165)

BB10 leaves `PGD_INT_EN = 3`. The first capture raised bit 1, which nothing cleared. The storm guard then switched the
interrupt off, and every later codec access timed out. Masking and clearing the ported device's interrupts, as is done
for the framer, fixes it. The codec answers with `rebootbus` and a codec reset, not with `noreset`.

### Headset jack (`q10_spark.ko`)

The chip is the TI variant of what BB10 calls "Spark": I2C 0x40 on GSBI9, ID register 0x0B. Interrupt TLMM 43
(low, pull-up), power TLMM 74, L9, 13.5 MHz key scan clock on TLMM 52.

### Cameras (`q10_cambus.ko`, `q10_m9mo.ko`, `q10_cam.ko`)

Both cameras are behind an M9MO image processor on GSBI4 (TLMM 20 and 21). The Classic has no such chip.

| Signal | Pin |
|---|---|
| 1.2 V enable | TLMM 2 |
| 1.8 V enable | TLMM 3 |
| Power enable | TLMM 78 |
| Reset | TLMM 54 |
| Interrupt | TLMM 76 |
| Clock | CAMCLK0, 16 MHz, TLMM 5 |
| Analogue supply | L16, 2.825 V |

- On the Classic TLMM 2 is the headset reset and TLMM 3 the flash strobe. Do not use its pin table.
- Order: 1.2 V, 1 ms, 1.8 V, L16, power enable, clock, reset high, then the interrupt says the chip has started.
- Link: CSI port 0, 4 lanes, 266 MHz per lane, YUV 4:2:2 8 bit (data type 0x1E). VFE from PLL2.
- The processor delivers finished JPEGs: 2448x2448 rear, 1200x1200 front.
- **Its program is stored in its own flash and is never written.** A failed write would end the camera. In category
  0x0F only 57 = 1 and 12 = 1 are sent.

### NFC (`q10_nfcbus.ko`, `nfc-q10/`)

Inside Secure MicroRead at I2C 0x5E on i2c-8, reset TLMM 73, data waiting TLMM 106. It speaks HCI over SHDLC. At boot
the I2C node can appear after the script that looks for it, so the script waits up to 3 seconds.

### GPS (patch 0168, `modem/ril/gps-q20.c`)

The modem's location service over QMI. `q20_modem_allow=loc` lets the HAL start and stop it.

With one start of BB10 every position report came back with status 7 (engine locked) and no satellites. After
Location Services was turned on in BB10 and Android was started again, the engine ran and satellites were reported. The
HAL drops a status above 1 without a log line. It does not send the message that sets the lock, because the modem may
store it.

### Kernel command line (patch 0167)

The Q10's line nearly fills the 1024 bytes. Further words come from the kernel configuration
(`CONFIG_Q20_EXTRA_PARAMS`).

### Temperature

The sensors need five calibration bytes that are different in every phone (`q20_tsens_cal=`). `q10.json` leaves them
out: the kernel then uses estimates. Your own are at 0x00700404 to 0x00700408 (QFPROM), one byte per sensor; read them
under BB10.

## Possibly useful for the Classic too

- `gralloc-ion` refused YV12 buffers for the GPU, and H.264 playback failed with MediaCodec error 14. Allowing them
  fixed video in WebView and VideoView.
- The SLIMbus interrupt fix, the GPS HAL, and the words from the kernel configuration.
- Launcher patches for a square screen: the home screen and the recent apps stay upright, a swipe passes one or two cards, and no grown icon when animations are off.
- A larger layout for 720x720 at density 256: 5 by 3 home grid, quick settings, PIN pad, one-line lock screen clock.

## Files that are left out, and where to find them

These may not be passed on. Each one can be obtained by the owner of a phone.

| Left out | Why | Where to look |
|---|---|---|
| Adreno 225 driver (`libEGL_adreno.so`, `libGLESv2_adreno.so`, `libgsl.so`, `libsc-a2xx.so` and others) | Qualcomm's, no licence to distribute | `devices/classic/android/graphics/fetch-blobs.sh` downloads them from the public source it names, `patch-blobs.sh` prepares them. The list with SHA-256 is `proprietary-files-graphics.txt`. `tools/release/gpu-driver/fill.py` puts them into a release image |
| GPU microcode `a225p5_pm4.fw` | No licence to distribute | In your own BB10: `/usr/lib/graphics/msm8960/pm4_microcode_a225_v2.fw` |
| GPU microcode `a225_pm4.fw`, `a225_pfp.fw` | Has its own licence | The linux-firmware project, folder `qcom`. See `kernel/msm8960/README.md` and `LICENSES/LICENSE.qcom` |
| Wi-Fi firmware | Broadcom's and BlackBerry's | In your own BB10: `/lib/firmware/bcm/firmware_bcm4334.bin` |
| Wi-Fi calibration of the Q10 | BlackBerry's | In your own BB10: the `/lib/firmware/bcm/bcm_cfg_bcm4334_*_7.ini` file that `/var/wlan` links to |
| Bluetooth patch file | Broadcom's and BlackBerry's | In your own BB10: `/lib/firmware/bluetooth/BCM_BCM4334_R044_Nevada.hcd` |
| Camera processor's program | Stored in the camera itself | Nothing to fetch. Leave it as it is |
| BB10 SDK (NDK) files for the programs in `bb10/` | BlackBerry's | `docs/building.md` |

The installer has the phone copy its own Wi-Fi, Bluetooth and GPU microcode files to the card. They are checked by
SHA-256 and never pass through the computer.

## References that helped

- [GalaxyCameraRevived](https://github.com/simoneluconi/GalaxyCameraRevived): another device with an M9MO. Its kernel
  driver showed how the command categories are used.
- `drivers/nfc/microread` and `net/nfc/hci` in the Linux kernel: the MicroRead's pipes and SHDLC.
- [linux-firmware](https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git): the GPU microcode with
  its licence.

## Where the code is

| Path | Contents |
|---|---|
| `kernel/msm8960/patches/0158-…` to `0168-…` | Kernel patches (0163, a boot picture, is left out) |
| `kernel/msm8960/q10-full.config` | Kernel configuration of the current build. The other `q10-*.config` files are earlier steps |
| `devices/classic/boot/q10.json` | Boot configuration. **Not yet booted in this form** |
| `bb10/boot-chooser-q10/` | The boot chooser with the wake loop |
| `devices/classic/android/device/q10-modules/` | Camera, headset and NFC bus drivers |
| `devices/classic/android/device/nfc-q10/` | NFC HAL |
| `devices/classic/android/device/modem/ril/gps-q20.c` | GPS HAL |
| `devices/classic/android/device/q10camera/` | Camera app for a square screen |

The device tree still uses the code name `classic`. This branch is made for the Q10: do not install it on a Classic. A
clean device folder for the Q10 would be the next step.

## Licences

As in the rest of the repository ([NOTICE](../NOTICE)): Apache-2.0 for the project's code and the Android device tree,
GPL-2.0-only for the kernel patches and the kernel modules in `q10-modules/`. Every file names its licence.

The work was done with a lot of help from an AI coding assistant.
