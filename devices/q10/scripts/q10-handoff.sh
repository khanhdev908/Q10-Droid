#!/bin/bash
# Q10 handoff v3: the kernel pets the TrustZone watchdog (no reset/hang after a few minutes).
# The watchdog state must be exported right after a stock pet (tzbuf check MATCH), so the
# steps that need it run in one go just after that pet.
set -e

SSH="$HOME/q10ssh"
STAGE="bb10/loader/loader-stage.sh"
LOADER_CKSUM="413084485:143420"
BUNDLE_CKSUM="643117238:5709656"
PMEM="0xbfefb000"
PARK="0xbff7b000"
D=/var/rootdata/bb2droid
T=/var/tzwdt-state
P=/var/physmem-read
BIDE=tzwdt-state.txt
TZ="bide:$BIDE"

echo "=== Reserve pmem ==="
$SSH '/var/pmem-object reserve bb2droid_trace 80000'
$SSH '/var/pmem-object reserve bb2droid_park 1000'

if ! $SSH "test -x $T"; then
  echo "=== Build + push tzwdt-state ==="
  [ -f bb10/tz-watchdog-state/out/tzwdt-state ] || DEVICE=q10 bb10/tz-watchdog-state/build.sh
  cat bb10/tz-watchdog-state/out/tzwdt-state | $SSH "cat > $T && chmod 755 $T"
fi
if ! $SSH "test -x $P"; then
  echo "=== Push physmem-read ==="
  [ -f bb10/physmem-read/out/physmem-read ] || DEVICE=q10 bb10/physmem-read/build.sh
  cat bb10/physmem-read/out/physmem-read | $SSH "cat > $P && chmod 755 $P"
fi

echo ""
echo "=== tzwdt-state status ==="
$SSH "$T status" || { echo "tzwdt-state status lỗi: gửi output này cho Claude"; exit 1; }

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

left_s() {
  $SSH "$T status" 2>/dev/null | sed -n 's/.* left_s=\([0-9]*\).*/\1/p' | head -1
}

stage() {  # stage <step> [args]: run, fail the script unless rc=0
  local out
  out=$($SSH "sh -s $*" < $STAGE 2>&1) || true
  echo "$out"
  echo "$out" | grep -q "step end name=.* rc=0 " || { echo "!!! bước '$1' không qua: gửi output trên cho Claude"; return 1; }
}

for attempt in 1 2 3; do
  echo ""
  echo "=== Lần $attempt: chờ BB10 pet watchdog (tối đa 8 phút) — CHẠM MÀN Q10 THƯỜNG XUYÊN ==="
  last=""
  while :; do
    L=$(left_s)
    if [ -z "$L" ]; then sleep 2; continue; fi
    if [ -n "$last" ] && [ "$L" -gt "$last" ]; then
      echo "  BB10 vừa pet (còn ${L}s tới lần sau)"; break
    fi
    last=$L
    if [ "$L" -gt 30 ]; then echo "  còn ${L}s..."; sleep 15; else sleep 1; fi
  done

  OUT=$($SSH "$T export $D/$BIDE 16" 2>&1 || true)
  echo "$OUT" | grep -E "RESULT|WARNING"
  if ! echo "$OUT" | grep -q "EXPORTED token=MATCH"; then
    echo "  export chưa MATCH, chờ lần pet sau"; continue
  fi

  stage handoff-check $BUNDLE_CKSUM $PMEM $PARK $TZ left:0 || exit 1
  stage handoff-dry $BUNDLE_CKSUM $PMEM $PARK poll $TZ left:0 || exit 1
  stage handoff-dry $BUNDLE_CKSUM $PMEM $PARK wfe $TZ left:0 || exit 1

  echo ""
  echo "=== Chờ panel BẬT (GPIO 97 = 0x3) ==="
  until $SSH "$P peek 00801614 1 </dev/null" | grep -q '= 0x00000003'; do
    echo "  panel đang TẮT, chạm màn hình Q10 cho sáng..."; sleep 1
  done

  echo ""
  echo "=== HANDOFF THẬT (với trạng thái TZ watchdog) ==="
  $SSH "cat /dev/emmc/sd0 >/dev/null 2>&1 </dev/null & sleep 3; $P peek 00801614 1 </dev/null; exec sh -s handoff $BUNDLE_CKSUM $PMEM $PARK wfe $TZ left:120" < $STAGE
  exit 0
done
echo "!!! 3 lần export đều không MATCH: gửi output cho Claude"
exit 1
