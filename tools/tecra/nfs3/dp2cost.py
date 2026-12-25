#!/usr/bin/env python3
"""dp2cost.py: ile procesora dokłada opcja HAL-a do DrawPrimitives2, z dwóch zapisów d3dprof.py tej samej sceny.

  python3 -I tools/tecra/nfs3/dp2cost.py BEZ Z        nazwy zapisów z work/results/nfs3 (bez .udp)

Porównuje wywołania o tej samej długości poleceń i liczbie wierzchołków, medianą. Wywołania z TEXBLT pomija, gdy zapis je
oznacza (zdarzenie TEXUP), bo w nich liczy się czekanie na układ.
"""
import os
import sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import tecractl as T

OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(HERE))), "work", "results", "nfs3")
MHZ, DP2 = 847, 7 << 8 | 5


def load(name):
    calls, texblt = {}, False
    for _, typ, _, a, b, c, d in T.read_udp_events(os.path.join(OUT, name + ".udp"))[0]:
        if typ == 12:
            texblt = True                       # pada przed CALL tego samego wywołania
        elif typ == 6 and a & 0xFFFF == DP2:
            if not texblt:
                calls.setdefault((c & 0x7FFFFF, d), []).append(b / MHZ)
            texblt = False
    return calls


def med(v):
    return sorted(v)[len(v) // 2]


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    a, b = load(sys.argv[1]), load(sys.argv[2])
    both = [(med(b[k]) - med(a[k]), k[0], len(b[k])) for k in a if k in b and len(a[k]) >= 3 and len(b[k]) >= 3]
    if not both:
        sys.exit("brak wspólnych rodzajów wywołań")
    for lo, hi in ((0, 300), (300, 2000), (2000, 1 << 30)):
        q = [t[0] for t in both if lo <= t[1] < hi]
        if q:
            print("polecenia %4d B i więcej: %3d rodzajów, różnica %6.2f µs na wywołanie" % (lo, len(q), med(q)))
    n = sum(t[2] for t in both)
    print("średnio %.2f µs na wywołanie (porównane %d z %d)" % (
        sum(t[0] * t[2] for t in both) / n, n, sum(map(len, b.values()))))


if __name__ == "__main__":
    main()
