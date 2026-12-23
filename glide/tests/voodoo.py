#!/usr/bin/env python3
"""Rysuje klatkę zapisaną opcją trace=N (GLTRACE.BIN) według wzorów Voodoo i porównuje z naszym zrzutem.

  voodoo.py ZAPIS [-k KROK] [-o OBRAZ.png] [-s ZRZUT.png] [-p X,Y ...] [-l]

  -k  co który piksel w obu osiach (domyślnie 2)
  -s  nasz zrzut tej samej klatki (shot= tak dobrane, że powstaje plik fN): na obrazie od lewej nasz,
      wzorzec i różnica, a na wyjściu udział pikseli różnych o więcej niż 24/255
  -p  historia piksela (współrzędne ekranu, y w dół): każdy trójkąt, który go pokrywa
  -l  stany klatki z liczbą trójkątów i polem

Pominięte: rozmycie poziomów mipmap, tekstura szczegółów, wygładzanie krawędzi, zapis wprost do bufora.
Uruchamiać przez python3 -I.
"""
import argparse
import math
import os
import struct
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import imgcmp

FMT = {0: "332", 1: "yiq", 2: "a8", 3: "i8", 4: "ai44", 5: "p8", 8: "8332", 9: "ayiq", 10: "565",
       11: "1555", 12: "4444", 13: "ai88", 14: "ap88"}
STATE = struct.Struct("<5i5iII20BHhII4h64s")
S_NAMES = ("delta0 itrgb bsrc bdst atest aref zmode zfunc zmask cull dither rgbmask amask origin chroma "
           "stwhint").split()
TMU = struct.Struct("<I20Bf")
T_NAMES = ("lsmall llarge aspect fmt evenodd valid minf magf cs ct mip lodblend ncc rf rfac af afac rinv "
           "ainv iter").split()


class Obj:
    pass


def state(d):
    s, i = Obj(), 48
    v = struct.unpack_from("<10iII", d, 0)
    s.cc, s.ac, s.konst, s.itargb = v[:5], v[5:10], v[10], v[11]
    for n in S_NAMES:
        setattr(s, n, d[i])
        i += 1
    s.fogmode, s.zbias, s.chromaval, s.fogcolor, s.x0, s.y0, s.x1, s.y1 = struct.unpack_from("<HhII4h", d, i)
    s.fog = d[i + 20:i + 84]
    s.keymax, s.crange = struct.unpack_from("<IB", d, i + 84) if len(d) >= i + 89 else (0, 0)
    return s


def tmu(d):
    t = Obj()
    v = TMU.unpack_from(d)
    t.addr, t.bias = v[0], v[-1]
    for n, x in zip(T_NAMES, v[1:-1]):
        setattr(t, n, x)
    t.key = struct.unpack_from("<II", d, 28) if len(d) >= 37 and d[36] else None     # TEXCHROMA
    return t


def clamp(v):
    return 0 if v < 0 else 255 if v > 255 else v


def wrap(i, n, mode):
    """mode: 0 powtarzanie, 1 brzeg, 2 powtarzanie z odbiciem (Glide 3.x)."""
    return min(max(i, 0), n - 1) if mode == 1 else i % n if not mode or not i // n & 1 else n - 1 - i % n


def wcode(oow):
    """Głębia W Voodoo: 4 bity wykładnika, 12 mantysy; część całkowita 1/w ma 16 bitów i się zawija."""
    v = int(oow * 4294967296.0) & 0xFFFFFFFFFFFF
    if v >> 32:
        return 0
    if v < 65536:
        return 0xFFFF
    e = 32 - v.bit_length()
    return min(0xFFFF, (e << 12 | (~v >> (19 - e) & 0xFFF)) + 1)


CMP = (lambda a, b: False, lambda a, b: a < b, lambda a, b: a == b, lambda a, b: a <= b,
       lambda a, b: a > b, lambda a, b: a != b, lambda a, b: a >= b, lambda a, b: True)


