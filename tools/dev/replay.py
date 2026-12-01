#!/usr/bin/env python3
"""Pixel-exact check of a game: replay the same run interpreted and compiled, compare every frame.

    python3 tools/dev/replay.py GAME FRAMES "key@frame+len ..." [jit thresholds, default 0 1500]

GAME is part of a .jar name in the SD card's root or /games, or a full path (1:/dir/game.jar). The first threshold is the reference (0 = interpreter). The game
runs on a virtual clock (33 ms per frame) with its own empty save directory (espjvm/j2me/j2me_replay.h). If
frames differ, the first one is replayed and saved from both runs: tools/dev/out/replay/<game>_<jit>.png.
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "out", "replay")


def run(game, jit, frames, keys, shot=0):
    name = os.path.basename(game).replace(".jar", "")
    log = os.path.join(OUT, f"{name}_{jit}.log")
    open(log, "w").close()
    png = os.path.join(OUT, f"{name}_{jit}.png")
    cmd = [sys.executable, os.path.join(HERE, "..", "console.py"), f"replay {game} {jit} {frames} {shot} {keys}",
           r"until \[replay\] end|Guru Meditation|abort\(\) was|no \.jar matching|usage: " + str(60 + frames // 4), "wait 1"]
    cmd += [f"shot {png}"] if shot else ["replay dump", r"until #REND 30", "jit", "wait 1"]
    subprocess.run(cmd + ["--log", log, "--grep", "NEVER"], capture_output=True)
    raw = open(log, "rb").read().decode("utf8", "replace")
    crc = {}
    for f, s, body in re.findall(r"#R ([0-9a-f]{4}) ([0-9a-f]{4}) ((?: [0-9a-f]{8})+)", raw):
        if sum(map(ord, body)) & 0xFFFF == int(s, 16):
            for k, c in enumerate(body.split()):
                crc[int(f, 16) + k] = c
    if "[replay] end" not in raw:
        print(f"  !! {game} jit {jit}: did not reach frame {frames}", raw[-300:] if "Guru" in raw else "")
    ex = re.findall(r".*xception.*", raw)
    return crc, (re.findall(r"\[jit\] o\w+, methods \d+ \([^)]{0,60}", raw) or ["-"])[-1], ex[:2]


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    game, frames, keys = sys.argv[1], int(sys.argv[2]), sys.argv[3]
    thr = [int(t) for t in sys.argv[4:]] or [0, 1500]
    ref, info, ex = run(game, thr[0], frames, keys)
    print(f"{game}: reference (jit {thr[0]}) {len(ref)} frames, {len(set(ref.values()))} different pictures  {info} {ex or ''}", flush=True)
    worst = 0
    for t in thr[1:]:
        got, info, ex = run(game, t, frames, keys)
        both = sorted(set(ref) & set(got))
        bad = [f for f in both if ref[f] != got[f]]
        print(f"{game}: jit {t}: {len(both) - len(bad)} of {len(both)} frames identical" + (f", first difference at frame {bad[0]}" if bad else "") + f"  {info} {ex or ''}", flush=True)
        if bad:
            worst = 1
            for x in (thr[0], t):
                run(game, x, frames, keys, bad[0])
    sys.exit(worst)
