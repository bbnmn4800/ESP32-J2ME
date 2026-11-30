#!/usr/bin/env bash
# Cycle profile of one macro benchmark test: prof_bench.sh <test> [cprof.py options]
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1
T=$1; shift
timeout 60 python3 tools/console.py "run /lib/midp.jar j2me/Bench2 1500 $T" "until looping|Guru 30" "wait 3" --grep "Guru"
python3 tools/dev/cprof.py 5 "$@"
