#!/usr/bin/env python3
"""Drive the J2ME player from the PC over the USB serial console (no touching the board).

Runs a list of STEPS in order and prints the device log meanwhile:

    python3 tools/console.py "launch asphalt" "wait 25" "seq 5 w1500 5" "until prof 60" "shot /tmp/a.png"

Steps:
    wait N              read the log for N seconds
    until REGEX [N]     read until a log line matches REGEX (timeout N s, default 60)
    shot FILE.png       take a screenshot of the game screen (240x320) and save it as PNG
    sleep N             wait N seconds without printing
    anything else       sent as a console command: "launch asphalt" -> "!launch asphalt"
                        (see "help": launch, menu, bench, tap, hold, seq, prof, dump, mem)

Options:
    --port DEV          serial port (default: first /dev/ttyACM*)
    --all               also print the noisy lines (flush/paint counters, touch, key delivery)
    --grep REGEX        only print log lines matching REGEX
    --log FILE          append the raw log to FILE

The board restarts when a game is launched; the tool reconnects by itself.
"""
import argparse
import base64
import glob
import re
import struct
import sys
import time
import zlib

import serial

NOISE = re.compile(r"^(flush #|paint #|\[deliver k=|\[TOUCH |\s{3}\S|\*  |w  |E  )")


class Console:
    def __init__(self, port, show_all, grep, logfile):
        self.port_arg = port
        self.ser = None
        self.buf = b""
        self.show_all = show_all
        self.grep = re.compile(grep) if grep else None
        self.log = open(logfile, "ab") if logfile else None

    def _port(self):
        if self.port_arg:
            return self.port_arg
        ports = sorted(glob.glob("/dev/ttyACM*"))
        return ports[0] if ports else None

    def _ensure(self, deadline):
        while self.ser is None and time.time() < deadline:
            p = self._port()
            if p:
                try:
                    self.ser = serial.Serial(p, 115200, timeout=0.1)
                    return True
                except Exception:
                    pass
            time.sleep(0.1)
        return self.ser is not None

    def handshake(self, timeout=20):
        """Wait until the board's console answers (it ignores input while booting)."""
        end = time.time() + timeout
        while time.time() < end:
            self.send("!help", quiet=True)
            for line in self.lines(2):
                if line.startswith("[console]"):
                    return True
        print("!! board console not answering", file=sys.stderr)
        return False

    def send(self, line, quiet=False):
        deadline = time.time() + 15
        while time.time() < deadline:
            if not self._ensure(deadline):
                break
            try:
                self.ser.write((line + "\n").encode())
                self.ser.flush()
                return True
            except Exception:
                self._drop()
        print("!! could not send:", line, file=sys.stderr)
        return False

    def _drop(self):
        try:
            if self.ser:
                self.ser.close()
        except Exception:
            pass
        self.ser = None

    def lines(self, seconds):
        """Yield complete log lines for `seconds` (reconnecting across board restarts)."""
        end = time.time() + seconds
        while time.time() < end:
            if not self._ensure(end):
                return
            try:
                chunk = self.ser.read(4096)
            except Exception:
                self._drop()
                time.sleep(0.2)
                continue
            if not chunk:
                continue
            if self.log:
                self.log.write(chunk)
                self.log.flush()
            self.buf += chunk
            while b"\n" in self.buf:
                raw, self.buf = self.buf.split(b"\n", 1)
                yield raw.decode("utf-8", "replace").rstrip("\r")

    def show(self, line):
        if line.startswith("#S ") or line.startswith("#SHOT"):
            return
        if not self.show_all and NOISE.match(line):
            return
        if self.grep and not self.grep.search(line):
            return
        print(line, flush=True)

    def wait(self, seconds):
        for line in self.lines(seconds):
            self.show(line)

    def until(self, regex, seconds):
        r = re.compile(regex)
        for line in self.lines(seconds):
            self.show(line)
            if r.search(line):
                return True
        print(f"!! timeout waiting for /{regex}/", file=sys.stderr)
        return False

    def shot(self, path, tries=3):
        for _ in range(tries):
            self.send("!shot")
            w = h = n = None
            parts = {}
            for line in self.lines(20):
                m = re.match(r"#SHOT (\d+) (\d+) (\d+) (\d+)", line)
                if m:
                    w, h, n, native = map(int, m.groups())
                    parts = {}
                    continue
                if line.startswith("#S ") and w:
                    try:
                        _, seq, ck, data = line.split(" ", 3)
                        b = base64.b64decode(data)
                        if sum(b) & 0xFFFF == int(ck):
                            parts[int(seq)] = b
                    except Exception:
                        pass
                    continue
                if line.startswith("#SHOTEND") and w:
                    break
                self.show(line)
            if w and n and len(parts) * 96 >= n - 95:
                raw = b"".join(parts.get(i, b"\0" * 96) for i in range((n + 95) // 96))[:n]
                missing = (n + 95) // 96 - len(parts)
                write_png(path, w, h, raw, native)
                print(f"[console.py] screenshot {w}x{h} -> {path}" + (f" ({missing} lines lost)" if missing else ""))
                return True
        print("!! screenshot failed", file=sys.stderr)
        return False


def write_png(path, w, h, raw, native):
    """raw: RGB565 little-endian (native) or BGR565 big-endian, see espjvm/j2me/pix565.h."""
    rows = []
    for y in range(h):
        row = bytearray(b"\0")
        for x in range(w):
            i = 2 * (y * w + x)
            v = (raw[i + 1] << 8) | raw[i] if native else (raw[i] << 8) | raw[i + 1]
            b5, g6, r5 = v >> 11, (v >> 5) & 63, v & 31
            if native:
                r5, b5 = b5, r5
            row += bytes(((r5 << 3) | (r5 >> 2), (g6 << 2) | (g6 >> 4), (b5 << 3) | (b5 >> 2)))
        rows.append(bytes(row))

    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(b"".join(rows), 6)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("steps", nargs="*")
    ap.add_argument("--port")
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--grep")
    ap.add_argument("--log")
    a = ap.parse_args()
    c = Console(a.port, a.all, a.grep, a.log)
    synced = False
    for step in a.steps or ["help", "wait 2"]:
        words = step.split()
        if not words:
            continue
        op = words[0]
        if op == "wait":
            c.wait(float(words[1]))
        elif op == "sleep":
            time.sleep(float(words[1]))
        elif op == "until":
            if len(words) > 2 and re.fullmatch(r"[\d.]+", words[-1]):
                regex, secs = " ".join(words[1:-1]), float(words[-1])
            else:
                regex, secs = " ".join(words[1:]), 60.0
            c.until(regex, secs)
        elif op == "shot":
            c.shot(words[1] if len(words) > 1 else "shot.png")
        else:
            if not synced:
                synced = c.handshake()
            line = step if step.startswith("!") else "!" + step
            c.send(line)
            c.wait(0.3)


if __name__ == "__main__":
    main()
