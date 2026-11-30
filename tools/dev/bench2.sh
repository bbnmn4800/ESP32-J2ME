#!/usr/bin/env bash
# Macro benchmark. usage: bench2.sh [jit threshold, 0 = interpreter]
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1
timeout 300 python3 tools/console.py "run /lib/midp.jar j2me/Bench2 $1" "until \[bench2\] done|Guru 250" "jit" "wait 0.5" --grep "bench2\]|Guru|MEPC|xception|\[jit" | grep -v "done\|start"
