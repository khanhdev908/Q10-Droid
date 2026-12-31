#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
#
# Boot Chooser on the Q10: the app that starts Android from BB10 itself, without a computer.
# Run from the repository root on the host, with the Q10 in BB10 and its Android card in the phone:
#
#   bash devices/q10/scripts/q10-boot-chooser.sh            install or update (tools, boot bundle, app); starts nothing
#   bash devices/q10/scripts/q10-boot-chooser.sh arm        let "Start Android" really start Android (before: rehearsal only)
#   bash devices/q10/scripts/q10-boot-chooser.sh disarm     back to rehearsals
#   bash devices/q10/scripts/q10-boot-chooser.sh status     what is installed and whether it is ready
#   bash devices/q10/scripts/q10-boot-chooser.sh log        the last 150 lines of the phone's log
#   bash devices/q10/scripts/q10-boot-chooser.sh remove     remove the app and the boot chooser
#
# The boot bundle is the one of the last make-boot-bundle.sh (the one q10-handoff.sh uses). Install again after a new one.
# Environment: BB2DROID_SSH (default ~/q10ssh).
set -euo pipefail
cd "$(dirname "$0")/../../.."

export DEVICE=q10 BB2DROID_SSH=${BB2DROID_SSH:-$HOME/q10ssh} BB2DROID_MARKER_KEY=$PWD/local/q10-marker.key
BUNDLE=$PWD/bb10/loader/out/work/bundle/boot.bundle
BC=/var/addons/bb2droid/data/boot-chooser.sh
FONTS=$PWD/local/dejavu
FONT_URL=https://downloads.sourceforge.net/project/dejavu/dejavu/2.33/dejavu-fonts-ttf-2.33.tar.bz2

die() { echo "LỖI: $*" >&2; exit 1; }
phone() { "$BB2DROID_SSH" "$1" < /dev/null; }
installed() { phone "[ -f $BC ]" || die "Boot Chooser chưa được cài: chạy script này không kèm tham số trước"; }

[ -x "$BB2DROID_SSH" ] || die "không có $BB2DROID_SSH"
[ "$(phone 'uname -s' || true)" = QNX ] || die "không nối được tới Q10. Máy phải đang ở BB10, bật Wi-Fi"

case ${1:-install} in
install) ;;
arm | disarm)
	installed
	[ "$1" = arm ] && v=1 || v=0
	phone "sh $BC set armed $v"
	[ $v = 1 ] && echo "OK: từ giờ nút Start Android sẽ vào Android thật" || echo "OK: từ giờ chỉ chạy thử, không vào Android"
	exit 0 ;;
status) installed; phone "sh $BC status"; exit 0 ;;
log) installed; phone "sh $BC log 150"; exit 0 ;;
remove)
	installed
	"$BB2DROID_SSH" 'sh -s' < bb10/boot-chooser/device-remove.sh
	exit 0 ;;
*) die "không hiểu '$1' (install, arm, disarm, status, log, remove)" ;;
esac

echo "== 1/5 Kiểm tra Q10 (chỉ đọc)"
for f in /var/rootdata/install.sh /proc/boot/pathtrust; do
	phone "[ -f $f ]" || die "không thấy $f của AutoRoot trên Q10. Chưa thay đổi gì"
done
[ "$(phone 'dd if=/dev/emmc/sd0 bs=512 count=1 2>/dev/null' | dd bs=1 skip=440 count=4 2>/dev/null | tr -d '\0')" = A02Q ] ||
	die "thẻ trong máy không có nhãn A02Q của bb2droid (hoặc chưa cắm thẻ). Chưa thay đổi gì, gửi dòng này cho Claude"
phone 'grep -q addons /var/rootdata/install.sh' ||
	echo "  LƯU Ý: chuỗi khởi động của AutoRoot không nhắc tới /var/addons, có thể Boot Chooser không tự chạy lại sau khi reboot"
[ -f "$BUNDLE" ] || die "chưa có $BUNDLE: chạy make-boot-bundle.sh (devices/q10/README.md)"
grep -aq 'q20_fb=q10' "$BUNDLE" || die "$BUNDLE không phải gói của Q10"
if grep -aq 'androidboot.q20.usb=acm' "$BUNDLE"; then
	echo "  Gói này có cổng COM (root qua USB, không mật khẩu): đừng cắm Q10 vào PC lạ khi đang ở Android"
fi

