#!/usr/bin/env python3
"""m2kframe.py: klatka D3D z prawdziwymi teksturami w wariantach dla FRAMEBENCH.EXE (docs-pl/46).

    python3 -I tools/tecra/nfs3/m2kframe.py KATALOG WZÓR [-k KLATKA] [-v WARIANT,...]

WZÓR to nazwa bez rozszerzenia: WZÓR.cap (listy, CAPDUMP) i WZÓR-1.fb (pamięć karty, FBDUMP), jak z m2kgames.py -c albo
nfsrun.py -t. Zapisuje KATALOG/nazwa.frm (listy) i nazwa.tex (tekstury z pamięci karty). Każdy wariant zmienia jedną rzecz;
różnica czasu mówi, ile ona kosztuje układ, a porównanie obrazów, czy coś zmienia.
"""
import argparse
import math
import os
import struct
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import capdec
import mkframe as K
fl = capdec.fl
TEXBASE, SURF = 3 << 20, 2048 * 3000 * 2
def f2w(x):
    return struct.unpack("<I", struct.pack("<f", x))[0]


BPT = {2: .5, 3: 1, 8: 1, 0x18: .5, 0x19: 1, 0x1A: 1, 0x24: 4, 0x25: 4}


def packet(r, v):
    return ("reg", K.reg(r), (v,))


