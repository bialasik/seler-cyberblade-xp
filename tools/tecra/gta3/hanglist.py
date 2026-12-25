#!/usr/bin/env python3
"""hanglist.py: listy, na których stanął układ w grze D3D (zapis D3DHANG.EXE), i złamane zasady kolejności 2D/3D (docs-pl/45).

    python3 -I tools/tecra/gta3/hanglist.py ZAPIS.bin [-v]

Operacja 2D w liście to zapis 0x2124. Dla każdej grupy takich operacji pokazuje trójkąt przed nią i pierwszy za nią: ile
jednostek tekstur włącza stan (0x2C04 bity 10 i 9), ile par współrzędnych ma wierzchołek i czy między operacją a trójkątem albo
tuż za tym trójkątem zmienia się stan. Zasady A i B: docs-pl/07, „Podmiany tekstur w trakcie klatki”.
"""
import os
import struct
import sys
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import capdec


def records(path):
    d, o = open(path, "rb").read(), 0
    while o + 276 <= len(d):
        h = struct.unpack_from("<5I64I", d, o)
        assert h[0] == 0x48443344
        w = struct.unpack_from("<%dI" % h[4], d, o + 276)
        o += 276 + 4 * h[4]
        r = {}
        for a, n, at in ((0x2120, 24, 5), (0x2340, 16, 29), (0x2800, 24, 45)):
            r.update({a + 4 * i: h[at + i] for i in range(n)})
        yield h[1], h[2], h[3], w, r


def units(v):
    return (v >> 10 & 1) + (v >> 9 & 1)


def coords(fmt):
    return (fmt >> 10 & 3 != 0) + (fmt >> 8 & 3 != 0)


def groups(w):
    """Grupy operacji 2D: (słowo, ile operacji, trójkąt przed, trójkąt za). Trójkąt: (włączniki, format, zmiany stanu za nim)."""
    st, R, prev, cur, out, at, last = {}, {}, None, None, [], 0, None
    fmt = 0
    tris = 0
    for k, h, d, note in capdec.packets(w, st):
        for a, v, m in capdec.writes(k, h, d):
            if a == 0x2124:
                if cur is None:
                    cur = [at, 0, prev and list(prev), None, tris]
                cur[1] += 1
            elif a >= 0x2C00 and last is not None:
                last[2] += R.get(a) != v
            R[a] = v
        if k == "fmt":
            fmt = h & 0x7FFFFF
            if last is not None:
                last[3] = fmt
        if k.startswith("tri") and k != "tri0":
            tris += 1
            prev = last = [R.get(0x2C04, 0), fmt, 0, fmt]
            if cur is not None:
                cur[3] = prev
                out.append(cur)
                cur = None
        at += 1 + len(d)
    return out, tris, R


def main():
    for t, dur, addr, w, r in records(sys.argv[1]):
        print("== %d ms, postój %d ms, lista %08x, słów %d; 2120=%08x 2370=%08x 2800=%08x 281c=%08x" % (
            t, dur, addr, len(w), r[0x2120], r[0x2370], r[0x2800], r[0x281C]))
        if len(w) >= 786432:
            print("   długość największa z możliwych: lista ustawiona przez reset oryginału, nie przez grę")
            continue
        g, tris, R = groups(w)
        up = [x for x in g if x[2] and x[3] and units(x[3][0]) > units(x[2][0])]
        chg = [x for x in g if x[3] and x[3][2]]
        print("   trójkątów %d, grup operacji 2D %d (operacji %d); trójkąt za grupą ma więcej tekstur niż przed: %d; stan zmienia się "
              "zaraz za nim: %d" % (tris, len(g), sum(x[1] for x in g), len(up), len(chg)))
        for x in g if "-v" in sys.argv else g[:12]:
            a, b = x[2], x[3]
            print("   słowo %6d, trójkąt %5d: operacji %d, przed: %s, za: jednostek %d, współrzędnych %d, zmian stanu za nim %d" % (
                x[0], x[4], x[1], "jednostek %d" % units(a[0]) if a else "brak", units(b[0]), coords(b[1]), b[2]))


if __name__ == "__main__":
    main()
