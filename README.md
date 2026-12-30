<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright The bb2droid Authors -->

# Q10-Droid: Android 12L for the BlackBerry Q10 (bb2droid port)

Q10-Droid runs Android 12L (LineageOS 19.1) on the BlackBerry Q10 (SQN100-3). It is built on
[bb2droid](https://github.com/meowingwhitey/bb2droid): BB10 starts as usual, a loader stops it and hands the CPU to
Linux, and Android starts from the microSD card. Nothing is flashed; a restart goes back to BB10.

- Build and boot steps: [devices/q10/README.md](devices/q10/README.md)
- What was found on the Q10's hardware: [docs/q10-port.md](docs/q10-port.md)

## Before you start

- **The phone must be rooted** (AutoRoot) with SSH as root. Rooting erases the phone. Back up first.
- **Security is weak.** The phone stays rooted, SELinux does not block, and this is a `userdebug` build. Do not use it for
  banking or work.
- **Do not leave it charging unattended** while it runs Android.

## Building from source

[docs/building.md](docs/building.md) describes the build. For the Q10 the kernel configuration is
`kernel/msm8960/q10-full-release.config`, and the Android build for the internal storage is made with
`Q20_STORAGE=emmc`. Other documents in `docs/` are the original project's and are about the Classic, unless their name says
`q10`. Its README is kept in [docs/classic-readme.md](docs/classic-readme.md).

## Repository layout

| Path | Contents |
|---|---|
| `bb10/` | What runs under BB10: the loader, the payload, the boot chooser and its app, the autostart hook, helper tools |
| `kernel/msm8960/` | The Linux 3.4 kernel as a pinned base commit plus a patch series, with its build and checks |
| `android/` | The LineageOS 19.1 build environment, manifests, carried patches, ramdisk tool, and a host test of the flavours (`android/hosttest/`) |
| `devices/classic/` | Everything specific to the phone. The name is the original project's; on this branch it is changed for the Q10: Android device tree, BB10-side profile, boot configurations, hardware tables, and `android/flavours.json`, the definition of the `standard` and `dev` flavours that the Android build and the release assembly read |
| `devices/_template/` | Skeleton for another device |
| `installer/` | The installer and uninstaller (`installer/bb2droid`), run on a computer; `installer/sdcard/` holds the card layout and write plan |
| `tools/release/` | Release assembly: checks finished build outputs and makes the folder the installer installs from |
| `tools/perf/` | Performance measurements on a phone (boot, app launch, scrolling, memory, CPU, battery) and the computer-side summaries. Developer tool, not supported |
| `tools/` (other folders) | Developer tools. Not needed to run Android, not supported |
| `artwork/` | The boot picture and its generators |
| `docs/` | Documentation |
| `LICENSES/` | Licence texts |

Build inputs that cannot be redistributed live in a git-ignored `local/` folder that you fill
yourself; [docs/building.md](docs/building.md) lists them.

## Licence

- The project's own code, scripts and documentation, and the Android device tree: Apache-2.0.
- The kernel patch series in `kernel/msm8960/patches/`: GPL-2.0-only.
- A patch against another project (`android/patches/`) is under that project's licence.
- Files adapted from other work keep their original notices.

Every source file carries an SPDX identifier or the notice of the work it was adapted from. See
[LICENSE](LICENSE), [LICENSES/](LICENSES/), [NOTICE](NOTICE) and
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md). The repository contains no BlackBerry firmware,
no GPU driver, no Wi-Fi or Bluetooth firmware and no Google apps.

## Unofficial project

Q10-Droid is an independent, unofficial project. It is not affiliated with, endorsed by or supported by BlackBerry Limited,
the LineageOS project, Google LLC, Qualcomm or the original bb2droid project. It comes with no warranty; you use it at your
own risk.

BlackBerry, BlackBerry Q10, BlackBerry Classic and QNX are trademarks of BlackBerry Limited. Android is a trademark of
Google LLC. LineageOS is a trademark of LineageOS LLC. Qualcomm and Adreno are trademarks of Qualcomm Incorporated. Linux is
a trademark of Linus Torvalds. All other names belong to their owners and are used here only to identify the hardware and
software involved.

## Questions and problems

