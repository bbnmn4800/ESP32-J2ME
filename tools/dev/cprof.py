#!/usr/bin/env python3
"""Cycle profile of whatever the board is running: samples the program counter of both cores and attributes
the samples to C++ functions (ELF) and JIT-compiled Java methods.

    python3 tools/dev/cprof.py [seconds] [--top N] [--lines FUNC]

--lines FUNC also lists the hottest addresses (16-byte buckets) inside the function / method matching FUNC.
--callers FUNC lists who called it (from the return address and the code addresses on the stack: the first
entries are reliable, later ones may be stale stack contents).
"""
import bisect
import collections
import os
import re
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import console  # noqa: E402

ELF = os.path.join(ROOT, "boards/JC4880P443C/build/JC4880P443C_FlintJVM.elf")
NM = os.path.expanduser("~/.espressif/tools/riscv32-esp-elf/esp-14.2.0_20251107/riscv32-esp-elf/bin/riscv32-esp-elf-nm")
ROM = os.path.expanduser("~/.espressif/tools/esp-rom-elfs/20241011/esp32p4_rev0_rom.elf")


def symbols():
    syms = []
    for elf in (ELF, ROM):
        if not os.path.exists(elf):
            continue
        for ln in subprocess.run([NM, "-C", "-S", elf], capture_output=True, text=True).stdout.splitlines():
            m = re.match(r"([0-9a-f]{8}) ([0-9a-f]{8}) [tTwWiI] (.*)", ln)
            if m:
                syms.append((int(m[1], 16), int(m[1], 16) + int(m[2], 16), m[3]))
    return syms


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    secs = float(args[0]) if args else 6
    top = int(sys.argv[sys.argv.index("--top") + 1]) if "--top" in sys.argv else 32
    callers = sys.argv[sys.argv.index("--callers") + 1] if "--callers" in sys.argv else None
    want = sys.argv[sys.argv.index("--lines") + 1] if "--lines" in sys.argv else None
    c = console.Console(None, False, None, None)
    c.handshake()
    c.send("!cprof start")
    for _ in c.lines(secs):
        pass
    c.send("!cprof stop")
    for _ in c.lines(0.5):
        pass
    syms = symbols()
    c.send("!jit map")
    end = time.time() + 6
    for ln in c.lines(6):
        m = re.match(r"\[jitmap\] (\w{8}) (\w{8}) (.*)", ln)
        if m:
            syms.append((int(m[1], 16), int(m[2], 16), "JIT " + m[3]))
        if ln.startswith("[jit] "):
            print(ln)
            break
    samples = {0: [], 1: []}
    c.send("!cprof dump")
    for ln in c.lines(60):
        m = re.match(r"#P([01]) ([0-9a-f]+)$", ln)
        if m:
            h = m[2]
            samples[int(m[1])] += [int(h[i:i + 8], 16) for i in range(0, len(h) - 7, 8)]
        if ln.startswith("#PEND"):
            break
    syms.sort()
    starts = [s[0] for s in syms]
    total = collections.Counter()
    hits = collections.defaultdict(collections.Counter)
    busy = 0
    percore = {0: collections.Counter(), 1: collections.Counter()}
    chains = collections.Counter()

    def find(a):
        k = bisect.bisect_right(starts, a) - 1
        while k >= 0 and starts[k] > a - 0x20000:
            if syms[k][0] <= a < syms[k][1]:
                return syms[k][2]
            k -= 1
        return None

    for core in (0, 1):
        n = 0
        rec = [samples[core][i:i + 8] for i in range(0, len(samples[core]) - 7, 8)]
        samples[core] = rec
        for r in rec:
            pc = r[0]
            k = bisect.bisect_right(starts, pc) - 1
            name = "? %08x" % (pc & ~0xFFF)
            while k >= 0 and starts[k] > pc - 0x20000:
                if syms[k][0] <= pc < syms[k][1]:
                    name = syms[k][2]
                    break
                k -= 1
            if re.search(r"esp_cpu_wait_for_intr|prvIdleTask|vApplicationIdleHook|esp_vApplicationIdleHook|rv_utils_wait_for_intr", name):
                total["(idle)"] += 1
                continue
            n += 1
            if callers and callers in name:
                names = []
                for a in r[1:]:
                    f = find(a - 2) if a else None
                    f = f or ("ram %05x" % (a >> 12) if a else None)
                    if f and (not names or names[-1] != f):
                        names.append(f[:46])
                chains[" < ".join(x for x in names if callers not in x)] += 1
            total[name] += 1
            percore[core][name] += 1
            hits[name][pc & ~(1 if "--fine" in sys.argv else 15)] += 1
        busy += n
        print(f"core {core}: {len(samples[core])} samples, {100 * n / max(1, len(samples[core])):.0f}% busy")
    groups = collections.Counter()
    for k, v in total.items():
        if k == "(idle)":
            continue
        groups["JIT code" if k.startswith("JIT ") else "jit stubs" if k.startswith("flint_jit") else "other"] += v
    jit_unknown = sum(v for k, v in total.items() if k.startswith("? 4ff"))
    print(f"of the busy time: JIT-compiled Java {100 * groups['JIT code'] / max(1, busy):.1f}%, jit stubs (unnamed RAM code) {100 * jit_unknown / max(1, busy):.1f}%")
    print("  core0   core1   (% of that core's time)")
    for name, v in total.most_common(top + 1):
        if name != "(idle)":
            a, b = (100 * percore[c][name] / max(1, len(samples[c])) for c in (0, 1))
            print(f"{a:6.2f}% {b:6.2f}%  {name[:140]}")
    if callers:
        print(f"--- callers of {callers}")
        for ch, v in chains.most_common(16):
            print(f"   {100 * v / max(1, busy):5.2f}%  {ch}")
    if want:
        for name in hits:
            if want in name:
                print("---", name)
                base = next(s[0] for s in syms if s[2] == name)
                rows = sorted(hits[name].items()) if "--fine" in sys.argv else hits[name].most_common(14)
                for pc, v in rows:
                    print(f"   {100 * v / max(1, busy):5.2f}%  {pc:08x}  +0x{pc - base:x}")


if __name__ == "__main__":
    main()