echo "== 2/5 Chuẩn bị font và thư viện cho app"
for tool in shasum unzip curl python3; do command -v $tool > /dev/null || die "thiếu lệnh $tool"; done
if [ ! -f "$FONTS/DejaVuSans.ttf" ] || [ ! -f "$FONTS/DejaVuSans-Bold.ttf" ]; then
	mkdir -p "$FONTS"
	curl -fsSL "$FONT_URL" -o "$FONTS/dejavu-2.33.tar.bz2" || die "không tải được font DejaVu 2.33"
	python3 -I - "$FONTS/dejavu-2.33.tar.bz2" "$FONTS" bb10/boot-chooser-app/dejavu-2.33.sha256 <<'PY'
import hashlib, os, sys, tarfile
sums = dict(reversed(line.split()) for line in open(sys.argv[3]) if line.strip() and line[0] != '#')
with tarfile.open(sys.argv[1]) as archive:
    for name, want in sums.items():
        data = archive.extractfile('dejavu-fonts-ttf-2.33/ttf/' + name).read()
        if hashlib.sha256(data).hexdigest() != want:
            sys.exit('LỖI: font %s tải về không đúng sha256' % name)
        with open(os.path.join(sys.argv[2], name), 'wb') as out:
            out.write(data)
PY
fi
python3 -I -c 'from PIL import ImageFont' 2> /dev/null || die "thiếu Pillow, cài bằng: sudo apt install -y python3-pil"
# the SDK headers of screen and bps are in the same sysroot unless they were put somewhere else
if [ -z "${BB2DROID_BB10_SDK_INCLUDE:-}" ] && [ ! -d local/bb10-sdk-include ]; then
	export BB2DROID_BB10_SDK_INCLUDE=$PWD/local/bb10-sysroot/usr/include
	{ [ -f "$BB2DROID_BB10_SDK_INCLUDE/screen/screen.h" ] && [ -f "$BB2DROID_BB10_SDK_INCLUDE/bps/navigator.h" ]; } ||
		die "không thấy screen/screen.h và bps/navigator.h trong local/bb10-sysroot/usr/include"
fi

echo "== 3/5 Build"
log=$PWD/local/q10-boot-chooser-build.log
build() { # script
	echo "  $1"
	bash "$1" > "$log" 2>&1 || { tail -30 "$log" >&2; die "build lỗi: $1"; }
}
# the loader is not rebuilt when it is there: that very build has already handed this phone over
[ -f bb10/loader/out/handoff-loader ] || build bb10/loader/build.sh
[ -f bb10/preserved-memory/out/pmem-object ] || build bb10/preserved-memory/build.sh
[ -f bb10/tz-watchdog-state/out/tzwdt-state ] || build bb10/tz-watchdog-state/build.sh
[ -f bb10/physmem-read/out/physmem-read ] || build bb10/physmem-read/build.sh
build bb10/boot-chooser/build.sh
build bb10/boot-chooser-app/build.sh

echo "== 4/5 Cài Boot Chooser"
# AutoRoot only makes the add-on folder with its first add-on
phone '[ -d /var/addons ] || { mkdir /var/addons && chown 0:0 /var/addons && chmod 755 /var/addons; }' || die "không tạo được /var/addons"
# The folder that tzwdt-state writes to must be safe from other processes: the chooser refuses it otherwise.
phone 'chmod +t /var/rootdata && mkdir -p /var/rootdata/bb2droid && chown 0:0 /var/rootdata/bb2droid && chmod 755 /var/rootdata/bb2droid' ||
	die "không đặt được quyền của /var/rootdata"
new=0
phone '[ -f /var/addons/bb2droid/state/settings ]' || new=1
sh bb10/boot-chooser/install.sh "$BUNDLE"
# "remove" leaves the off file behind
phone "[ ! -f /var/addons/bb2droid/state/disable ] || sh $BC enable"
if [ $new = 1 ]; then
	# The same limits as q10-handoff.sh, a little stricter: a slow check then does not cost another wait of 8 minutes.
	phone "sh $BC set min_left_export 420 && sh $BC set launch_min_left 240" > /dev/null || die "không ghi được cài đặt"
fi

echo "== 5/5 Cài app (mở khóa màn hình Q10)"
sh bb10/boot-chooser-app/install.sh
echo
state=$(phone "sh $BC status")
echo "$state"
echo
case $state in
*armed=1*) echo "OK: đã cập nhật. Mở app Boot Chooser trên Q10, bấm Start Android." ;;
*)
	echo "OK: đã cài. Mở app Boot Chooser trên Q10 và chạy thử (Rehearse) trước; máy sẽ ở lại BB10."
	echo "Chạy thử qua hết thì bật thật: bash devices/q10/scripts/q10-boot-chooser.sh arm" ;;
esac
