#!/usr/bin/env bash
# The 3D reference scene: the first race of Sega Rally 3D (if it is on the card). usage: rally.sh [seconds]
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1
OUT=tools/dev/out; mkdir -p $OUT; : > $OUT/rally.log
G=1:/glu_segarally3d_nokia_n95_de_en_es_fr_it_v1_0_5_full/glu_segarally3d_nokia_n95_de_en_es_fr_it_v1_0_5_full.jar
timeout $((${1:-20} + 140)) python3 tools/console.py "prof 1" "launch $G" "wait 18" "tap 5" "wait 5" "tap R" "wait 8" "tap 5" "wait 10" "tap 5" "wait 5" "tap 5" "wait 4" \
    "tap 5" "wait 4" "tap 5" "wait 12" "m3g" "wait 1" "seq 2:900 4:150 2:900 6:200 2:900 4:150 2:900 6:200 2:900" "wait ${1:-20}" "m3g" "shot $OUT/rally.png" "wait 1" \
    --log $OUT/rally.log --grep NEVER 2>&1 | grep -v "timeout waiting" | grep -v screenshot
grep -aE "Guru|MEPC|xception" $OUT/rally.log | head -3
grep -a "\[m3g\]" $OUT/rally.log | tail -1
grep -a "\[prof\]" $OUT/rally.log | tail -4 | awk '{print $2}' | tr '\n' ' '; echo fps
