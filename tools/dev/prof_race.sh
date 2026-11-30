#!/usr/bin/env bash
# Cycle profile of the Asphalt race. usage: prof_race.sh [seconds] [cprof.py options]
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1
timeout 200 python3 tools/console.py "prof 1" "launch asphalt" "wait 25" "seq down w800 fire" "wait 12" "tap 5" "wait 8" "tap 5" "wait 25" "hold 2 40000" "wait 14" --grep "Guru" 
python3 tools/dev/cprof.py "$@"
