#!/usr/bin/env python3
"""Checks a scaled 640x480 PPM against the 240x160 PPM it came from.

  check_scale.py SRC.ppm OUT.ppm MODE     (MODE: aspect | integer | stretch)

Every output pixel inside the picture must be the nearest source pixel (sampled at the
output pixel's centre) and every pixel outside it must be black.
"""
import sys

MODES = {"aspect": (540, 480), "integer": (480, 320), "stretch": (640, 480)}

def read_ppm(path):
    d = open(path, "rb").read().split(maxsplit=4)
    return int(d[1]), int(d[2]), d[4]

def main():
    src, out, mode = sys.argv[1:4]
    sw, sh, s = read_ppm(src)
    ow, oh, o = read_ppm(out)
    w, h = MODES[mode]
    x0, y0 = (ow - w) // 2, (oh - h) // 2
    bad = 0
    for y in range(oh):
        for x in range(ow):
            got = o[(y * ow + x) * 3:(y * ow + x) * 3 + 3]
            if x0 <= x < x0 + w and y0 <= y < y0 + h:
                sx = ((2 * (x - x0) + 1) * sw) // (2 * w)
                sy = (y - y0) * sh // h
                want = s[(sy * sw + sx) * 3:(sy * sw + sx) * 3 + 3]
            else:
                want = b"\0\0\0"
            if got != want:
                bad += 1
                if bad <= 3:
                    print(f"{mode}: pixel ({x},{y}) is {got.hex()}, expected {want.hex()}")
    if bad:
        print(f"{mode}: {bad} wrong pixels")
        sys.exit(1)
    print(f"{mode}: ok ({w}x{h} at {x0},{y0})")

main()
