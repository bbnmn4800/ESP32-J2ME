#!/usr/bin/env python3
"""Disassemble the JIT code of a method: jitdis.py <substring of class.method(desc)>"""
import os
import re
import subprocess
import sys
import tempfile
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import console  # noqa: E402
OD = os.path.expanduser("~/.espressif/tools/riscv32-esp-elf/esp-14.2.0_20251107/riscv32-esp-elf/bin/riscv32-esp-elf-objdump")
c = console.Console(None, False, None, None)
c.handshake()
c.send("!jit code " + sys.argv[1])
base, data = None, b""
for ln in c.lines(15):
    m = re.match(r"#J ([0-9a-f]{8}) ([0-9a-f]+)$", ln)
    if m:
        base = base or int(m[1], 16)
        data += b"".join(int(m[2][i:i + 8], 16).to_bytes(4, "little") for i in range(0, len(m[2]), 8))
    if ln.startswith("#JEND"):
        break
if not data:
    sys.exit("no such compiled method")
with tempfile.NamedTemporaryFile(suffix=".bin") as f:
    f.write(data)
    f.flush()
    out = subprocess.run([OD, "-D", "-b", "binary", "-m", "riscv:rv32", "-M", "no-aliases" if "--raw" in sys.argv else "numeric" if "--num" in sys.argv else "", f"--adjust-vma={base:#x}", f.name], capture_output=True, text=True).stdout
print("\n".join(out.splitlines()[7:]))
