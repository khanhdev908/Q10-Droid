<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright The bb2droid Authors -->
# BlackBerry Q10 (SQN100-3)

Our own port on top of bb2droid (meowingwhitey): the BB10-side profile, kernel patches 0105-0123 (AMOLED takeover in
DSI video mode, buffer flips, maXTouch, key scanner restart, SLIMbus interrupts, charger plug, camera processor probe, the cameras' preview as V4L2 devices, IPv6 path MTU, GPU at 266 MHz, screen brightness, adbd beside the serial shell, a GPU clock that can stop) and the boot script. The Android device tree is the one in
`devices/classic/android`.

## Build and boot from the microSD card (host: WSL, repository root)

```sh
# 1. Kernel (CLEAN=1 when the tree in the Docker volume has another patch series)
CLEAN=1 JOBS=16 kernel/msm8960/build.sh q20_android_test_defconfig
# 2. Wi-Fi and Bluetooth files of your phone (BB10 running)
sh devices/q10/scripts/q10-stage-firmware.sh
# 3. Android. BB2DROID_JOBS goes inside the quotes: run.sh does not pass it on
android/build/run.sh '/bb2droid/android/patches/apply-patches.sh /lineage'
android/build/run.sh 'Q20_FIRMWARE_IN_IMAGE=true /bb2droid/android/install-device-tree.sh /lineage --tree-only'
android/build/run.sh 'BB2DROID_JOBS=2 Q20_FIRMWARE_IN_IMAGE=true BB2DROID_FLAVOUR=dev BB2DROID_BUILD_CONFIRM=1 /bb2droid/android/build/build.sh systemimage vendorimage ramdisk'
android/build/export.sh ~/q10-own-out
python3 -I android/ramdisk/mk-q20-ramdisk.py --debug ~/q10-own-out/ramdisk.img -o ~/q10-own-out/ramdisk-debug.img
# 4. Loader and boot bundle
DEVICE=q10 bb10/loader/build.sh
BB2DROID_BUNDLE_KERNEL=kernel/msm8960/out/q20_android_test_defconfig BB2DROID_BUNDLE_CONFIG=devices/q10/boot/default.json \
  BB2DROID_BUNDLE_RAMDISK=~/q10-own-out/ramdisk-debug.img BB2DROID_BUNDLE_PARK=0xbff7b000 DEVICE=q10 \
  sh bb10/loader/make-boot-bundle.sh 0xbfefb000
# 5. Handoff
bash devices/q10/scripts/q10-handoff.sh
```

Write the new system and vendor images to the card before step 5. Keep the Q10's screen lit until the handoff.

Only the Wi-Fi and Bluetooth files missing on a card that already works? No Android build needed. With the card in the
phone, BB10 running, and the `vendor.img` the card was made from:
`python3 devices/q10/scripts/q10-wifi-card.py <vendor.img>`.

The cameras (kernel patch 0118, `q20_cam=q10` in the boot configurations): our own camera module,
`devices/classic/android/device/camera-q10`, is not part of the images yet. On a card that has the Wi-Fi files, same
conditions: `bash devices/q10/scripts/q10-camera.sh <vendor.img>` builds it in the Docker volumes and puts it on the card. A change to
its small files only (`camera_files()` in `q10-wifi-card.py`) needs no build: `python3 devices/q10/scripts/q10-wifi-card.py
<vendor.img> --camera devices/q10/scripts/out/camera.q10.so`.
Everything, pictures included, is the processor's 1024x768 preview for now; no flash, no video recording tested.

For a root shell on the USB port (a COM port in Windows) make the bundle with `devices/q10/boot/usb.json`: the same as
`default.json` plus that port, `dev` images only. `devices/q10/scripts/q10-com-log.ps1` collects the sound state over it; with `-Photo rear` or `-Photo front` it takes one 1024x768 picture (`q20_cam=q10`) and writes a PNG.

## Boot Chooser: start Android from the phone

Once steps 1-5 work, the Q10 can do step 5 by itself. With the Q10 in BB10, unlocked, and the card in the phone:

```sh
bash devices/q10/scripts/q10-boot-chooser.sh        # builds what is missing, installs the boot chooser, the last boot bundle and the app
# On the Q10: open Boot Chooser, tap Rehearse (up to about 8 minutes, BB10 stays). When every step has passed:
bash devices/q10/scripts/q10-boot-chooser.sh arm    # from now on the button is Start Android and does start it
```

`status`, `log`, `disarm` and `remove` are the other words it takes. Run it again without a word after every new boot bundle.
The boot chooser is the one in `bb10/boot-chooser` (what it checks and how it goes back: its README). For the Q10's AMOLED it looks
at the panel once more right before the switch, because Linux can only take over a lit one. AutoRoot starts it after a
BB10 boot; until that chain has run, the app says that Boot Chooser is still starting. Our Android does not write the
"started" marker yet, so the count of unconfirmed attempts grows; that only holds back the automatic start, which is off.
