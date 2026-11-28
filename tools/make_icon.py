#!/usr/bin/env python3
"""Writes res/drawable/icon.png: the app's mark, a lens aperture around a play triangle
(same drawing as Ui.logo, in a 56-unit square). No console marks."""
import math, struct, sys, zlib

S = 72                      # icon size in pixels
K = 4                       # supersampling per axis
U = S / 56.0

def seg_dist(px, py, ax, ay, bx, by):
    dx, dy = bx - ax, by - ay
    t = max(0.0, min(1.0, ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy)))
    return math.hypot(px - ax - t * dx, py - ay - t * dy)

def inside_tri(px, py, a, b, c):
    def side(p, q, r): return (p[0] - r[0]) * (q[1] - r[1]) - (q[0] - r[0]) * (p[1] - r[1])
    d1, d2, d3 = side((px, py), a, b), side((px, py), b, c), side((px, py), c, a)
    return not ((d1 < 0 or d2 < 0 or d3 < 0) and (d1 > 0 or d2 > 0 or d3 > 0))

def in_round(px, py, r=12.0):
    cx = min(max(px, r), 56 - r); cy = min(max(py, r), 56 - r)
    return 0 <= px <= 56 and 0 <= py <= 56 and math.hypot(px - cx, py - cy) <= r

BLADES = [(28, 10, 36, 22), (46, 28, 34, 36), (28, 46, 20, 34), (10, 28, 22, 20)]
TRI = ((24, 21), (36, 28), (24, 35))

def color(x, y):            # x, y in 56-unit space
    if not in_round(x, y): return None
    if inside_tri(x, y, *TRI): return (255, 138, 61)
    if abs(math.hypot(x - 28, y - 28) - 18) <= 1.5: return (233, 236, 245)
    if any(seg_dist(x, y, *b) <= 1.5 for b in BLADES): return (107, 116, 153)
    return (42, 51, 84)

rows = bytearray()
for py in range(S):
    rows.append(0)
    for px in range(S):
        acc = [0, 0, 0, 0]
        for sy in range(K):
            for sx in range(K):
                c = color((px + (sx + .5) / K) / U, (py + (sy + .5) / K) / U)
                if c:
                    acc[0] += c[0]; acc[1] += c[1]; acc[2] += c[2]; acc[3] += 1
        n = acc[3]
        rows += bytes((acc[0] // n, acc[1] // n, acc[2] // n, 255 * n // (K * K))) if n else bytes(4)

def chunk(t, d):
    return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", S, S, 8, 6, 0, 0, 0))
       + chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + chunk(b"IEND", b""))
open(sys.argv[1] if len(sys.argv) > 1 else "res/drawable/icon.png", "wb").write(png)