[Issues of this repository](https://github.com/khanhdev908/Q10-Droid/issues). Remove serial
numbers, the IMEI, the PIN and network names first. Please do not take Q10 questions to the original project.

## Credits & Acknowledgements

bb2droid stands on the work of many others. Thank you to:

**For the Q10 port**

- **[meowingwhitey](https://github.com/meowingwhitey/bb2droid)** – the original bb2droid: the handoff from BB10 to Linux,
  the kernel work and everything below.
- **[giannoccarol](https://github.com/giannoccarol/bb2droid)** – the installation on the internal storage, without a
  microSD card.
- **He11kern** – contributions to AutoRoot V4, named in its release notes.
- **[simoneluconi, GalaxyCameraRevived](https://github.com/simoneluconi/GalaxyCameraRevived)** – a kernel driver for the
  M9MO camera processor, used as a reference.
- **[boartat](https://github.com/boartat/bb2droid)** – an earlier Q10 port whose kernel patches, drivers and Android
  changes this branch builds on.

**For bb2droid, as the original project lists them:**

**Foundations**

- **The Android Open Source Project** – the operating system, and the gralloc module the
  Classic's graphics buffer modules are adapted from.
- **LineageOS** – LineageOS 19.1, and the kernel base tree
  [`LineageOS/android_kernel_sony_msm8x60`](https://github.com/LineageOS/android_kernel_sony_msm8x60).
- **LineageOS-UL** – the forks that keep Android 12L running on a 3.4 kernel without eBPF, and
  the base manifest this build syncs from.
- **The Linux kernel community, Qualcomm / Code Aurora Forum and Sony** – Linux 3.4 and the
  MSM8960 platform, PMIC, display, kgsl and bcmdhd drivers the Classic board support builds on.
- **followmsi** – the MSM8960 display, audio and media HALs for LineageOS 19.1 used by this build,
  and the Nexus 7 (flo) trees that served as the reference for a 3.4-kernel device on 12L.

**Authors of carried Android patches**

- **Roman Stratiienko** – the two `frameworks/base` changes that turn off the stretch overscroll
  and the patterned ripple, effects an Adreno 225 cannot afford.
- **Masahiro Yamada** – the kbuild change that creates the kernel output directory, without
  which the Android build cannot build a 3.4 kernel.
- **Duy Truong** – bracket checking in `SQLiteTokenizer`, needed by current LineageOS providers.
- **Danny Lin** – the app signature spoofing change (forward-ported from work by gudenau). It is
  carried here only so that the build can take it out again.

**BlackBerry 10 groundwork**

- **AutoRoot ([bb10.root.sx](https://bb10.root.sx))** – root access on BB10, which everything
  here starts from, and its add-on start mechanism that the boot chooser uses.
- **[`bb10mt`](https://github.com/bb10root/bb10mt)** – the flashing tool used to root the phone.
- **Preservers of the BlackBerry 10 Native SDK** – the SDK is no longer offered by its maker; the
  BB10-side programs are built against its headers and libraries.

**Binaries and assets** (none are in this repository)

- **Qualcomm** – the Adreno 225 user-space driver and microcode.
- **AdrianDC** – the public Sony vendor repository from which the driver is fetched at pinned
  commits.
- **linux-firmware** – the two Adreno 225 microcode files built into the kernel, with redistribution terms.
- **MindTheGapps** – the optional Google apps package.
- **The DejaVu fonts project, Bitstream and Tavmjong Bah** – the typeface the boot chooser app's
  bitmap font is rendered from.
- **Google** – the Android robot in the boot picture and the app icon. The Android robot is
  reproduced or modified from work created and shared by Google and used according to terms
  described in the Creative Commons 3.0 Attribution License.

**Tools**

- **iw (Johannes Berg and contributors), libnl, wpa_supplicant (Jouni Malinen and
  contributors)** – the Wi-Fi diagnostics ramdisk.
- **BusyBox** – the shell of the test kernel's built-in ramdisk.
- **The Android NDK (LLVM/clang), GNU binutils and GCC 4.9** – the toolchains: clang compiles the
  BB10-side programs, binutils links them, GCC builds the kernel.
- **Unicorn** – the CPU emulator that runs the loader's and the payload's machine code in the
  host tests. **Pillow** – font and picture generation.

**Knowledge**

- **stanw47, *Blackberry-Classic-Research*** – public notes on the Classic's hardware and BB10
  internals.
- **BBAndroids, balika011 and Guizmox** – LineageOS on the BlackBerry Passport: proof that BB10
  hardware can run Android natively.
- **xerpi (vita-baremetal-loader), fail0verflow (ps4-kexec), linux-3ds, linux-wiiu, the
  kexec-hardboot authors, Open Surface RT and mainline4lumia** – prior art in leaving a vendor
  operating system for Linux. No code was taken.
- **aimindseye (SableOS for the Zinwa Q25)** – the idea of scroll keys in the key character map,
  re-implemented here.
- **Solder Party** – the BBQ20KBD schematics, a reference for the keyboard module.
- **Maintainers of 3.4-kernel device trees on Android 12L** (Samsung klte and jf, HTC and Sony
  MSM8960 devices, Exynos 4412 devices) and **phhusson** – configuration choices for old kernels.
- **postmarketOS and the mainline MSM8960 and freedreno developers** – the state of mainline
  support for this SoC and GPU.
- **CrackBerry and XDA forum members** – threads on BB10 firmware and failure modes that shaped
  this project's safety rules.

Licences and required notices of third-party components are in
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
