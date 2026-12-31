#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
#
# Q10: builds the camera module camera.q10 (devices/classic/android/device/camera-q10) in the Docker volumes of the
# Android build and puts it on the card that is in the phone, with BB10 running. No image is built. The card must
# have the files of q10-wifi-card.py already.
#
#   bash devices/q10/scripts/q10-camera.sh <vendor.img the card was made from>
#   bash devices/q10/scripts/q10-camera.sh --build-only
#
# SSH=~/q10ssh by default. JOBS: parallel compile jobs (default 4).
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../../.."
[ $# = 1 ] || { sed -n '5,13s/^# \{0,1\}//p' "$0" >&2; exit 2; }
[ "$1" = --build-only ] || [ -f "$1" ] || { echo "DỪNG: không có file $1" >&2; exit 1; }
out=devices/q10/scripts/out
mkdir -p "$out"

echo "== Chép mã nguồn vào volume"
android/build/run.sh 'Q20_FIRMWARE_IN_IMAGE=true /bb2droid/android/install-device-tree.sh /lineage --tree-only'
echo "== Build camera.q10"
android/build/run.sh "BB2DROID_JOBS=${JOBS:-4} BB2DROID_MIN_FREE=10 Q20_FIRMWARE_IN_IMAGE=true BB2DROID_FLAVOUR=dev BB2DROID_BUILD_CONFIRM=1 /bb2droid/android/build/build.sh camera.q10"
android/build/run.sh 'cat /lineage/out/target/product/classic/vendor/lib/hw/camera.q10.so' </dev/null >"$out/camera.q10.so.part"
[ "$(head -c 4 "$out/camera.q10.so.part" | od -An -c | tr -d ' ')" = '177ELF' ] || { echo "DỪNG: build không ra camera.q10.so" >&2; exit 1; }
mv "$out/camera.q10.so.part" "$out/camera.q10.so"
ls -l "$out/camera.q10.so"
[ "$1" = --build-only ] || python3 devices/q10/scripts/q10-wifi-card.py "$1" --camera "$out/camera.q10.so"
