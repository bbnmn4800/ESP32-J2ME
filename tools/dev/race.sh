#!/usr/bin/env bash
# Asphalt 4 from the console: menu -> instant race -> hold the accelerator. usage: race.sh [seconds] [prof level]
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1
OUT=tools/dev/out; mkdir -p $OUT; : > $OUT/race.log
SEC=${1:-30}
timeout $((SEC + 150)) python3 tools/console.py "prof ${2:-1}" "launch asphalt" "wait 25" "seq down w800 fire" "wait 12" "tap 5" "wait 8" "tap 5" "wait 25" \
    "hold 2 $((SEC * 1000))" "until Guru|assert|abort $SEC" "shot $OUT/race.png" "jit" "mem" "vmstat" "wait 1" --log $OUT/race.log --grep "NEVER" 2>&1 | grep -v "timeout waiting"
grep -aE "Guru|MEPC|assert" $OUT/race.log | head -4
grep -a "xception" $OUT/race.log | head -3
# average over the race = the prof lines after the accelerator went down (one every ~3 s)
grep -a "\[prof\]" $OUT/race.log | tail -$((SEC / 3 - 1)) | python3 -c "
import sys,re
v=[float(m[1]) for m in re.finditer(r'\[prof\] ([\d.]+) fps', sys.stdin.read())]
print('race fps: avg %.1f  min %.1f  max %.1f  (%d windows)' % (sum(v)/len(v), min(v), max(v), len(v)) if v else 'no fps lines')"
grep -aE "^\[jit\]|^\[mem\]" $OUT/race.log | tail -2
