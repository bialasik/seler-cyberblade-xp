#!/usr/bin/env python3
"""gtaframe.py: na co układ zużywa czas w klatkach zapisanych przez gtarun.py -p PO -c (docs-pl/46).

  python3 -I tools/tecra/gta3/gtaframe.py WZÓR [klatka]

Dla każdej klatki z WZÓR.cap (WZÓR to ścieżka bez rozszerzenia): słowa listy, trójkąty z trzema i jednym nowym wierzchołkiem,
piksele, czas z modelu TRICOST (23,3 ns na słowo, 345 ns na trójkąt) i ile trójkątów po obrocie wierzchołków mogłoby pójść z
jednym nowym. Dla wybranej klatki (domyślnie środkowej): trójkąty i piksele w podziale na stan układu. Liczy tylko z zapisu.
"""
import collections
import os
import sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.dirname(HERE), os.path.join(os.path.dirname(HERE), "nfs3")]
import capdec
import mkframe as K
fl = capdec.fl
WORD, TRI = 23.3e-3, .345                       # µs


def triangles(fr):
    """(stan, wierzchołki, pakiet) każdego trójkąta klatki."""
    R, fmt, pk = dict(fr[0]), fr[1], fr[2]
    slot = [None] * 3
    for i, (k, h, d) in enumerate(pk):
        for a, v, m in capdec.writes(k, h, d):
            R[a] = v
        if k == "fmt":
            fmt = h & 0x7FFFFF
        if k not in ("tri1", "tri3"):
            continue
        vw = capdec.vertex_words(fmt)
        vs = [tuple(d[j:j + vw]) for j in range(0, len(d) - vw + 1, vw)]
        old = slot
        if k == "tri3":
            slot = vs
        else:
            c = h & 0xFE00
            slot = [slot[2], slot[1], vs[0]] if c == 0x7000 else [slot[0], slot[2], vs[0]] if c == 0x3800 else [slot[1], vs[0], slot[2]]
        yield R, fmt, slot, old, i, k


def area(v, box=(0, 0, 640, 480)):
    """Piksele trójkąta na ekranie (pole po przycięciu do ekranu)."""
    p = [(fl(x[0]), fl(x[1])) for x in v]
    if min(x for x, y in p) < box[0] or max(x for x, y in p) > box[2] or min(y for x, y in p) < box[1] or max(y for x, y in p) > box[3]:
        for ax, lim, s in ((0, box[0], 1), (0, box[2], -1), (1, box[1], 1), (1, box[3], -1)):
            o = []
            for j, a in enumerate(p):
                b = p[(j + 1) % len(p)]
                da, db = s * (a[ax] - lim), s * (b[ax] - lim)
                if da >= 0:
                    o.append(a)
                if da * db < 0:
                    t = da / (da - db)
                    o.append((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t))
            p = o
            if len(p) < 3:
                return 0.
    return abs(sum(a[0] * b[1] - a[1] * b[0] for a, b in zip(p, p[1:] + p[:1]))) / 2


def signed(v):
    p = [(fl(x[0]), fl(x[1])) for x in v]
    return (p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[1][1] - p[0][1]) * (p[2][0] - p[0][0])


def turn(old, v):
    """Czy trójkąt po obrocie wierzchołków ma krawędź poprzedniego w kolejności znanej układowi (docs/08)."""
    for r in range(3):
        a, b, c = v[r], v[(r + 1) % 3], v[(r + 2) % 3]
        if a == old[2] and b == old[1] or a == old[0] and b == old[2] or a == old[1] and c == old[2]:
            return True
    return False


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    fr = K.frames(sys.argv[1] + ".cap")
    ok = [j for j, f in enumerate(fr) if f]
    print("klatek %d, całych %d" % (len(fr), len(ok)))
    print("kl   słowa  trójk  3 nowe 1 nowy  obrót  stan sł.  piksele tys.  lista ms  trójk. ms  poza ekranem")
    for j in ok:
        w = sum(1 + len(d) for k, h, d in fr[j][2])
        n = collections.Counter()
        px = 0
        for R, fmt, v, old, i, k in triangles(fr[j]):
            if None in v:
                continue
            n[k] += 1
            n["w"] += 1 + len(fr[j][2][i][2])
            a = area(v)
            px += a
            n["out"] += a == 0 and signed(v) != 0
            if k == "tri3" and None not in old and turn(old, v):
                n["turn"] += 1
        t = n["tri1"] + n["tri3"]
        print("%2d %7d %6d %7d %6d %6d %9d %13.0f %9.1f %10.1f %12d" % (j, w, t, n["tri3"], n["tri1"], n["turn"], w - n["w"], px / 1e3,
                                                                     w * WORD / 1e3, t * TRI / 1e3, n["out"]))
    if not ok:
        return
    j = int(sys.argv[2]) if len(sys.argv) > 2 else ok[len(ok) // 2]
    st, sizes = collections.defaultdict(lambda: [0, 0., 0]), collections.Counter()
    for R, fmt, v, old, i, k in triangles(fr[j]):
        if None in v:
            continue
        a = area(v)
        en = R.get(0x2C04, 0)
        key = (en, R.get(0x2C3C, 0) if en & 2 else 0, R.get(0x2C28, 0) >> 29, R.get(0x2D00, 0) >> 10 & 63 if en & 0x400 else -1, fmt)
        s = st[key]
        s[0] += 1
        s[1] += a
        s[2] += 1 + len(fr[j][2][i][2])
        sizes[0 if a < .5 else 1 if a < 4 else 2 if a < 16 else 3 if a < 64 else 4 if a < 256 else 5] += 1
    print("\nklatka %d: rozmiar trójkątów w pikselach: %s" % (j, ", ".join("%s %d" % (n, sizes[i]) for i, n in enumerate(
        ("<0,5:", "0,5-4:", "4-16:", "16-64:", "64-256:", ">256:")))))
    print("  2C04     2C3C     Z  tekst. format    trójk  tys. px  słowa")
    for k, s in sorted(st.items(), key=lambda x: -x[1][2])[:24]:
        print("  %08x %08x %d  %4s  %06x  %6d %8.1f %6d" % (k[0], k[1], k[2], "%02x" % k[3] if k[3] >= 0 else "-", k[4], s[0], s[1] / 1e3, s[2]))


if __name__ == "__main__":
    main()
