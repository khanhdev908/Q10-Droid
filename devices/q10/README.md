<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright The bb2droid Authors -->
# Q10 (SQN100-3) on branch claude/q10-v2

This branch is upstream bb2droid (meowingwhitey, main) merged with the Q10 work of
[boartat/bb2droid](https://github.com/boartat/bb2droid) (Apache-2.0 /
GPL-2.0-only, authorship kept in the git history). On top of it: the BB10-side profile in `devices/q10/`
(copied from the Classic, verified identical on the phone) and our own SD-card boot flow in `scripts/`.

Kernel patches 0105-0112 of `claude/q10-port` are not here: their work is covered by upstream 0105-0157 and
boartat's 0158-0171 (without 0163, a boot picture) (video-mode takeover at 462 MHz, buffer flips in video mode, maXTouch at 0x4a, battery gauge,
charging, eMMC). The Android device tree still lives in `devices/classic/android` (code name `classic`).

## Build and boot from the microSD card (host: WSL, repository root)

```sh
# 1. Kernel (CLEAN=1 once: the tree in the Docker volume still has the old patch series)
CLEAN=1 CONFIG_FRAGMENT=q10-full.config OUT_NAME=q10-full JOBS=16 kernel/msm8960/build.sh q20_android_test_defconfig
# 2. Camera, headset and NFC modules for that kernel (go into the vendor image)
sh devices/classic/android/device/q10-modules/build.sh q10-full
# 3. Wi-Fi/Bluetooth firmware of your phone (BB10 running, ssh q10 works)
sh devices/q10/scripts/q10-stage-firmware.sh
# 4. Android: device tree + build with the firmware in the image (see docs/building.md)
android/build/run.sh '/bb2droid/android/patches/apply-patches.sh /lineage'
android/build/run.sh 'Q20_FIRMWARE_IN_IMAGE=true /bb2droid/android/install-device-tree.sh /lineage --tree-only'
android/build/run.sh 'Q20_FIRMWARE_IN_IMAGE=true BB2DROID_FLAVOUR=dev BB2DROID_BUILD_CONFIRM=1 /bb2droid/android/build/build.sh systemimage vendorimage ramdisk'
android/build/export.sh ~/q10-build-out-v2
python3 -I android/ramdisk/mk-q20-ramdisk.py --debug ~/q10-build-out-v2/ramdisk.img -o ~/q10-build-out-v2/ramdisk-debug.img
# 5. Loader and boot bundle
DEVICE=q10 bb10/loader/build.sh
BB2DROID_BUNDLE_KERNEL=kernel/msm8960/out/q10-full BB2DROID_BUNDLE_CONFIG=devices/classic/boot/q10.json \
  BB2DROID_BUNDLE_RAMDISK=~/q10-build-out-v2/ramdisk-debug.img BB2DROID_BUNDLE_PARK=0xbff7b000 DEVICE=q10 \
  sh bb10/loader/make-boot-bundle.sh 0xbfefb000
# 6. Handoff (pushes loader + bundle, waits for the stock watchdog pet, hands the state to the kernel)
bash devices/q10/scripts/q10-handoff.sh
```

The system and vendor images on the card must be replaced by the new build (step 4) the same way as before.
Keep the Q10's screen lit until the handoff: the kernel takes over the lit panel and cannot switch it on.
