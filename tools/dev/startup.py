#!/usr/bin/env python3
"""Timeline of a game's start: prints every console line with the seconds since `launch`. usage: startup.py <game> [seconds]"""
import os, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import console
c = console.Console(None, False, None, None)
c.handshake()
c.send("!prof 1")
c.send("!launch " + sys.argv[1])
t0 = time.time()
for ln in c.lines(float(sys.argv[2]) if len(sys.argv) > 2 else 25):
    print("%6.2f  %s" % (time.time() - t0, ln[:150]))
