#!/usr/bin/env python3
"""Reset the board and print what it says. usage: bootlog.py [seconds] [head|tail bytes]"""
import serial, sys, time
sec = float(sys.argv[1]) if len(sys.argv) > 1 else 8
n = int(sys.argv[2]) if len(sys.argv) > 2 else 6000
s = serial.Serial()
s.port = '/dev/ttyACM0'; s.baudrate = 115200; s.timeout = 0.2
s.dtr = False; s.rts = True; s.open(); time.sleep(0.2); s.rts = False
t = time.time(); b = b''
while time.time() - t < sec: b += s.read(4096)
print(b.decode('latin1')[:n])
