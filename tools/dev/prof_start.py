#!/usr/bin/env python3
"""Cycle profile of a game's start. usage: prof_start.py <game> [seconds] (then the cprof.py report)"""
import os, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import console
c = console.Console(None, False, None, None)
c.handshake()
c.send("!launch " + sys.argv[1])
for ln in c.lines(10):
    if "GameBoot]" in ln:
        break
del c
subprocess.run([sys.executable, os.path.join(ROOT, "tools/dev/cprof.py"), sys.argv[2] if len(sys.argv) > 2 else "2.5", "--top", "40"])
