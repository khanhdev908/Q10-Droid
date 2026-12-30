#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
#
# "Install Q10-Droid.command" at the top of a Q10-Droid zip: double-click on a Mac, or run it on Linux (fork). It looks for
# python3 and ssh, then runs installer/bb2droid easy on the folder release/ beside it.
here=$(cd "$(dirname "$0")" && pwd) || exit 1
ko=0
case "$(defaults read -g AppleLanguages 2>/dev/null | sed -n 2p)${LANG:-}" in *ko*) ko=1 ;; esac
say() { if [ $ko = 1 ]; then echo "$2"; else echo "$1"; fi; }
finish() {
	if [ -t 0 ]; then say "Press Enter to close." "닫으려면 Enter를 누릅니다."; read -r _; fi
	exit "$1"
}
if ! python3 -c 'import sys; sys.exit(sys.version_info < (3, 8))' > /dev/null 2>&1; then
	say "Python is missing. If a window offers to install developer tools, choose Install, wait, and open this again." \
		"Python이 없습니다. 개발자 도구를 설치하겠느냐는 창이 나오면 \"설치\"를 누르고, 끝나면 이 파일을 다시 엽니다."
	say "Otherwise install it from https://www.python.org/downloads/" "창이 나오지 않으면 https://www.python.org/downloads/ 에서 설치합니다."
	finish 1
fi
if [ ! -f "$here/installer/bb2droid" ] || [ ! -d "$here/release" ]; then
	say "Unzip the whole download first, then open this file in the unzipped folder." \
		"내려받은 파일의 압축을 모두 푼 뒤, 그 폴더 안에서 이 파일을 엽니다."
	finish 1
fi
python3 -I -B "$here/installer/bb2droid" easy --release "$here/release" "$@"
finish $?
