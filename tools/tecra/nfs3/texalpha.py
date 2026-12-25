#!/usr/bin/env python3
"""texalpha.py: ile tekstur rysowanych z mieszaniem jest naprawdę nieprzezroczystych (docs-pl/44, krok 3b).

    python3 -I tools/tecra/nfs3/texalpha.py KATALOG/NAZWA [...]

Czyta NAZWA.cap (listy klatek, CAPDUMP) oraz NAZWA-1.fb i NAZWA-2.fb (pamięć karty przed zapisem list i po nim,
FBDUMP; oba zbiera nfsrun.py -t). Dla każdego trójkąta z teksturą sprawdza alfę wszystkich tekseli tekstury oraz
samego prostokąta, z którego trójkąt czyta (z marginesem jednego teksela na filtr). Podaje pole w ekranach na klatkę.
Tekstura, której treść różni się między zrzutami, jest liczona osobno jako zmienna.
"""
import array
import os
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import capdec
import mkframe
ALPHA = {0x22: ("1555", 2, 15, 1), 0x23: ("4444", 2, 12, 15), 0x25: ("8888", 4, 24, 255), 0x21: ("565", 2, 0, 0),
         0x24: ("X888", 4, 0, 0)}
SCREEN = 1024 * 768


class Tex:
    """Alfa tekstury z pamięci karty: tablica wierszy 0 (zero), 1 (pośrednia), 2 (pełna)."""
    def __init__(self, fb, key):
        addr, fmt, pitch, lw, lh = key
        self.key, self.w, self.h = key, 1 << lw, 1 << lh
        self.name, size, shift, mask = ALPHA[fmt]
        raw = [bytes(fb[0][addr + y * pitch:addr + y * pitch + self.w * size]) for y in range(self.h)]
        self.same = all(raw[y] == bytes(fb[1][addr + y * pitch:addr + y * pitch + self.w * size]) for y in range(self.h))
        self.rows = []
        for r in raw:
            px = array.array("H" if size == 2 else "I", r)
            self.rows.append(bytes(2 if (p >> shift & mask) == mask else 1 if p >> shift & mask else 0 for p in px))
        n = [sum(r.count(k) for r in self.rows) for k in (0, 1, 2)]
        self.zero, self.part, self.full = (x / (self.w * self.h) for x in n)
        self.black = not any(any(r) for r in raw)

    def kind(self):
        if not self.same:
            return "zmienna"
        return "nieprzezroczysta" if self.full == 1 else "wycięcia (alfa 0/1)" if not self.part else "półprzezroczysta"

    def region_opaque(self, uv):
        a = [min(p[i] for p in uv) for i in (0, 1)]
        b = [max(p[i] for p in uv) for i in (0, 1)]
        x0, y0, x1, y1 = (int(a[0] * self.w // 1) - 1, int(a[1] * self.h // 1) - 1, int(b[0] * self.w // 1) + 1,
                          int(b[1] * self.h // 1) + 1)
        xs = {x % self.w for x in range(x0, min(x1, x0 + self.w - 1) + 1)}
        return all(self.rows[y % self.h][x] == 2 for y in range(y0, min(y1, y0 + self.h - 1) + 1) for x in xs)


def triangles(R, fmt, pk):
    """(klucz tekstury, stan, pole, alfa wierzchołków 255, UV) dla każdego trójkąta; dekodowanie jak w mkframe.annotate."""
    T = {t["i"]: t for t in mkframe.annotate(R, fmt, pk)}
    R, slot = dict(R), [None] * 3
    for i, (k, h, d) in enumerate(pk):
        for a, v, m in capdec.writes(k, h, d):
            R[a] = v
        if k == "fmt":
            fmt = h & 0x7FFFFF
        if k not in ("tri3", "tri1") or fmt & 0xFF != 0x20:
            continue
        vw, ci = capdec.vertex_words(fmt), 4 if fmt & 0x8000 else 3
        vs = [d[j:j + vw] for j in range(0, len(d) - vw + 1, vw)]
        if k == "tri3" and len(vs) == 3:
            slot = vs
        elif vs:
            c = h & 0xFE00
            slot = [slot[2], slot[1], vs[0]] if c == 0x7000 else [slot[0], slot[2], vs[0]] if c == 0x3800 \
                else [slot[1], vs[0], slot[2]]
        t = T.get(i)
        if not t or None in slot:
            continue
        key = uv = None
        if t["tex"]:
            assert not R.get(0x2D0C, 0) >> 11 & 3, "tekstura w AGP"
            key = (R[0x2D50], R[0x2D00] >> 10 & 63, R[0x2D80] >> 16 & 0x1FFF, R[0x2DC8] >> 28, R[0x2DC8] >> 20 & 15)
            uv = [(capdec.fl(v[ci + 1]), capdec.fl(v[ci + 2])) for v in slot]
        yield key, t, uv


def main():
    for base in sys.argv[1:]:
        fb = [memoryview(open("%s-%d.fb" % (base, i), "rb").read()) for i in (1, 2)]
        fr = [f for f in mkframe.frames(base + ".cap") if f]
        tex, tot, cand, use = {}, {}, {}, {}
        for f in fr:
            for key, t, uv in triangles(*f):
                blend, a = bool(t["en"] & 2), t["area"] / SCREEN / len(fr)
                if key is None:
                    c = "bez tekstury, " + ("z mieszaniem" if blend else "bez mieszania")
                elif not blend:
                    c = "z teksturą, bez mieszania"
                elif not t["alfa"]:
                    c = "z teksturą, inne mieszanie niż alfa (np. dodawanie)"
                elif not t["a255"]:
                    c = "z teksturą, przezroczyste wierzchołki"
                else:
                    c = "z teksturą, wierzchołki nieprzezroczyste"
                    if key not in tex:
                        tex[key] = Tex(fb, key)
                    x = tex[key]
                    k = (x.name, x.kind())
                    q = cand.setdefault(k, [set(), 0, 0.0, 0.0])
                    q[0].add(key)
                    q[1] += 1 / len(fr)
                    q[2] += a
                    if x.kind() != "nieprzezroczysta" and x.same and a and x.region_opaque(uv):
                        q[3] += a
                    use[key] = use.get(key, 0) + a
                tot[c] = tot.get(c, 0) + a
        print("== %s: klatek %d" % (os.path.basename(base), len(fr)))
        for c, a in sorted(tot.items(), key=lambda q: -q[1]):
            print("  %-60s %.3f ekranu" % (c, a))
        print("  tekstury przy nieprzezroczystych wierzchołkach:")
        for (n, k), q in sorted(cand.items(), key=lambda q: -q[1][2]):
            print("    %-5s %-20s tekstur %3d, trójkątów %6.0f, pole %.3f%s" % (
                n, k, len(q[0]), q[1], q[2], ", w tym z nieprzezroczystego kawałka %.3f" % q[3] if q[3] else ""))
        print("  największe z przezroczystymi tekselami:")
        for key in sorted((k for k in use if tex[k].full < 1), key=lambda k: -use[k])[:8]:
            x = tex[key]
            print("    %06x %s %dx%d pole %.3f: alfa 0 %.2f%%, pośrednia %.2f%%, pełna %.2f%%%s%s" % (
                key[0], x.name, x.w, x.h, use[key], 100 * x.zero, 100 * x.part, 100 * x.full,
                "" if x.same else ", ZMIENNA", ", same zera" if x.black else ""))


if __name__ == "__main__":
    main()
