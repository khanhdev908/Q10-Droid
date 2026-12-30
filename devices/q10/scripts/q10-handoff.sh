#!/bin/bash
# Q10 handoff v2: kernel pets the TrustZone watchdog (no more reset/hang after a few minutes).
set -e

SSH="$HOME/q10ssh"
STAGE="bb10/loader/loader-stage.sh"
LOADER_CKSUM="413084485:143420"
BUNDLE_CKSUM="643117238:5709656"
PMEM="0xbfefb000"
PARK="0xbff7b000"
D=/var/rootdata/bb2droid
T=/var/tzwdt-state
BIDE=tzwdt-state.txt

echo "=== Reserve pmem ==="
$SSH '/var/pmem-object reserve bb2droid_trace 80000'
$SSH '/var/pmem-object reserve bb2droid_park 1000'

if ! $SSH "test -x $T"; then
  echo "=== Build + push tzwdt-state ==="
  [ -f bb10/tz-watchdog-state/out/tzwdt-state ] || DEVICE=q10 bb10/tz-watchdog-state/build.sh
  cat bb10/tz-watchdog-state/out/tzwdt-state | $SSH "cat > $T && chmod 755 $T"
fi

echo ""
echo "=== tzwdt-state status ==="
$SSH "$T status" || { echo "tzwdt-state status lỗi: gửi output này cho Claude"; exit 1; }
$SSH "$T export $D/$BIDE 16"

for step in prep:$LOADER_CKSUM info dry mmucycle1 dry-mmucycle mmucycle2 mmucycle3 mmucycle4 mmucycle5; do
  name="${step%%:*}"
  arg="${step#*:}"
  echo ""
  echo "=== $name ==="
  if [ "$name" = "prep" ]; then
    $SSH "sh -s $name $arg" < $STAGE
  else
    $SSH "sh -s $name" < $STAGE
  fi
done

for mode in poll wfe; do
  echo ""
  if [ "$mode" = "poll" ]; then
    echo "=== handoff-check ==="
    $SSH "sh -s handoff-check $BUNDLE_CKSUM $PMEM $PARK bide:$BIDE left:0" < $STAGE
  fi
  echo ""
  echo "=== handoff-dry $mode ==="
  $SSH "sh -s handoff-dry $BUNDLE_CKSUM $PMEM $PARK $mode bide:$BIDE left:0" < $STAGE
done

echo ""
echo "=== ALL DRY RUNS PASSED ==="

P=/var/physmem-read
if ! $SSH "test -x $P"; then
  echo "=== Push physmem-read ==="
  [ -f bb10/physmem-read/out/physmem-read ] || DEVICE=q10 bb10/physmem-read/build.sh
  cat bb10/physmem-read/out/physmem-read | $SSH "cat > $P && chmod 755 $P"
fi

left_s() {
  $SSH "$T status" 2>/dev/null | sed -n 's/.* left_s=\([0-9]*\).*/\1/p' | head -1
}

echo ""
echo "=== Chờ BB10 pet watchdog lần kế tiếp (tối đa 8 phút) — GIỮ MÀN Q10 SÁNG (chạm thường xuyên) ==="
while :; do
  L=$(left_s)
  [ -n "$L" ] || { echo "  không đọc được left_s, thử lại..."; sleep 5; continue; }
  if [ "$L" -ge 400 ]; then
    echo "  vừa pet xong (còn ${L}s tới lần pet sau) -> handoff ngay"
    break
  fi
  echo "  còn ${L}s tới lần pet kế tiếp... (chạm màn cho sáng)"
  if [ "$L" -gt 20 ]; then sleep 10; else sleep 2; fi
done

$SSH "$T export $D/$BIDE 16"

echo ""
echo "=== Chờ panel BẬT (GPIO 97 = 0x3) ==="
until $SSH "$P peek 00801614 1 </dev/null" | grep -q '= 0x00000003'; do
  echo "  panel đang TẮT, chạm màn hình Q10 cho sáng..."; sleep 1
done
echo "  panel đang BẬT."

echo ""
echo "=== HANDOFF THẬT (với trạng thái TZ watchdog) ==="
$SSH "$P peek 00801614 1 </dev/null; cat /dev/emmc/sd0 >/dev/null 2>&1 </dev/null & sleep 3; $P peek 00801614 1 </dev/null; exec sh -s handoff $BUNDLE_CKSUM $PMEM $PARK wfe bide:$BIDE left:300" < $STAGE