def combine(func, fac, inv, loc, la, oth, oa, ta, trgb):
    """Kombiner f·(other − local) + Y dla jednej składowej (0-255)."""
    if func == 0:
        c = 0.0
    elif func == 1:
        c = loc
    elif func == 2:
        c = la
    else:
        k = fac & 7
        f = (0.0, loc, oa, la, ta, trgb)[k] if k < 6 else 0.0
        if fac & 8:
            f = 255.0 - f
        c = f / 255.0 * ((0.0 if func in (9, 16) else oth) - (loc if func in (6, 7, 8, 9, 16) else 0.0))
        if func in (4, 7, 9):
            c += loc
        elif func in (5, 8, 16):
            c += la
    c = clamp(c)
    return 255.0 - c if inv else c


class Voodoo:
    def __init__(self, d, step):
        magic, self.frame, self.w, self.h, self.cfmt, self.tmus, tb, self.ss, self.ts, self.vs = \
            struct.unpack_from("<4s9I", d, 0)
        assert magic == b"G2T\0" and self.vs == 60, "to nie jest GLTRACE.BIN"
        self.d, self.pos, self.k = d, 40, step
        self.mem = []
        for _ in range(self.tmus):
            self.mem.append(bytearray(d[self.pos:self.pos + tb]))
            self.pos += tb
        self.pal = {}
        self.cache = {}
        self.xs, self.ys = range(step // 2, self.w, step), range(step // 2, self.h, step)
        n = len(self.xs) * len(self.ys)
        self.col, self.z = [(0.0, 0.0, 0.0)] * n, [None] * n   # None: głębia z poprzedniej klatki
        self.warn, self.tri, self.stats, self.watch = set(), 0, {}, []

    def note(self, s):
        if s not in self.warn:
            self.warn.add(s)
            print("uwaga:", s)

    def argb(self, v):
        r, g, b, a = {0: (16, 8, 0, 24), 1: (0, 8, 16, 24), 2: (24, 16, 8, 0), 3: (8, 16, 24, 0)}[self.cfmt]
        return v >> r & 255, v >> g & 255, v >> b & 255, v >> a & 255

    # ---- tekstury

    def level(self, u, t, lod):
        """Teksele poziomu jako lista (r, g, b, a) oraz szerokość i wysokość w pamięci."""
        key = (u, t.addr, t.llarge, t.aspect, t.fmt, t.evenodd, t.ncc, lod, t.key)
        r = self.cache.get(key)
        if r:
            return r
        bpp, off = (1 if t.fmt < 8 else 2), t.addr
        for q in range(t.llarge, lod + 1):
            big = 256 >> q
            w = big if t.aspect <= 3 else max(1, big >> (t.aspect - 3))
            h = big if t.aspect >= 3 else max(1, big >> (3 - t.aspect))
            sw = max(w, 2) if big > 1 or bpp == 1 or t.aspect != 3 else w
            sw = max(w, 2)
            if q < lod and t.evenodd >> (q & 1) & 1:
                off += sw * h * bpp
        m, f, out = self.mem[u], FMT.get(t.fmt, "?"), []
        p = self.pal.get((u, 0)) if f in ("p8", "ap88") else self.pal.get((u, 1 + (t.ncc & 1)))
        for i in range(sw * h):
            a = off + i * bpp
            v = 0 if a + bpp > len(m) else m[a] if bpp == 1 else m[a] | m[a + 1] << 8
            if f == "565":
                c = ((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31, 255)
            elif f == "1555":
                c = ((v >> 10 & 31) * 255 // 31, (v >> 5 & 31) * 255 // 31, (v & 31) * 255 // 31, 255 * (v >> 15))
            elif f == "4444":
                c = ((v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17, (v >> 12) * 17)
            elif f == "ai88":
                c = (v & 255,) * 3 + (v >> 8,)
            elif f == "i8":
                c = (v, v, v, 255)
            elif f == "a8":
                c = (v,) * 4
            elif f == "ai44":
                c = ((v & 15) * 17,) * 3 + ((v >> 4) * 17,)
            elif f in ("332", "8332"):
                c = ((v >> 5 & 7) * 255 // 7, (v >> 2 & 7) * 255 // 7, (v & 3) * 85, v >> 8 if bpp == 2 else 255)
            elif p:
                q = p[v & 255]
                c = (q & 255, q >> 8 & 255, q >> 16 & 255, v >> 8 if bpp == 2 else 255)
            else:
                c = (255, 0, 255, 255)
            if t.key and all(t.key[0] >> b & 255 <= x <= t.key[1] >> b & 255 for x, b in zip(c, (16, 8, 0))):
                c = (0, 0, 0, 0)
            out.append(tuple(map(float, c)))
        r = self.cache[key] = (out, sw, w, h)
        return r

    def texel(self, u, t, s, v, lod):
        """s, t w skali 256 dłuższego boku."""
        lod += t.bias
        near = t.minf == 0 if lod > t.llarge else t.magf == 0
        q = t.llarge if t.mip == 0 else min(max(int(math.floor(lod)), t.llarge), t.lsmall)
        if t.lodblend:
            self.note("mieszanie poziomów mipmap zastąpione najbliższym")
        while q < t.lsmall and not t.evenodd >> (q & 1) & 1:
            q += 1
        px, sw, w, h = self.level(u, t, q)
        x, y = s / (1 << q), v / (1 << q)

        def at(i, j):
            i, j = wrap(i, w, t.cs), wrap(j, h, t.ct)
            return px[j * sw + i]
        if near:
            return at(int(math.floor(x)), int(math.floor(y)))
        x -= .5
        y -= .5
        i, j = int(math.floor(x)), int(math.floor(y))
        fx, fy = x - i, y - j
        a, b, c, e = at(i, j), at(i + 1, j), at(i, j + 1), at(i + 1, j + 1)
        return tuple((a[n] * (1 - fx) + b[n] * fx) * (1 - fy) + (c[n] * (1 - fx) + e[n] * fx) * fy
                     for n in range(4))

    # ---- trójkąt

    def shade(self, s, tm, it, st):
        """Kolor i alfa przed mgłą. it: (r, g, b, a), st: [(s, t, lod)] jednostek."""
        o = (0.0, 0.0, 0.0, 0.0)
        for u in range(self.tmus - 1, -1, -1):
            t = tm[u]
            if not t.valid or (t.rf == 0 and t.af == 0):
                l = (0.0,) * 4
            else:
                l = self.texel(u, t, *st[u])
            if t.rf > 2 and t.rfac & 7 in (4, 5):
                self.note("współczynnik szczegółu albo LOD w kombinerze TMU")
            rgb = [combine(t.rf, t.rfac, t.rinv, l[n], l[3], o[n], o[3], 0.0, 0.0) for n in range(3)]
            o = (*rgb, combine(t.af, t.afac, t.ainv, l[3], l[3], o[3], o[3], 0.0, 0.0))
        k = self.argb(s.konst)
        f, fac, lo, ot, inv = s.ac
        if lo > 1 or s.cc[2] > 1:
            self.note("local z głębi")
        al = it[3] if lo != 1 else k[3]
        ao = (it[3], o[3], k[3])[ot] if ot < 3 else 0.0
        a = combine(f, fac, inv, al, al, ao, ao, o[3], o[3])
        f, fac, lo, ot, inv = s.cc
        cl = k if lo == 1 else it
        co = (it, o, k)[ot] if ot < 3 else (0.0,) * 4
        if s.chroma or s.crange:
            lo, hi = self.argb(s.chromaval), self.argb(s.keymax if s.crange else s.chromaval)
            if all(a <= int(x + .5) <= b for x, a, b in zip(co, lo[:3], hi[:3])):
                return None
        return [combine(f, fac, inv, cl[n], al, co[n], ao, o[3], o[n]) for n in range(3)] + [a], o

    def fog(self, s, c, oow, ia, coord):
        m = s.fogmode & 255
        if m == 1:
            f = ia
        elif m in (2, 4):                       # 4: współrzędna mgły zamiast 1/w (Glide 3.x)
            oow = coord if m == 4 else oow
            w = 1 / oow if oow > 0 else 65535.0
            tw = lambda i: 2.0 ** (3 + (i >> 2)) / (8 - (i & 3))
            i = 0
            while i < 62 and tw(i + 1) <= w:
                i += 1
            x = min(max((w - tw(i)) / (tw(i + 1) - tw(i)), 0.0), 1.0)
            f = s.fog[i] + (s.fog[i + 1] - s.fog[i]) * x
        else:
            return c
        k = self.argb(s.fogcolor)
        return [clamp((0.0 if s.fogmode & 0x100 else c[n] * (255 - f) / 255)
                      + (0.0 if s.fogmode & 0x200 else k[n] * f / 255)) for n in range(3)] + [c[3]]

    def triangle(self, s, tm, v):
        self.tri += 1
        # układ bierze 12 bitów części całkowitej i 4 ułamka (gry dodają 3 << 18, żeby zaokrąglić współrzędne)
        snap = lambda c: ((round(c * 16) + 32768 & 0xFFFF) - 32768) / 16
        (ax, ay), (bx, by), (cx, cy) = [(snap(p[0]), snap(p[1])) for p in v]
        area = (ax - bx) * (by - cy) - (bx - cx) * (ay - by)
        if not area or (s.cull == 1 and area < 0) or (s.cull == 2 and area > 0):
            return
        flip = s.origin == 1
        if flip:
            ay, by, cy = self.h - ay, self.h - by, self.h - cy
        y0, y1 = (self.h - s.y1, self.h - s.y0) if flip else (s.y0, s.y1)
        det = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay)
        sg = 1 if det > 0 else -1
        # krawędzie: e(x, y) = A·x + B·y + C, dodatnie wewnątrz
        ed = []
        for (px, py), (qx, qy) in (((bx, by), (cx, cy)), ((cx, cy), (ax, ay)), ((ax, ay), (bx, by))):
            A, B = -(qy - py) * sg, (qx - px) * sg
            ed.append((A, B, -(A * px + B * py), A > 0 or (A == 0 and B > 0)))
        inv = 1 / abs(det)
        k, xs, ys = self.k, self.xs, self.ys
        lo = lambda c, o: max(0, math.ceil((c - .5 - o) / k))
        i0, i1 = lo(max(min(ax, bx, cx), s.x0), xs[0]), min(len(xs), lo(min(max(ax, bx, cx), s.x1), xs[0]) + 1)
        j0, j1 = lo(max(min(ay, by, cy), y0), ys[0]), min(len(ys), lo(min(max(ay, by, cy), y1), ys[0]) + 1)
        plane = lambda n: [p[n] if p[n] == p[n] else 0.0 for p in v]    # NaN: pole, którego gra nie ustawiła
        zmode, cmpz, W = s.zmode, CMP[s.zfunc & 7], len(xs)
        ww, zz, rr, gg, bb, aa, fc = (plane(n) for n in (8, 6, 3, 4, 5, 7, 2))
        hint = s.stwhint
        tx = [(plane(9), plane(10), plane(11) if hint & 2 else ww)]
        tx.append((plane(12), plane(13), plane(14) if hint & 8 else tx[0][2]) if hint & 16
                  else tx[0][:2] + (plane(14) if hint & 8 else tx[0][2],))
        need = [tm[u].valid and (tm[u].rf or tm[u].af) for u in range(self.tmus)]
        for j in range(j0, j1):
            y = ys[j] + .5
            if not y0 <= ys[j] < y1:
                continue
            for i in range(i0, i1):
                x = xs[i] + .5
                e = [A * x + B * y + C for A, B, C, _ in ed]
                if e[0] < 0 or e[1] < 0 or e[2] < 0 or not s.x0 <= xs[i] < s.x1 or \
                        any(q == 0 and not r[3] for q, r in zip(e, ed)):
                    continue
                l0, l1, l2 = e[0] * inv, e[1] * inv, e[2] * inv
                # stała w całym trójkącie wychodzi dokładnie, jak w iteratorze układu (1/w = 65536 się zawija)
                mix = lambda p: p[0] if p[0] == p[1] == p[2] else p[0] * l0 + p[1] * l1 + p[2] * l2
                oow, n = mix(ww), j * W + i
                z = wcode(oow) if zmode in (2, 4) else min(max(int(mix(zz)), 0), 65535)
                if zmode in (1, 2):
                    z = min(max(z + s.zbias, 0), 65535)
                zsrc = s.zbias & 0xFFFF if zmode > 2 else z
                hot = self.watch and (xs[i], ys[j]) in self.watch
                if zmode and self.z[n] is not None and not cmpz(zsrc, self.z[n]):
                    if hot:
                        print("  %5d  głębia %04x za %04x" % (self.tri, zsrc, self.z[n]))
                    continue
                st = []
                for u in range(self.tmus):
                    if not need[u]:
                        st.append(None)
                        continue
                    S, T, Q = tx[u]
                    q = mix(Q) or 1e-9
                    a, b = mix(S) / q, mix(T) / q
                    gx = [ed[m][0] * inv for m in range(3)]
                    gy = [ed[m][1] * inv for m in range(3)]
                    d = lambda P, g: P[0] * g[0] + P[1] * g[1] + P[2] * g[2]
                    m = max((((d(S, g) - a * d(Q, g)) / q) ** 2 + ((d(T, g) - b * d(Q, g)) / q) ** 2) for g in (gx, gy))
                    st.append((a, b, .5 * math.log2(m) if m > 0 else -8.0))
                it = tuple(clamp(mix(p)) for p in (rr, gg, bb, aa))
                if s.delta0:                        # kolor ze stałej, w wierzchołkach śmieci
                    it = (s.itargb >> 16 & 255, s.itargb >> 8 & 255, s.itargb & 255, it[3])
                r = self.shade(s, tm, it, st)
                if r is None:
                    continue
                c, tex = r
                if not CMP[s.atest & 7](int(c[3] + .5), s.aref):
                    continue
                c = self.fog(s, c, oow, it[3], mix(fc))
                dst = self.col[n]
                sa = c[3] / 255

                def factor(code, other, m):
                    f = (0.0, sa, other[m] / 255, 1.0)[code & 3]
                    return min(sa, 0.0) if code == 15 else 1.0 - f if code & 4 else f
                res = tuple(clamp(c[m] * factor(s.bsrc, dst, m) + dst[m] * factor(s.bdst, c, m)) for m in range(3))
                res = (int(res[0]) >> 3) * 255 / 31, (int(res[1]) >> 2) * 255 / 63, (int(res[2]) >> 3) * 255 / 31
                if hot:
                    print("  %5d  cc %s ac %s bl %d,%d z %04x teksel %s kolor wierzchołków %s -> %s, było %s; %s" % (
                        self.tri, "/".join(map(str, s.cc)), "/".join(map(str, s.ac)), s.bsrc, s.bdst, z,
                        tuple(map(int, tex)), tuple(map(int, it)), tuple(map(int, res)), tuple(map(int, dst)),
                        "; ".join("TMU%d %x %dx%d %s st %d,%d lod %.1f" % (
                            u, tm[u].addr, 256 >> tm[u].llarge, 256 >> tm[u].llarge, FMT.get(tm[u].fmt), *st[u])
                            for u in range(self.tmus) if st[u])))
                if s.rgbmask:
                    self.col[n] = res
                if s.zmask and zmode:
                    self.z[n] = z

    def run(self, draw=True):
        d, p, s, tm = self.d, self.pos, None, None
        while p < len(d):
            k, p = d[p], p + 1
            if k == 83:                             # S
                s = state(d[p:p + self.ss])
                tm = [tmu(d[p + self.ss + u * self.ts:p + self.ss + (u + 1) * self.ts]) for u in range(2)]
                p += self.ss + 2 * self.ts
            elif k == 84:                           # T
                v = [struct.unpack_from("<15f", d, p + 60 * i) for i in range(3)]
                p += 180
                key = "cc %s ac %s bl %d,%d at %d/%d z %d/%d/%d bias %d cull %d ck %d fog %x %s" % (
                    "/".join(map(str, s.cc)), "/".join(map(str, s.ac)), s.bsrc, s.bdst, s.atest, s.aref, s.zmode,
                    s.zfunc, s.zmask, s.zbias, s.cull, s.chroma, s.fogmode,
                    " ".join("t%d %s f %d/%d c %d/%d mip %d rgb %d/%d a %d/%d" % (
                        u, FMT.get(t.fmt), t.minf, t.magf, t.cs, t.ct, t.mip, t.rf, t.rfac, t.af, t.afac)
                        for u, t in enumerate(tm[:self.tmus]) if t.valid))
                q = self.stats.setdefault(key, [0, 0.0])
                q[0] += 1
                q[1] += abs((v[1][0] - v[0][0]) * (v[2][1] - v[0][1]) - (v[2][0] - v[0][0]) * (v[1][1] - v[0][1])) / 2
                if draw:
                    self.triangle(s, tm, v)
            elif k == 67:                           # C
                x0, y0, x1, y1, col, c565, dep, z = struct.unpack_from("<4i4I", d, p)
                p += 32
                c = ((c565 >> 11) * 255 / 31, (c565 >> 5 & 63) * 255 / 63, (c565 & 31) * 255 / 31)
                for j, y in enumerate(self.ys):
                    for i, x in enumerate(self.xs):
                        if x0 <= x < x1 and y0 <= y < y1:
                            if col:
                                self.col[j * len(self.xs) + i] = c
                            if dep:
                                self.z[j * len(self.xs) + i] = z
            elif k == 68:                           # D
                u, off, n = struct.unpack_from("<3I", d, p)
                self.mem[u][off:off + n] = d[p + 12:p + 12 + n]
                p += 12 + n
                self.cache.clear()
            elif k == 80:                           # P
                u, w = struct.unpack_from("<2I", d, p)
                self.pal[u, w] = struct.unpack_from("<256I", d, p + 8)
                p += 1032
                self.cache.clear()
            elif k == 76:
                self.note("gra pisała do bufora wprost")
            else:
                raise SystemExit("nieznany rekord %d w %d" % (k, p - 1))


def main():
    a = argparse.ArgumentParser()
    a.add_argument("trace")
    a.add_argument("-k", type=int, default=2)
    a.add_argument("-o")
    a.add_argument("-s")
    a.add_argument("-p", nargs="*", default=[])
    a.add_argument("-l", action="store_true")
    a = a.parse_args()
    v = Voodoo(open(a.trace, "rb").read(), 1 if a.p else a.k)
    if a.p:                                         # tylko wskazane piksele
        v.watch = [tuple(map(int, q.split(","))) for q in a.p]
        for q in v.watch:
            print("piksel %d,%d" % q)
            w = Voodoo(v.d, 1)
            w.xs, w.ys, w.watch = range(q[0], q[0] + 1), range(q[1], q[1] + 1), [q]
            w.col, w.z = [(0.0, 0.0, 0.0)], [None]
            w.run()
            print("  wynik", tuple(map(int, w.col[0])))
        return
    v.run(not a.l)
    if a.l:
        for k, (n, s) in v.stats.items():
            print("%5d trójkątów %9d px  %s" % (n, s, k))
        return
    W, H = len(v.xs), len(v.ys)
    ref = [bytes(int(x + .5) for x in c) for c in v.col]
    rows = [b"".join(ref[y * W:(y + 1) * W]) for y in range(H)]
    if a.s:
        w, h, px = imgcmp.png(a.s)
        our = [b"".join(px[(y * w + x) * 3:(y * w + x) * 3 + 3] for x in v.xs) for y in v.ys]
        dif = [bytes(min(255, 4 * abs(p - q)) for p, q in zip(o, r)) for o, r in zip(our, rows)]
        bad = sum(max(abs(o[i + n] - r[i + n]) for n in range(3)) > 24 for o, r in zip(our, rows) for i in range(0, 3 * W, 3))
        print("klatka %d: różnych pikseli %.2f%% (%d z %d)" % (v.frame, 100 * bad / W / H, bad, W * H))
        rows = [o + r + q for o, r, q in zip(our, rows, dif)]
        W *= 3
    if a.o:
        imgcmp.png_write(a.o, W, H, b"".join(rows))


main()
