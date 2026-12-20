#!/usr/bin/env python3
"""Talk to t-router over USB: screenshots and remote control (see components/debug_console).

  trouter_serial.py shot out.png [--scale 2]      screenshot as PNG (320x240)
  trouter_serial.py cmd status "show wifi" ...    send console commands (each waits for OK)

Needs pyserial (e.g. PlatformIO's Python: ~/.platformio/penv/bin/python).
"""
import argparse
import glob
import struct
import sys
import time
import zlib

import serial


def default_port():
    ports = sorted(glob.glob("/dev/ttyACM*"))
    return ports[0] if ports else "/dev/ttyACM0"


def read_line(port, timeout=10):
    end = time.time() + timeout
    buf = b""
    while time.time() < end:
        c = port.read(1)
        if not c:
            continue
        if c == b"\n":
            return buf.decode(errors="replace").strip()
        buf += c
    raise TimeoutError("no answer from t-router (is it running?)")


def write_png(path, w, h, rows):
    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    raw = b"".join(b"\0" + bytes(r) for r in rows)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def shot(port, out, scale):
    port.reset_input_buffer()
    port.write(b"shot\n")
    head = []
    while not head or head[0] not in ("SHOT", "ERR"):
        head = read_line(port).split()  # skips log lines
    if head[0] != "SHOT":
        sys.exit("error: " + " ".join(head))
    w, h = int(head[1]), int(head[2])
    rows = []
    while (ln := read_line(port)) != "END":
        if not ln.startswith("D "):
            continue
        data = bytes.fromhex(ln[2:])
        line = []
        for i in range(0, len(data), 2):
            c = (data[i] << 8) | data[i + 1]
            rgb = [((c >> 11) & 31) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31]
            line += rgb * scale
        rows += [line] * scale
    if len(rows) != h * scale:
        sys.exit(f"error: got {len(rows) // scale} of {h} lines")
    write_png(out, w * scale, h * scale, rows)
    print(f"{out}: {w * scale}x{h * scale}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("-p", "--port", default=default_port())
    sub = ap.add_subparsers(dest="what", required=True)
    s = sub.add_parser("shot")
    s.add_argument("out")
    s.add_argument("--scale", type=int, default=1)
    c = sub.add_parser("cmd")
    c.add_argument("commands", nargs="+")
    c.add_argument("--wait", type=float, default=0.4, help="seconds after each command (UI settles)")
    a = ap.parse_args()
    port = serial.Serial(a.port, 115200, timeout=0.2)
    if a.what == "shot":
        shot(port, a.out, a.scale)
    else:
        for cmd in a.commands:
            port.reset_input_buffer()
            port.write(cmd.encode() + b"\n")
            ans = ""
            while ans not in ("OK",) and not ans.startswith("ERR"):
                ans = read_line(port)
                if cmd == "status" and ans != "OK":
                    print(ans)
            print(f"{cmd}: {ans}")
            time.sleep(a.wait)


if __name__ == "__main__":
    main()
