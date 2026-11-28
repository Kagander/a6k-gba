#!/usr/bin/env python3
"""Writes res/drawable/icon.png: a generic d-pad and two round buttons. No console marks."""
import struct, sys, zlib

S = 72
def px(x, y):
    bg = (0, 0, 0, 0)
    # rounded dark body
    r = 12
    cx = min(max(x, r), S - 1 - r); cy = min(max(y, r), S - 1 - r)
    if (x - cx) ** 2 + (y - cy) ** 2 > r * r:
        return bg
    body = (52, 56, 72, 255)
    # d-pad, left half
    if (14 <= x <= 32 and 30 <= y <= 40) or (18 <= x <= 28 and 26 <= y <= 44):
        if (14 <= x <= 32 and 31 <= y <= 39) or (19 <= x <= 27 and 26 <= y <= 44):
            return (230, 230, 235, 255)
    # two buttons, right half
    for bx, by, col in ((46, 40, (240, 90, 80, 255)), (56, 30, (90, 170, 250, 255))):
        if (x - bx) ** 2 + (y - by) ** 2 <= 36:
            return col
    return body

rows = b"".join(b"\0" + b"".join(bytes(px(x, y)) for x in range(S)) for y in range(S))
def chunk(t, d):
    return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", S, S, 8, 6, 0, 0, 0))
       + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))
open(sys.argv[1], "wb").write(png)
