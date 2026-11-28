#!/usr/bin/env python3
"""Raw serial controller for the FlintESPJVM Diamond Rush port.

Forwards every keystroke immediately to the device (no line buffering, no menu
interception) and prints whatever the device sends back. Use this instead of
`idf.py monitor` (which eats keys with its Ctrl-T menu) to play / verify input.

  Run:   python3 tools/play.py [/dev/ttyACMx]
  Quit:  Ctrl-]

Close any other monitor first — the port is exclusive.
"""
import sys, threading, termios, tty, select

# This firmware does ALL serial I/O (logs AND key input) over the native USB-Serial-JTAG,
# i.e. /dev/ttyACM*. Use the SAME port you see the game logs on. Override with: play.py <port>
PORT = sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyACM0"
BAUD = 115200

try:
    import serial  # pyserial (ships with esptool)
except ImportError:
    sys.exit("pyserial not found: pip install pyserial  (or: python3 -m pip install pyserial)")

ser = serial.Serial(PORT, BAUD, timeout=0.05)


def write_key(ch):
    """Forward one logical Nokia keypad key to the device."""
    ser.write(ch.encode("ascii"))


def read_escape_sequence(first):
    seq = first
    while select.select([sys.stdin], [], [], 0.01)[0] and len(seq) < 8:
        seq += sys.stdin.read(1)
    return seq


ESCAPE_KEY_MAP = {
    "\x1b[A": "2",  # arrow up
    "\x1b[D": "4",  # arrow left
    "\x1b[C": "6",  # arrow right
    "\x1b[B": "8",  # arrow down
}

KEY_MAP = {
    "w": "2", "W": "2",
    "a": "4", "A": "4",
    "s": "8", "S": "8",
    "d": "6", "D": "6",
    "e": "5", "E": "5",
    " ": "5",
    ",": "*",        # some keypad layouts send comma instead of decimal point
    "\r": "5",
    "\n": "5",
}


def reader():
    while True:
        try:
            d = ser.read(512)
        except Exception:
            break
        if d:
            sys.stdout.write(d.decode("utf-8", "replace"))
            sys.stdout.flush()


threading.Thread(target=reader, daemon=True).start()

sys.stdout.write("\r\n[play.py] connected to %s. Type to play; Ctrl-] to quit.\r\n" % PORT)
sys.stdout.flush()

fd = sys.stdin.fileno()
old = termios.tcgetattr(fd)
try:
    tty.setraw(fd)
    while True:
        if select.select([sys.stdin], [], [], 0.1)[0]:
            c = sys.stdin.read(1)
            if c == "\x1d":          # Ctrl-]  -> quit
                break
            if c == "\x1b":
                write_key(ESCAPE_KEY_MAP.get(read_escape_sequence(c), ""))
                continue
            out = KEY_MAP.get(c, c)
            if out and (out in "0123456789*#." or out in "24685"):
                write_key(out)
finally:
    termios.tcsetattr(fd, termios.TCSADRAIN, old)
    ser.close()
    print("\r\n[play.py] bye")