def levels(R, unit):
    """(adres, pitch, wysokość) poziomów, z których jednostka może czytać."""
    first = R.get(0x2D38, 0) >> (24 if unit else 28) & 15
    f = R.get(0x2D34 if unit else 0x2D30, 0)
    n = R.get(0x2DC8, 0)
    lw, lh = (n >> 24 & 15, n >> 16 & 15) if unit else (n >> 28, n >> 20 & 15)
    last = f >> 28 if f >> 24 & 3 else first
    if unit and not f >> 24 & 3:
        first = last = f >> 5 & 31
    out = []
    for i in range(first, max(first, last) + 1):
        p = R.get(0x2D80 + i // 2 * 4, 0)
        out.append((R.get(0x2D50 + 4 * i, 0), p >> (0 if i & 1 else 16) & 0x1FFF, max(1, (1 << lh) >> (i - first)), max(1, (1 << lw) >> (i - first))))
    return out


class Frame:
    def __init__(self, base, want=None, fill=None):
        fr = K.frames(base + ".cap", want is not None)
        ok = [j for j, f in enumerate(fr) if f]
        self.i = ok[len(ok) // 2] if want is None else want
        self.R0, self.fmt0, self.pk = fr[self.i]
        for r, v in (fill.R0 if fill else {}).items():      # rejestry niezapisane przed początkiem nagrania
            self.R0.setdefault(r, v)
        self.fb = memoryview(open(base + "-1.fb", "rb").read())
        self.scan()

    def scan(self):
        """Stan przy każdym trójkącie: T[i] = dict; używane kawałki pamięci tekstur, upakowane po 4 KB."""
        R, fmt, slot = dict(self.R0), self.fmt0, [None] * 3
        self.T, used, self.agp = {}, set(), 0
        cache = {}
        for i, (k, h, d) in enumerate(self.pk):
            for a, v, m in capdec.writes(k, h, d):
                R[a] = v
                if a >= 0x2C00:
                    cache = {}
            if k == "fmt":
                fmt = h & 0x7FFFFF
            if k not in ("tri1", "tri3") or fmt & 0xFF != 0x20:
                continue
            vw = capdec.vertex_words(fmt)
            vs = [d[j:j + vw] for j in range(0, len(d) - vw + 1, vw)]
            if k == "tri3":
                slot = vs
            else:
                c = h & 0xFE00
                slot = [slot[2], slot[1], vs[0]] if c == 0x7000 else [slot[0], slot[2], vs[0]] if c == 0x3800 else [slot[1], vs[0], slot[2]]
            if None in slot:
                continue
            en = R.get(0x2C04, 0)
            if not cache:
                units = [u for u in (0, 1) if en & (0x400, 0x200)[u]]
                for u in units:
                    if (R.get(0x2D0C, 0) >> 11 if u == 0 else R.get(0x2D04, 0) >> 14) & 3:
                        self.agp += 1
                        continue
                    for a, p, lh, lw in levels(R, u):
                        used.update(range(a >> 12, (a + p * lh + 4095) >> 12))
                cache = dict(en=en, units=units, blend=R.get(0x2C3C, 0), zf=R.get(0x2C28, 0) >> 29, fmt=fmt, R=dict(R))
            p = [(fl(v[0]), fl(v[1])) for v in slot]
            area = abs((p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[1][1] - p[0][1]) * (p[2][0] - p[0][0])) / 2
            self.T[i] = dict(cache, area=area, v=list(slot), at=R.get(0x2C34, 0))
        self.page = {q: j for j, q in enumerate(sorted(used))}
        assert len(used) * 4096 <= SURF - TEXBASE, "tekstury klatki się nie mieszczą"

    def tex(self):
        return b"".join(bytes(self.fb[q << 12:(q + 1) << 12]) for q in sorted(self.page))

    def build(self, pk=None, reg=None, drop=(), noclear=(), scissor=False):
        """Słowa i relokacje. reg(i, rejestr, wartość) -> wartość; noclear: "c" i "z", które wypełnienia pominąć."""
        zaddr = {v for k, h, d in self.pk for a, v, m in capdec.writes(k, h, d) if a == 0x2C24} | {self.R0[0x2C24]}
        csize, w, rel, dst = (self.R0[0x2C54] & 0x1FFF) * 768, [], [], ["c"]

        def put(r, v):
            if r == 0x2C50:
                rel.append((len(w), 0))
                return 0
            if r in (0x2C24, 0x2C6C):
                rel.append((len(w), 0))
                return csize
            if 0x2D50 <= r < 0x2D80:
                rel.append((len(w), 0))
                return TEXBASE + (self.page.get(v >> 12, 0) << 12) + (v & 0xFFC)
            if r in (0x2150, 0x2154):
                dst[0] = "z" if (v & 0x3FFFFF) * 16 in zaddr else "c"
                rel.append((len(w), 4))
                return (v & 0xFFC00000) | (csize >> 4 if dst[0] == "z" else 0)
            if r == 0x2D0C:
                return v & ~0x1800
            if r == 0x2D04:
                return v & ~0xC000
            if scissor and r == 0x2C80:
                return 0x8001
            if scissor and r == 0x2C84:
                return (v & 0x20000000) | 1
            return v

        base = {0x2C00: 0x10, 0x2C30: 0, 0x2C34: 0x80000000, 0x2C38: 0, 0x2C80: 0x8000 | 768, 0x2C84: 0x20000000 | 1024, 0x2C94: 0xFFFFFFFF}
        for r, v in self.R0.items():
            if isinstance(r, int) and 0x2C00 <= r < 0x2DE0 and r not in (0x2CBC, 0x2CC0):
                base[r] = v
        for r in sorted(base):
            w.append(K.reg(r))
            w.append(put(r, reg(-1, r, base[r]) if reg else base[r]))
        w.append(K.NOP | self.fmt0)
        for i, (k, h, d) in enumerate(self.pk if pk is None else pk):
            if i in drop:
                continue
            ws = capdec.writes(k, h, d)
            if not ws:
                w.append(h)
                w.extend(d)
                continue
            if ws[0][0] in (0x216C, 0x2F10, 0x2FFC) or ws[0][0] == 0x2124 and dst[0] in noclear:
                continue
            w.append(h)
            for a, v, m in ws:
                w.append(put(a, reg(i, a, v) if reg else v))
        while len(w) & 3:
            w.append(K.NOP)
        return w, rel

    def with_state(self, f):
        """Pakiety z 0x2C04 (i 0x2C34) zmienionymi przy każdym trójkącie według f(t) -> (en, test alfa) albo None."""
        out, want, at, cur, cat, n = [], self.R0.get(0x2C04, 0), self.R0.get(0x2C34, 0), self.R0.get(0x2C04, 0), self.R0.get(0x2C34, 0), 0
        for i, (k, h, d) in enumerate(self.pk):
            for a, v, m in capdec.writes(k, h, d):
                if a == 0x2C04:
                    want = cur = v
                if a == 0x2C34:
                    at = cat = v
            if i in self.T:
                e, t = f(self.T[i]) or (want, at)
                if t != cat:
                    out.append(packet(0x2C34, t))
                    cat, n = t, n + 1
                if e != cur:
                    out.append(packet(0x2C04, e))
                    cur, n = e, n + 1
            out.append((k, h, d))
        return out, n

    def rotated(self):
        """Trójkąty z trzema nowymi wierzchołkami, które po obrocie mają wspólną krawędź z poprzednim, z jednym nowym."""
        out, slot, fmt, n = [], [None] * 3, self.fmt0, 0
        for k, h, d in self.pk:
            if k == "fmt":
                fmt = h & 0x7FFFFF
            if k in ("tri1", "tri3") and fmt & 0xFF == 0x20:
                vw = capdec.vertex_words(fmt)
                vs = [tuple(d[j:j + vw]) for j in range(0, len(d) - vw + 1, vw)]
                if k == "tri3":
                    for r in range(3):
                        a, b, c = vs[r], vs[(r + 1) % 3], vs[(r + 2) % 3]
                        code = 0x7000 if a == slot[2] and b == slot[1] else 0x3800 if a == slot[0] and b == slot[2] \
                            else 0x4600 if a == slot[1] and c == slot[2] else 0
                        if code and None not in slot:
                            k, h, d, vs, n = "tri1", h & ~0xFE00 | code, b if code == 0x4600 else c, (a, b, c), n + 1
                            break
                    slot = list(vs)
                else:
                    c = h & 0xFE00
                    slot = [slot[2], slot[1], vs[0]] if c == 0x7000 else [slot[0], slot[2], vs[0]] if c == 0x3800 else [slot[1], vs[0], slot[2]]
            out.append((k, h, d))
        return out, n


def alpha_rows(f, t, nb):
    """Dla każdego poziomu mipmapy: pasy (v0, v1, u0, u1) z niezerową alfą, razem z poziomami większymi; None bez wiedzy."""
    R = t["R"]
    fm = R.get(0x2D00, 0) >> 10 & 63
    if fm not in ALPHA or R.get(0x2D0C, 0) >> 11 & 3:
        return None
    sz, sh, mask = ALPHA[fm]
    lv, box, out = levels(R, 0), [[1., 0.] for _ in range(nb)], []
    for a, p, h, w in lv:
        for y in range(h):
            row = struct.unpack("<%d%s" % (w, "H" if sz == 2 else "I"), bytes(f.fb[a + y * p:a + y * p + w * sz]))
            nz = [x for x in range(w) if row[x] >> sh & mask]
            if not nz:
                continue
            u0, u1 = max(0., (nz[0] - .5) / w), min(1., (nz[-1] + 1.5) / w)
            for b in range(max(0, int((y - .5) / h * nb)), min(nb - 1, int((y + 1.5) / h * nb - 1e-9)) + 1):
                box[b] = [min(box[b][0], u0), max(box[b][1], u1)]
        out.append([(b / nb, (b + 1) / nb, *q) for b, q in enumerate(box)])
    return out


ALPHA = {0x22: (2, 15, 1), 0x23: (2, 12, 15), 0x25: (4, 24, 255)}


class Clip:
    """Wycinanie z trójkątów części tekstury, w których alfa jest zerowa. Wierzchołek: słowa listy."""

    def __init__(self, f, nb=8, minpx=256, merge=True, bbox=False, whole=False):
        self.f, self.nb, self.minpx, self.merge, self.bbox, self.whole, self.cache = f, nb, minpx, merge, bbox, whole, {}
        self.tris = self.polys = self.outtri = 0

    def bands(self, t, lod):
        key = tuple(t["R"].get(r, 0) for r in (0x2D00, 0x2D30, 0x2D50, 0x2DC8))
        if key not in self.cache:
            self.cache[key] = alpha_rows(self.f, t, self.nb)
        b = self.cache[key]
        if b is None:
            return None
        b = b[min(len(b) - 1, lod)]
        full = [x for x in b if x[3] > x[2]]
        if self.bbox and full:
            return [(full[0][0], full[-1][1], min(x[2] for x in full), max(x[3] for x in full))]
        out = []
        for x in full:                          # sąsiednie pasy o tej samej szerokości razem
            if out and out[-1][1] == x[0] and abs(out[-1][2] - x[2]) < .03 and abs(out[-1][3] - x[3]) < .03:
                q = out[-1]
                out[-1] = (q[0], x[1], min(q[2], x[2]), max(q[3], x[3]))
            else:
                out.append(x)
        return out

    @staticmethod
    def dec(v, t):
        c = 4 if t["fmt"] & 0x8000 else 3
        n = c + (2 if t["fmt"] & 0x1000 else 1)
        rhw = fl(v[3]) if c == 4 else 1.
        return [fl(v[0]), fl(v[1]), fl(v[2]), rhw, *[x * 1. for w in v[c:n] for x in struct.pack("<I", w)], *[fl(x) * rhw for x in v[n:]]], c, n

    @staticmethod
    def enc(q, c, n):
        w = [f2w(x) for x in q[:c]]
        for j in range(n - c):
            w.append(struct.unpack("<I", bytes(min(255, max(0, int(x + .5))) for x in q[4 + 4 * j:8 + 4 * j]))[0])
        return w + [f2w(x / q[3]) for x in q[4 + 4 * (n - c):]]

    @staticmethod
    def cut(p, iu, c, s):
        """Połówka s * (u - c) >= 0; u trzymane jako u * rhw."""
        o, d = [], [s * (q[iu] - c * q[3]) for q in p]
        for j, a in enumerate(p):
            b, da, db = p[(j + 1) % len(p)], d[j], d[(j + 1) % len(p)]
            if da >= 0:
                o.append(a)
            if da * db < 0:
                if da < 0:                      # ten sam punkt niezależnie od kierunku krawędzi
                    k = db / (db - da)
                    o.append([y + (x - y) * k for x, y in zip(a, b)])
                else:
                    k = da / (da - db)
                    o.append([x + (y - x) * k for x, y in zip(a, b)])
        return o

    def quad(self, t, t2):
        """Dwa trójkąty jako jeden czworokąt, gdy drugi leży w tej samej płaszczyźnie wszystkich składowych."""
        a = [tuple(v) for v in t["v"]]
        b = [tuple(v) for v in t2["v"]]
        for j in range(3):
            for m in range(3):
                if a[j] == b[(m + 1) % 3] and a[(j + 1) % 3] == b[m]:
                    p = [self.dec(x, t)[0] for x in (a[(j + 2) % 3], a[j], b[(m + 2) % 3], a[(j + 1) % 3])]
                    # p0 + p2 = p1 + p3 dla równoległoboku
                    if all(abs(p[0][i] + p[2][i] - p[1][i] - p[3][i]) < (.02 if i < 2 else 1.5 if 4 <= i < len(p[0]) - 2 * 1 else 1e-3) for i in range(len(p[0]))):
                        return p

    def run(self):
        f, out, skip, dirty = self.f, [], -1, False
        T, idx = f.T, sorted(f.T)
        nxt = dict(zip(idx, idx[1:]))
        for i, (k, h, d) in enumerate(f.pk):
            if i == skip:
                continue
            t = T.get(i)
            if not t:
                out.append((k, h, d))
                continue
            got = self.cutup(t, h, T, nxt.get(i), i)
            if got:
                skip = got[1]
                out += got[0]
                dirty = True
            elif k == "tri1" and dirty:         # poprzednik został pocięty: trzy nowe wierzchołki
                out.append(("tri3", h & ~0xFE00 | 0x8000, sum((tuple(v) for v in t["v"]), ())))
                dirty = False
            else:
                out.append((k, h, d))
                dirty = False
        return out

    def cutup(self, t, h, T, j, i):
        """(pakiety, numer drugiego trójkąta czworokąta albo -1) albo None: bez zmian."""
        if not t["en"] & 2 or not t["units"] or t["blend"] not in (0x08204920, 0x08204100):
            return None
        p = self.quad(t, T[j]) if self.merge and j == i + 1 and T[j]["R"] is t["R"] else None
        two = p is not None
        if not two:
            p = [self.dec(v, t)[0] for v in t["v"]]
        c, n = self.dec(t["v"][0], t)[1:]
        area = t["area"] * (2 if two else 1)
        iu = 4 + 4 * (n - c)
        uv = [(q[iu] / q[3], q[iu + 1] / q[3]) for q in p]
        eps = 2e-3
        lo, hi = [min(q[a] for q in uv) for a in (0, 1)], [max(q[a] for q in uv) for a in (0, 1)]
        tiles = [range(math.floor(a + eps), max(math.floor(a + eps) + 1, math.ceil(b - eps))) for a, b in zip(lo, hi)]
        if area < self.minpx or len(tiles[0]) * len(tiles[1]) > 12:
            return None
        lw, lh = t["R"].get(0x2DC8, 0) >> 28, t["R"].get(0x2DC8, 0) >> 20 & 15
        ta = abs(sum(a[0] * b[1] - a[1] * b[0] for a, b in zip(uv, uv[1:] + uv[:1]))) / 2 * (1 << lw + lh)
        lod, r = 1, ta / max(area, 1)
        while r > 1:
            r, lod = r / 4, lod + 1
        b = self.bands(t, lod)
        if b is None or sum((x[1] - x[0]) * (x[3] - x[2]) for x in b) > .92:
            return None
        self.tris += 1 + two
        out = []
        for v0, v1, u0, u1 in [(y + v0, y + v1, x + u0, x + u1) for y in tiles[1] for x in tiles[0] for v0, v1, u0, u1 in b]:
            q = p
            for ax, cc, s in ((1, v0, 1), (1, v1, -1), (0, u0, 1), (0, u1, -1)):
                if s * ((lo if s > 0 else hi)[ax] - cc) < 0 and len(q) > 2:
                    q = self.cut(q, iu + ax, cc, s)
            if len(q) < 3:
                continue
            w = [self.enc(x, c, n) for x in q]
            out.append(("tri3", h & ~0xFE00 | 0x8000, tuple(w[0] + w[1] + w[2])))
            out += [("tri1", h & ~0xFE00 | 0x3800, tuple(x)) for x in w[3:]]
            self.outtri += len(w) - 2
        return out, j if two else -1


def alpha_kind(f, cache, R):
    """2: wszystkie poziomy tekstury jednostki 0 nieprzezroczyste, 1: tylko alfa 0 i pełna, 0: pośrednia."""
    fm = R.get(0x2D00, 0) >> 10 & 63
    if fm in (0x20, 0x21, 0x24):
        return 2
    if fm not in (0x22, 0x23, 0x25) or R.get(0x2D0C, 0) >> 11 & 3:
        return 0
    lv = levels(R, 0)
    key = (fm, tuple(lv))
    if key not in cache:
        sz, sh, mask = {0x22: (2, 15, 1), 0x23: (2, 12, 15), 0x25: (4, 24, 255)}[fm]
        s = set()
        for a, p, h, w in lv:
            for y in range(h):
                row = f.fb[a + y * p:a + y * p + w * sz]
                s |= {x >> sh & mask for x in struct.unpack("<%d%s" % (len(row) // sz, "H" if sz == 2 else "I"), row)}
        cache[key] = 2 if s <= {mask} else 1 if s <= {0, mask} else 0
    return cache[key]


def variants(f):
    ac = {}
    a255 = lambda t: all(v[4 if t["fmt"] & 0x8000 else 3] >> 24 == 255 for v in t["v"])

    def zero(t):                                # test alfa > 0 przy mieszaniu z alfą źródła
        if t["en"] & 2 and t["blend"] in (0x08204920, 0x08204100) and not t["en"] & 0x8000:
            return t["en"] | 0x8000, 0x80000000

    def opaque(t):
        if t["en"] & 2 and t["blend"] == 0x08204920 and a255(t) and (not t["units"] or alpha_kind(f, ac, t["R"]) == 2):
            return t["en"] & ~3, t["at"]
    lod = lambda i, r, v: v & ~0x03000000 | (1 << 24 if v >> 24 & 3 == 2 else v & 0x03000000) if r in (0x2D30, 0x2D34) else v
    out = [("pelna", dict()), ("pelna, powtorka", dict()), ("nozyczki 1x1", dict(scissor=True)),
           ("bez Clear koloru", dict(noclear="c")), ("bez Clear Z", dict(noclear="z"))]
    nb = [i for i, t in f.T.items() if t["en"] & 2]
    bl = [i for i, t in f.T.items() if not t["en"] & 2]
    out += [("bez trojkatow z mieszaniem", dict(drop=frozenset(nb))), ("bez trojkatow bez mieszania", dict(drop=frozenset(bl)))]
    full = f.build()
    clear = [i for i, (k, h, d) in enumerate(f.pk) if any(0x2100 <= a < 0x2200 for a, v, m in capdec.writes(k, h, d))]
    p, n = f.with_state(zero)
    out += [("test alfa > 0 przy mieszaniu", dict(pk=p))]
    print("   test alfa: dodatkowych zapisów stanu %d" % n)
    p, n = f.with_state(opaque)
    out += [("bez mieszania dla nieprzezr. tekstur", dict(pk=p))]
    print("   nieprzezroczyste: dodatkowych zapisów stanu %d" % n)
    p, n = f.rotated()
    out += [("obrocone wierzcholki", dict(pk=p))]
    print("   obrót: %d trójkątów z trzech na jeden wierzchołek" % n)
    out += [("bez trojliniowego", dict(reg=lod)),
            ("bez drugiej tekstury", dict(reg=lambda i, r, v: v & ~0x200 if r == 0x2C04 else v)),
            ("bez obu tekstur", dict(reg=lambda i, r, v: v & ~0x600 if r == 0x2C04 else v)),
            ("bez mieszania", dict(reg=lambda i, r, v: v & ~2 if r == 0x2C04 else v)),
            ("bez ditheringu", dict(reg=lambda i, r, v: v & ~1 if r == 0x2C04 else v)),
            ("bez mgly i specular", dict(reg=lambda i, r, v: v & ~12 if r == 0x2C04 else v)),
            ("bez testu alfa", dict(reg=lambda i, r, v: v & ~0x8000 if r == 0x2C04 else v)),
            ("dwa razy (drugi raz tylko widoczne)", dict(pk=f.pk + [x for i, x in enumerate(f.pk) if i not in set(clear)]))]
    for name, kw in (("wyciete: prostokat", dict(bbox=True)), ("wyciete: 4 pasy", dict(nb=4)), ("wyciete: 8 pasow", dict(nb=8)),
                     ("wyciete: 8 pasow, od 1000 px", dict(nb=8, minpx=1000)), ("wyciete: 4 pasy, od 4000 px", dict(nb=4, minpx=4000))):
        c = Clip(f, **kw)
        p = c.run()
        print("   %s: %d trójkątów -> %d" % (name, c.tris, c.outtri))
        out += [(name, dict(pk=p))]
        if kw == dict(nb=8):
            out += [("8 pasow i test alfa > 0", dict(pk=alpha_test(f, p)))]
    return out


def alpha_test(f, pk):
    """Test alfa > 0 przy mieszaniu z alfą źródła, dopisany do każdego zapisu stanu (dla pociętych klatek)."""
    out, R = [], dict(f.R0)
    st = [None]
    for k, h, d in pk:
        for a, v, m in capdec.writes(k, h, d):
            R[a] = v
        if k in ("tri1", "tri3"):
            en, bl = R.get(0x2C04, 0), R.get(0x2C3C, 0)
            want = (en | 0x8000, 0x80000000) if en & 2 and bl in (0x08204920, 0x08204100) and not en & 0x8000 else (en, R.get(0x2C34, 0))
            have = st[0] or (en, R.get(0x2C34, 0))
            if want != have:
                out += [packet(0x2C34, want[1]), packet(0x2C04, want[0])]
            st[0] = want
        elif any(a in (0x2C04, 0x2C34) for a, v, m in capdec.writes(k, h, d)):
            st[0] = None
        out.append((k, h, d))
    return out


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("out")
    a.add_argument("base")
    a.add_argument("-k", "--frame", type=int)
    a.add_argument("-r", "--regs", help="WZÓR innej klatki, z której wziąć brakujące rejestry")
    a.add_argument("-v", "--variants", default="")
    a = a.parse_args()
    f, name = Frame(a.base, a.frame, Frame(a.regs) if a.regs else None), os.path.basename(a.base)
    print("%s klatka %d: trójkątów %d, tekstury %d KB, grup w AGP %d" % (
        name, f.i, len(f.T), len(f.page) * 4, f.agp))
    vs = variants(f)
    if a.variants:
        vs = [vs[int(x)] for x in a.variants.split(",")]
    save(os.path.join(a.out, name), f, [(n, f.build(**kw)) for n, kw in vs])


def save(path, f, lists):
    with open(path + ".frm", "wb") as o:
        o.write(b"FRM1" + struct.pack("<I", len(lists)))
        for n, (w, rel) in lists:
            assert len(w) * 4 <= 3 << 20, "lista dłuższa niż 3 MB"
            o.write(n.encode("ascii", "replace")[:47].ljust(48, b"\0") + struct.pack("<II", len(w), len(rel)))
            o.write(struct.pack("<%dI" % len(w), *w))
            o.write(struct.pack("<%dI" % len(rel), *[x | s << 28 for x, s in rel]))
    open(path + ".tex", "wb").write(f.tex())
    print("   list %d, najdłuższa %d słów, plik %d KB" % (len(lists), max(len(x[1][0]) for x in lists), os.path.getsize(path + ".frm") >> 10))


if __name__ == "__main__":
    main()
