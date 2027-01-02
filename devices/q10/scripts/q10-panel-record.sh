#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
#
# Records how BB10 sets the brightness of this Q10's AMOLED. Only reads: BB10's display library keeps the panel
# values of the moment in the shared memory /dev/shmem/capella_panel. Every panel has its own gamma tables.
# Run on the host with the Q10 in BB10 (Wi-Fi on, screen on, automatic brightness off) and move the brightness
# slider slowly from the lowest to the highest position while it runs:
#
#   bash devices/q10/scripts/q10-panel-record.sh [seconds]        (default 40)
#
# Writes local/q10-panel.txt. One line per new state: nits, F8 duty (per thousand), gamma table FA, and C1 when it changes.
# Environment: BB2DROID_SSH (default ~/q10ssh).
set -euo pipefail
cd "$(dirname "$0")/../../.."
SSH=${BB2DROID_SSH:-$HOME/q10ssh}
SECONDS_=${1:-40}
SHM=/dev/shmem/capella_panel

die() { echo "LỖI: $*" >&2; exit 1; }
[[ $SECONDS_ =~ ^[0-9]+$ ]] || die "số giây không hợp lệ: $SECONDS_"
[ -x "$SSH" ] || die "không có $SSH"
size=$("$SSH" "cksum < $SHM" < /dev/null | awk "{print \$2}" | tr -d " \r\n") || die "không đọc được $SHM. Máy phải đang ở BB10, bật Wi-Fi và sáng màn hình"
[[ $size =~ ^[0-9]+$ ]] && [ "$size" -ge 89 ] || die "$SHM có kích thước lạ: '$size'"
mkdir -p local
echo "Trong $SECONDS_ giây tới: kéo thanh độ sáng của BB10 THẬT CHẬM từ thấp nhất lên cao nhất, dừng ở mức cao nhất vài giây."
"$SSH" "i=0; while [ \$i -lt $SECONDS_ ]; do cat $SHM; /usr/bin/sleep 1 2>/dev/null || sleep 1; i=\$((i+1)); done" < /dev/null | python3 -c '
import struct, sys
size = int(sys.argv[1])
seen, old_c1, top = set(), None, 0
with open(sys.argv[2], "w") as out:
    while True:
        b = sys.stdin.buffer.read(size)
        if len(b) < size:
            break
        d = b[12:]                                     # after the lock and the size
        level, duty = struct.unpack_from("<I", d, 16)[0], struct.unpack_from("<I", d, 73)[0]
        fa, c1 = d[20:45], d[45:73]
        top = max(top, level)
        if (level, duty, fa, c1) in seen:
            continue
        seen.add((level, duty, fa, c1))
        line = "%6.1f nit  %4d  %s" % (level / 20.0, duty, fa.hex())
        if c1 != old_c1:
            line += "  c1 " + c1.hex()
            old_c1 = c1
        print(line, flush=True)
        print(line, file=out)
print("Xong: %d mức, cao nhất %.0f nit. Đã ghi %s" % (len(seen), top / 20.0, sys.argv[2]))
sys.exit(0 if seen else 1)
' "$size" local/q10-panel.txt || die "không ghi được mức nào"
