#!/usr/bin/env python3
"""GLSHOT.IMG (opcja shot= w GLIDE.INI) na pliki PNG: shots.py GLSHOT.IMG KATALOG      przez python3 -I"""
import os
import struct
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import imgcmp

d, pos, seen = open(sys.argv[1], "rb").read(), 0, set()
os.makedirs(sys.argv[2], exist_ok=True)
while pos + 8 <= len(d):
    fr, w, h = struct.unpack("<IHH", d[pos:pos + 8])
    px = struct.unpack("<%dH" % (w * h), d[pos + 8:pos + 8 + w * h * 2])
    pos += 8 + w * h * 2
    tab = {v: bytes(((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31)) for v in set(px)}
    name = "f%05d" % fr
    while name in seen:                         # okno otwarte od nowa: numery od początku
        name += "b"
    seen.add(name)
    imgcmp.png_write(os.path.join(sys.argv[2], name + ".png"), w, h, b"".join(tab[v] for v in px))
    print("%s.png %dx%d" % (name, w, h))
