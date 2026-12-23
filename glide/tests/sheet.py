#!/usr/bin/env python3
"""Arkusz do obejrzenia: wzorzec, wynik i różnica obok siebie, pomniejszone o połowę.
  sheet.py WZORCE KATALOG WYJŚCIE.png NAZWA...      uruchamiać przez python3 -I"""
import os
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import imgcmp


def half(p):
    if not os.path.exists(p):
        return [b"\0" * 960] * 240
    w, h, d = imgcmp.png(p)
    return [b"".join(d[(y * w + x) * 3:(y * w + x) * 3 + 3] for x in range(0, 640, 2)) for y in range(0, 480, 2)]


refs, out, dst = sys.argv[1:4]
rows = []
for n in sys.argv[4:]:
    a = half(os.path.join(refs, n.split("_")[0], n + ".png"))
    b, c = half(os.path.join(out, n + ".png")), half(os.path.join(out, n + "_diff.png"))
    rows += [x + y + z for x, y, z in zip(a, b, c)] + [b"\xff\xff\xff" * 960] * 4
imgcmp.png_write(dst, 960, len(rows), b"".join(rows))
