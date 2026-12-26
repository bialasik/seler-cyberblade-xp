#!/usr/bin/env python3
"""mktri.py: rysowania z zapisu list jako dane dla tools/tecra/tests/tritest.c i TRIBENCH.EXE (docs-pl/46, etap 6).

  python3 -I tools/tecra/nfs3/mktri.py ZAPIS.cap WYNIK.TRI [klatka]

Bierze jedną całą klatkę (domyślnie środkową). Seria trójkątów od słowa formatu do następnego pakietu innego rodzaju to jedno rysowanie: wierzchołki bez
powtórzeń, indeksy i słowa, które wysłał oryginał. Zostają tylko serie, które lista indeksowana daje słowo w słowo; paski i
wachlarze oryginał koduje inaczej, więc odpadają (liczba w wyniku).
Plik: 'TRI1', liczba; każde rysowanie: fmt, cmd, rozmiar wierzchołka, wierzchołki, trójkąty, słowa, FVF, 0, dane.
"""
import collections
import os
import struct
import sys
sys.path[:0] = [os.path.dirname(os.path.dirname(os.path.abspath(__file__))), os.path.dirname(os.path.abspath(__file__))]
import capdec
import mkframe as K


def game_vertex(w, fmt):
    """Słowa z listy -> pełny TLVERTEX (z drugą parą współrzędnych, gdy jest)."""
    w = list(w)
    o = [w.pop(0), w.pop(0)]
    for bit, dflt in ((0x8000, 0), (0x4000, 0x3F800000), (0x2000, 0xFFFFFFFF), (0x1000, 0xFF000000)):
        o.append(w.pop(0) if fmt & bit else dflt)
    for bits in (0xC00, 0x300):
        if fmt & bits:
            o += [w.pop(0), w.pop(0)]
        elif bits == 0xC00:
            o += [0, 0]
    return tuple(o)


def encode(idx, cmd, vtx):
    """Lista indeksowana oryginału bez odrzucania ścianek."""
    out, p = [], None
    for a, b, c in idx:
        if p and a == p[2] and b == p[1]:
            code, new = 0x7000, (c,)
        elif p and a == p[0] and b == p[2]:
            code, new = 0x3800, (c,)
        elif p and a == p[1] and c == p[2]:
            code, new = 0x4600, (b,)
        else:
            code, new = 0x8000, (a, b, c)
        out.append(0xFF800000 | cmd | code)
        for i in new:
            out += vtx[i]
        p = a, b, c
    return out


def draws(fr):
    fmt, cur = fr[1], None
    for k, h, d in fr[2] + [("end", 0, [])]:
        if k in ("tri1", "tri3"):
            cmd = h & 0x7FFFFF & ~0xFE00
            if cur is None or cur[1] != cmd:
                if cur:
                    yield cur
                cur = [fmt, cmd, []]
            cur[2].append((k, h, d))
            continue
        if cur:
            yield cur
            cur = None
        if k == "fmt":
            fmt = h & 0x7FFFFF


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    fr = K.frames(sys.argv[1])
    ok = [j for j, f in enumerate(fr) if f]
    f = fr[int(sys.argv[3]) if len(sys.argv) > 3 else ok[len(ok) // 2]]
    out, n, tris, words, lost, why = [], 0, 0, 0, 0, collections.Counter()
    for fmt, cmd, pk in draws(f):
        vw = capdec.vertex_words(fmt)
        ids, vtx, raw, idx, slot, want = {}, [], [], [], [None] * 3, []
        for k, h, d in pk:
            new = []
            for j in range(0, len(d), vw):
                w = tuple(d[j:j + vw])
                if w not in ids:
                    ids[w] = len(vtx)
                    vtx.append(game_vertex(w, fmt))
                    raw.append(w)
                new.append(ids[w])
            if k == "tri3":
                p = slot
                if None not in p and (new[0] == p[2] and new[1] == p[1] or new[0] == p[0] and new[1] == p[2]
                                      or new[0] == p[1] and new[2] == p[2]):
                    for j in range(3):          # ta sama treść, ale w grze inny indeks: osobne kopie wierzchołków
                        vtx.append(vtx[new[j]])
                        raw.append(raw[new[j]])
                        new[j] = len(vtx) - 1
                slot = new
            else:
                c = h & 0xFE00
                slot = [slot[2], slot[1], new[0]] if c == 0x7000 else [slot[0], slot[2], new[0]] if c == 0x3800 else \
                    [slot[1], new[0], slot[2]]
            idx.append(tuple(slot))
            want += [h] + list(d)
        if None in idx[0] or len(vtx) > 65535 or encode(idx, cmd, raw) != want or not fmt & 0x20:
            lost += len(pk)
            why[(fmt, cmd, len(vtx) > 65535 or None in idx[0])] += len(pk)
            continue
        fvf = 0x1C4 if len(vtx[0]) == 8 else 0x2C4
        flat = [i for t in idx for i in t] + [0] * (len(idx) & 1)
        out.append(struct.pack("<8I", fmt, cmd, len(vtx[0]) * 4, len(vtx), len(idx), len(want), fvf, 0))
        out += [struct.pack("<%dI" % len(v), *v) for v in vtx]
        out.append(struct.pack("<%dH" % len(flat), *flat))
        out.append(struct.pack("<%dI" % len(want), *want))
        n += 1
        tris += len(idx)
        words += len(want)
    with open(sys.argv[2], "wb") as o:
        o.write(struct.pack("<2I", 0x31495254, n) + b"".join(out))
    print("%s: rysowań %d, trójkątów %d, słów %d, pominiętych trójkątów %d" % (sys.argv[2], n, tris, words, lost))
    for k, v in why.most_common(4):
        print("  pominięte: format %06x, komenda %06x: %d%s" % (k[0], k[1], v, ", początek nieznany" if k[2] else ""))


if __name__ == "__main__":
    main()
