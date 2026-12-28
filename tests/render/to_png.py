#!/usr/bin/env python3
"""Turns the PPM pictures in a folder into PNGs of twice the size."""
import glob
import os
import struct
import sys
import zlib

for p in glob.glob(os.path.join(sys.argv[1], "*.ppm")):
    with open(p, "rb") as f:
        d = f.read().split(b"\n", 1)[1]
    rows = b"".join((b"\0" + b"".join(d[(y * 320 + x) * 3:(y * 320 + x) * 3 + 3] * 2 for x in range(320))) * 2
                    for y in range(240))

    def chunk(t, b):
        return struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b))

    with open(p[:-3] + "png", "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 640, 480, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))
    os.remove(p)
