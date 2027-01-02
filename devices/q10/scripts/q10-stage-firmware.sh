#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
# Copies the Wi-Fi and Bluetooth files of YOUR Q10 (over ssh, BB10 running) into local/firmware/,
# with the calibration text BB10 itself uses (the _7 file on a Q10) as vendor/etc/wifi/nvram_net.txt.
# Then build Android with Q20_FIRMWARE_IN_IMAGE=true so the files are in the vendor image.
#   sh devices/q10/scripts/q10-stage-firmware.sh          (repository root; SSH=~/q10ssh by default)
# The files are BlackBerry's and Broadcom's: keep them on your machine, never commit them.
set -eu
SSH=${SSH:-$HOME/q10ssh}
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
mkdir -p "$TMP/lib/firmware/bcm/lte_coex" "$TMP/lib/firmware/bcm/wlan_performance" "$TMP/lib/firmware/bluetooth"
echo "Listing the firmware on the phone (BB10 running, $SSH)..."
for f in $($SSH 'cd /lib/firmware && ls bcm/*.bin bcm/*.ini bcm/*.cfg bcm/lte_coex/*.cfg bcm/wlan_performance/*.cfg bluetooth/*.hcd 2>/dev/null'); do
	echo "  $f"
	$SSH "cat /lib/firmware/$f" > "$TMP/lib/firmware/$f"
done
CAL=$($SSH 'ls -l /var/wlan 2>/dev/null' | sed -n 's#.*-> /lib/firmware/bcm/\(bcm_cfg_bcm4334_[A-Za-z0-9_]*\.ini\)$#\1#p' | sort -u)
[ "$(echo "$CAL" | wc -l)" = 1 ] && [ -n "$CAL" ] || { echo "!! BB10's calibration file not found in /var/wlan (got: $CAL)" >&2; exit 1; }
echo "BB10 uses $CAL"
sh "$ROOT/tools/wifi-diagnostics/stage-wifi-firmware.sh" "$TMP"
cp "$TMP/lib/firmware/bcm/$CAL" "$ROOT/local/firmware/android/vendor/etc/wifi/nvram_net.txt"
echo "nvram_net.txt <- $CAL"
