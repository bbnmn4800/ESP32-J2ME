#!/usr/bin/env bash
# Long run of three games; prints frame rates, memory and anything that looks like a crash.
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1
OUT=tools/dev/out; mkdir -p $OUT
tools/dev/race.sh "${1:-300}"
: > $OUT/soak_tb.log
timeout 400 python3 tools/console.py "prof 1" "launch tower" "wait 14" "tap 5" "wait 6" "tap 5" "wait 8" "tap 5" "wait 10" "mem" "wait 120" "jit" "mem" "vmstat" "wait 1" --log $OUT/soak_tb.log --grep NEVER > /dev/null 2>&1
echo "Tower Bloxx:"; grep -aE "Guru|MEPC|xception|\[mem\]|\[jit\]|gc " $OUT/soak_tb.log | tail -5
: > $OUT/soak_dr.log
timeout 400 python3 tools/console.py "prof 1" "launch DiamondRush_s40v5" "wait 22" "tap 5" "wait 4" "tap 5" "wait 5" "tap 5" "wait 4" "tap 5" "mem" "wait 120" "jit" "mem" "vmstat" "wait 1" --log $OUT/soak_dr.log --grep NEVER > /dev/null 2>&1
echo "Diamond Rush:"; grep -aE "Guru|MEPC|xception|\[mem\]|\[jit\]|gc " $OUT/soak_dr.log | tail -5
