#!/usr/bin/env python3
"""JVM conformance check: run the same classes on the PC's JDK and on the board, compare the output.

    python3 tools/conform/run.py            build, reference run, board run, report differences
    python3 tools/conform/run.py --pc       build + reference run only (tools/conform/out/expected.txt)
    python3 tools/conform/run.py --board    board run + compare only
    ... --stress=N                          collect garbage every N allocations during the run
    ... --parts                             run it in 8 slices (restart between them)
    ... --jit=N                             compile methods after N calls / loop iterations (0 = interpreter only)

The test jar is files/test/conform.jar, part of the flashed storage image: after editing a test,
rebuild and flash first (./build.sh runs mkjar.sh). Exit code 0 = no difference.
"""
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
OUT = os.path.join(HERE, "out")
JAVA = next((c for c in (os.environ.get("JAVA_HOME", "/none") + "/bin/java",
                         os.path.expanduser("~/.minecraft/runtime/java-runtime-delta/linux/java-runtime-delta/bin/java"))
             if os.path.exists(c)), "java")


def parse(text):
    vals, order = {}, []
    for m in re.finditer(r"^\[conf\] (\S+) (.*)$", text, re.M):
        if m[1] != "group":
            vals[m[1]] = m[2].rstrip("\r")
            order.append(m[1])
    return vals, order


def pc():
    subprocess.check_call(["bash", os.path.join(HERE, "mkjar.sh")])
    r = subprocess.run([JAVA, "-Xss512k", "-cp", os.path.join(ROOT, "files/test/conform.jar"), "conf.Conform"],
                       capture_output=True, text=True, timeout=300)
    open(os.path.join(OUT, "expected.txt"), "w").write(r.stdout)
    vals, order = parse(r.stdout)
    print(f"reference: {len(order)} results")
    if "[conf] end" not in r.stdout:
        print("  !! DID NOT FINISH\n" + r.stdout[-500:] + r.stderr[-1500:])
    for k in order:
        if ".THREW" in k or ".LOAD" in k or "STUCK" in k:
            print("  reference problem:", k, vals[k])


def board(timeout, stress=0, jit="", parts=0):
    if parts:
        text = ""
        for i in range(parts):
            one(timeout, stress, jit or "1500", f"conf/Part{i}")
            text += open(os.path.join(OUT, "actual.txt")).read() + "\n"
        open(os.path.join(OUT, "actual.txt"), "w").write(text)
    else:
        one(timeout, stress, jit or ("1500" if stress else ""), "conf/Conform")


def one(timeout, stress, jit, cls):
    log = os.path.join(OUT, "board.log")
    open(log, "wb").close()
    t0 = time.time()
    subprocess.run([sys.executable, os.path.join(ROOT, "tools/console.py"), f"run /test/conform.jar {cls} {jit}{':%d' % stress if stress else ''}".strip(),
                    rf"until \[conf\] end|Guru Meditation|abort\(\) was called {timeout}", "jit", "wait 1", "--log", log, "--grep", "NEVER_MATCHES"])
    raw = open(log, "rb").read().decode("utf-8", "replace")
    i = raw.find("[conf] start")
    raw = raw[i:] if i >= 0 else raw
    open(os.path.join(OUT, "actual.txt"), "w").write(raw)
    m = re.findall(r"\[jit\] (?:on|off), .*", open(log, "rb").read().decode("utf-8", "replace"))
    print(f"{cls}: {time.time() - t0:.0f} s  {m[-1].strip() if m else ''}")
    if "[conf] end" not in raw:
        print("  !! DID NOT FINISH; last lines:\n    " + "\n    ".join(raw.splitlines()[-14:]))
        for ln in raw.splitlines():
            if re.search(r"Guru|MEPC|abort|Stack|\[conf\] group", ln):
                tail = ln
                if not ln.startswith("[conf]"):
                    print("  ", ln[:150])


def compare():
    exp, order = parse(open(os.path.join(OUT, "expected.txt")).read())
    act, aord = parse(open(os.path.join(OUT, "actual.txt")).read())
    bad = [k for k in order if act.get(k) != exp[k]]
    missing = [k for k in bad if k not in act]
    extra = [k for k in aord if k not in exp]
    for k in bad:
        if k in act:
            print(f"DIFF {k}\n   want {exp[k]}\n   got  {act[k]}")
    if missing:
        print(f"MISSING {len(missing)}: " + " ".join(missing[:8]) + (" ..." if len(missing) > 8 else ""))
    for k in extra:
        print(f"EXTRA {k} {act[k]}")
    print(f"=== {len(order) - len(bad)} of {len(order)} results match")
    return len(bad) + len(extra)


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    if "--board" not in sys.argv[1:]:
        pc()
    if "--pc" not in sys.argv[1:]:
        n = next((int(a.split("=")[1]) for a in sys.argv if a.startswith("--stress=")), 0)
        jit = next((a.split("=")[1] for a in sys.argv if a.startswith("--jit=")), "")
        board(400 if n else 150, n, jit, 8 if "--parts" in sys.argv else 0)
        sys.exit(1 if compare() else 0)
