#!/usr/bin/env bash
# Sega Rally 3D for a long time, with steering: crashes, memory, cost of a frame. usage: rally_soak.sh [minutes]
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1
OUT=tools/dev/out; mkdir -p $OUT; : > $OUT/rsoak.log
G=1:/glu_segarally3d_nokia_n95_de_en_es_fr_it_v1_0_5_full/glu_segarally3d_nokia_n95_de_en_es_fr_it_v1_0_5_full.jar
S=(); N=$((${1:-4} * 3))
for i in $(seq 1 $N); do S+=("seq 6:500 w300 4:300 w400 6:700 2:500 4:500 6:300 w500 6:600 w200 4:400 6:500 2:300 6:400" "wait 20" "m3g" "mem" "shot $OUT/rs_$((i % 12)).png"); done
python3 tools/console.py "prof 1" "launch $G" "wait 18" "tap 5" "wait 5" "tap R" "wait 8" "tap 5" "wait 10" "tap 5" "wait 5" "tap 5" "wait 4" \
    "tap 5" "wait 4" "tap 5" "wait 8" "m3g" "${S[@]}" "wait 1" --log $OUT/rsoak.log --grep NEVER >/dev/null 2>&1
grep -aE "Guru|MEPC|xception|stall" $OUT/rsoak.log | head -5
grep -a "\[m3g\]" $OUT/rsoak.log | sed 's/.*frames/frames/' | cut -c1-150
grep -a "\[mem\]" $OUT/rsoak.log | sed -n '1p;$p'
grep -a "\[prof\]" $OUT/rsoak.log | awk '{print $2}' | sort -n | awk '{a[NR]=$1; s+=$1} END {print "fps min " a[1] " median " a[int(NR/2)] " (" NR " windows)"}'
