#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
# Builds the Q10's kernel modules into out/ here, against a kernel that kernel/msm8960/build.sh has built.
#   build.sh [kernel out name]     default q10-full; the modules fit that kernel only
# Environment: BB2DROID_KERNEL_VOLUME, BB2DROID_KERNEL_IMAGE as in kernel/msm8960/build.sh
set -eu
here=$(cd "$(dirname "$0")" && pwd); name=${1:-q10-full}
mkdir -p "$here/out"
docker run --rm -v "${BB2DROID_KERNEL_VOLUME:-bb2droid-kernel-src}":/src -v "$here":/m:ro -v "$here/out":/o "${BB2DROID_KERNEL_IMAGE:-bb2droid-kernel-build}" sh -ec '
	export ARCH=arm SUBARCH=arm; . /etc/profile >/dev/null 2>&1 || true
	CC=${CROSS_COMPILE:-$(ls /usr/bin /opt/*/bin 2>/dev/null | grep -m1 "arm.*eabi.*-gcc$" | sed s/gcc$//)}
	mkdir /tmp/w && cp /m/*.c /m/*.h /m/Makefile /tmp/w/
	make -C "/src/build/$1" CROSS_COMPILE="$CC" M=/tmp/w modules
	"${CC}strip" --strip-debug /tmp/w/*.ko; cp /tmp/w/*.ko /o/' sh "$name"
( cd "$here/out" && shasum -a 256 *.ko > modules.sha256 && cat modules.sha256 )
