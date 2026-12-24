#!/usr/bin/env python3
"""GLHANG.BIN (glide/hang.c, gl/hang.c): rejestry i lista komend, na której stanął układ.
hangdec.py GLHANG.BIN [N]      przez python3 -I; N: ile ostatnich pakietów każdej listy pokazać (0: wszystkie)"""
import struct
import sys

RANGES = ((0x2120, 0x2180), (0x2340, 0x2378), (0x2800, 0x2820))
d = open(sys.argv[1], "rb").read()
last = int(sys.argv[2]) if len(sys.argv) > 2 else 40
h = struct.unpack("<6I8I8I64I", d[:86 * 4])
assert h[0] == 0x474E4148
seg_n, agp, surf, regs = min(h[5], 8), h[6:14], h[14:22], h[22:]
names = [r for a, b in RANGES for r in range(a, b, 4)]
reg = dict(zip(names, regs))
print("klatka %d, trójkątów %d, powierzchnie: cb %x %x %x, z %x, tmu %x %x, pośredni %x, 8888 %x" % ((h[1], h[2]) + surf))
for i in range(0, len(names), 6):
    print("  " + "  ".join("%04x=%08x" % (r, reg[r]) for r in names[i:i + 6]))


def vertex_words(f):
    """Słów na wierzchołek dla formatów, które wysyła glide/cb.c: x y z w kolor, mgła, dwie pary współrzędnych."""
    return 5 + (f >> 12 & 1) + 2 * (f >> 10 & 3 == 3) + 2 * (f >> 8 & 3 == 3)


def flt(x):
    return struct.unpack("<f", struct.pack("<I", x))[0]


def decode(w):
    out, i, fmt, regs = [], 0, 0, {}
    while i < len(w):
        v = w[i]
        if v == 0xFF800000:
            i += 1
        elif v >> 16 == 0x7F88 and i + 1 < len(w):
            r = 0x2000 + (v >> 4 & 0xFFF) * 4
            if regs.get(r) != w[i + 1] or r == 0x2124:      # tylko zmiany; 0x2124 uruchamia operację 2D
                out.append((i, "%04x=%08x" % (r, w[i + 1])))
            regs[r] = w[i + 1]
            i += 2
        elif v >> 16 == 0x7FB0:
            n = v >> 10 & 63
            out.append((i, "seria %d słów do %04x" % (n, 0x2000 + (v & 0x3FF) * 4)))
            i += 1 + n
        elif v >> 20 == 0xFFC:
            fmt = v & 0xFFFFF
            out.append((i, "format %05x" % fmt))
            i += 1
        elif v & ~0x10 == 0xFFE88081:
            n = vertex_words(fmt or 0x3EC20)
            t = [w[i + 1 + k * n:i + 1 + (k + 1) * n] for k in range(3)]
            out.append((i, "TRI " + " | ".join(" ".join("%08x" % x if j in (2, 4) else "%.5g" % flt(x)
                                                        for j, x in enumerate(q)) for q in t)))
            i += 1 + 3 * n
        else:
            out.append((i, "? %08x" % v))
            i += 1
    return out


for s in range(seg_n):
    a, off = agp[s], 86 * 4 + s * 0x10000
    seg = struct.unpack("<16384I", d[off:off + 0x10000].ljust(0x10000, b"\0"))
    run = (reg[0x2350] & ~7) == (a & ~7)
    n = 16384
    if run:
        if seg_n == 1:                      # z ICD: sama uruchomiona lista, za to cała
            seg = struct.unpack("<%dI" % ((len(d) - off) // 4), d[off:off + (len(d) - off) // 4 * 4])
        n = min(((reg[0x234C] >> 13) + 1) * 2, len(seg))
    print("\nodcinek %d, AGP %08x%s, słów %d" % (s, a, ", URUCHOMIONY" if run else "", n))
    if not run and not any(seg[:64]):
        continue
    p = decode(seg[:n if run else 2048])
    for i, t in (p[-last:] if last else p):
        print("%5d  %s" % (i, t))
