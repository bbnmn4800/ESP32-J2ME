#!/usr/bin/env bash
# Frame rates of the reference scenes in three games (prof level 1), from the console.
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1
OUT=tools/dev/out; mkdir -p $OUT
avg() { grep -a "\[prof\]" "$1" | tail -"$2" | python3 -c "
import sys,re
v=[float(m[1]) for m in re.finditer(r'\[prof\] ([\d.]+) fps', sys.stdin.read())]
print('%5.1f fps avg (%.1f - %.1f)' % (sum(v)/len(v), min(v), max(v)) if v else 'no fps lines')"; }
: > $OUT/tb.log; timeout 120 python3 tools/console.py "prof 1" "launch tower" "wait 22" "tap 5" "wait 6" "tap 5" "wait 8" "tap 5" "wait 20" "shot $OUT/tb.png" --log $OUT/tb.log --grep NEVER >/dev/null 2>&1
echo "Tower Bloxx menu:  $(avg $OUT/tb.log 4)  $(grep -aE 'Guru|xception' $OUT/tb.log | head -1)"
: > $OUT/dr.log; timeout 120 python3 tools/console.py "prof 1" "launch DiamondRush_s40v5" "wait 22" "tap 5" "wait 4" "tap 5" "wait 5" "tap 5" "wait 4" "tap 5" "wait 25" "shot $OUT/dr.png" --log $OUT/dr.log --grep NEVER >/dev/null 2>&1
echo "Diamond Rush:      $(avg $OUT/dr.log 4)  $(grep -aE 'Guru|xception' $OUT/dr.log | head -1)"
tools/dev/race.sh 30 | grep "race fps" | sed 's/race fps:/Asphalt 4 race:   /'
