#!/usr/bin/env python3
"""Instruction profile of a C++ function: annotate.py <function substring> [min percent] [seconds]
(samples the running board, then prints the disassembly lines that got samples)"""
import os, re, subprocess, sys
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
want = sys.argv[1]
low = float(sys.argv[2]) if len(sys.argv) > 2 else 0.3
secs = sys.argv[3] if len(sys.argv) > 3 else "8"
out = subprocess.run([sys.executable, os.path.join(ROOT, "tools/dev/cprof.py"), secs, "--top", "1", "--lines", want, "--fine"], capture_output=True, text=True).stdout
d = {int(m[2], 16): float(m[1]) for m in re.finditer(r"^\s+([\d.]+)%\s+([0-9a-f]{8})\s+\+", out, re.M)}
if not d:
    sys.exit("no samples in " + want)
od = os.path.expanduser("~/.espressif/tools/riscv32-esp-elf/esp-14.2.0_20251107/riscv32-esp-elf/bin/riscv32-esp-elf-objdump")
dis = subprocess.run([od, "-d", f"--start-address={min(d):#x}", f"--stop-address={max(d) + 4:#x}",
                      os.path.join(ROOT, "boards/JC4880P443C/build/JC4880P443C_FlintJVM.elf")], capture_output=True, text=True).stdout
print("total %.1f%%" % sum(d.values()))
for ln in dis.splitlines():
    m = re.match(r"([0-9a-f]{8}):\s+\S+\s+(.*)", ln)
    if m and d.get(int(m[1], 16), 0) >= low:
        print("%5.2f  %s  %s" % (d[int(m[1], 16)], m[1], m[2][:70]))
