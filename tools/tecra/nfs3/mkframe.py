#!/usr/bin/env python3
"""mkframe.py: z zapisu list (CAPDUMP.EXE) robi listy jednej klatki w wariantach dla FRAMEBENCH.EXE (docs-pl/33).

    python3 -I tools/tecra/nfs3/mkframe.py WYNIK.BIN ZAPIS.cap:KLATKA[:etykieta] ...

Adresy koloru, Z i tekstur przechodzą na pamięć poza ekranem należącą do testu (FRAMEBENCH dodaje jej początek,
tablica relokacji). Treści tekstur nie ma w zapisie: test wypełnia je bielą z alfą 1, więc test alfa nic nie odrzuca.
Warianty zmieniają po jednej rzeczy, a różnica czasu mówi, ile ona kosztuje układ. Zapisy Flipa są usuwane.
Plik: "FRM1", liczba list; każda: nazwa 48 B, liczba słów, liczba relokacji, słowa, relokacje (indeks | przesunięcie << 28).
"""
import math
import os
import struct
import sys
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import capdec
fl = capdec.fl
NOP = 0xFF800000
SURF = 1920 * 1920 * 2


def reg(r):
    return 0x7F88000F | ((r - 0x2000) // 4) << 4


def frames(path, loose=False):
    """Klatki bez dziur: (rejestry na początku, format, pakiety). loose: także te, w których zmienił się znacznik (mogą mieć dziury)."""
    hdr, recs = capdec.records(open(path, "rb").read())
    st, R, cur, out, r0, f0, lm = {}, {}, [], [], None, 0, None
    for r in recs:
        for k, h, d, n in capdec.packets(r["words"], st):
            for a, v, m in capdec.writes(k, h, d):
                R[a] = v
            cur.append((k, h, tuple(d)))
        if r["id"] == 0x203:
            out.append((r0, f0, cur) if r0 is not None and (loose or lm == r["mark"]) else None)
            cur, r0, f0, lm = [], dict(R), st.get("fmt", 0), r["mark"]
    return out


def annotate(R, fmt, pk):
    """Każdemu trójkątowi stan i cechy; każdemu zapisowi 0x2C04 i rozmiaru tekstury jego trójkąty."""
    R, slot, tris = dict(R), [None] * 3, []
    for i, (k, h, d) in enumerate(pk):
        for a, v, m in capdec.writes(k, h, d):
            R[a] = v
            R[(a, "i")] = i
        if k == "fmt":
            fmt = h & 0x7FFFFF
        if k not in ("tri3", "tri1") or fmt & 0xFF != 0x20:
            continue
        vw, ci = capdec.vertex_words(fmt), 4 if fmt & 0x8000 else 3     # x, y, [z], 1/w, kolor, [u, v]
        vs = [d[j:j + vw] for j in range(0, len(d) - vw + 1, vw)]
        if k == "tri3" and len(vs) == 3:
            slot = vs
        elif vs:
            c = h & 0xFE00
            slot = [slot[2], slot[1], vs[0]] if c == 0x7000 else [slot[0], slot[2], vs[0]] if c == 0x3800 \
                else [slot[1], vs[0], slot[2]]
        if None in slot:
            continue
        p = [(fl(v[0]), fl(v[1])) for v in slot]
        area = abs((p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[1][1] - p[0][1]) * (p[2][0] - p[0][0])) / 2
        n, lod = R.get(0x2DC8, 0) >> 28, 0.0
        if fmt & 0xC00 and vw >= ci + 3 and area > 0.01:
            t = [(fl(v[ci + 1]), fl(v[ci + 2])) for v in slot]
            ta = abs((t[1][0] - t[0][0]) * (t[2][1] - t[0][1]) - (t[1][1] - t[0][1]) * (t[2][0] - t[0][0])) / 2 * 4 ** n
            lod = max(0.0, math.log2(max(ta, 1e-9) / area) / 2) if math.isfinite(ta) else 0.0
        tris.append(dict(i=i, en=R.get(0x2C04, 0), eni=R.get((0x2C04, "i"), -1), alfa=R.get(0x2C3C, 0) & 0xFFFF == 0x4920,
                         a255=all(v[ci] >> 24 == 255 for v in slot), tf=R.get(0x2D00, 0) >> 10 & 63, n=n, area=area, lod=lod,
                         ti=R.get((0x2DC8, "i"), -1), tex=bool(R.get(0x2C04, 0) & 0x400), z=R.get(0x2C28, 0) >> 29))
    return tris


def build(R0, fmt0, pk, patch=None, drop=frozenset(), scissor=False, noclear=False, z16=False, noclearc=False):
    bpp = 4 if R0[0x2C54] >> 16 != 0x0C11 else 2
    pitch, zp = R0[0x2C54] & 0x1FFF, R0[0x2C28] & 0x1FFF
    zp = 2048 if z16 else zp
    csize = pitch * 768
    zoff, texbase = csize, csize + zp * 768
    span = (SURF - texbase - 0x40000) & ~15
    colors = set()
    for k, h, d in pk:
        colors |= {v for a, v, m in capdec.writes(k, h, d) if a == 0x2C50}
    colors.add(R0.get(0x2C50, -1))
    zaddr = {R0[0x2C24]} | {v for k, h, d in pk for a, v, m in capdec.writes(k, h, d) if a == 0x2C24}
    texlo, isz = 0, [False]
    w, rel = [], []

    def put(r, v):
        """Wartość rejestru po przeniesieniu adresów; None = zapis pominięty."""
        if r in (0x216C, 0x2F10, 0x2FFC):
            return None
        if r == 0x2C50:
            rel.append((len(w), 0))
            return 0
        if r in (0x2C24, 0x2C6C):
            rel.append((len(w), 0))
            return zoff
        if 0x2D50 <= r < 0x2D80:
            rel.append((len(w), 0))
            return texbase + (v - texlo) % span
        if r in (0x2150, 0x2154):
            o = (v & 0x3FFFFF) * 16
            isz[0] = o in zaddr
            o = zoff if isz[0] else 0
            rel.append((len(w), 4))
            if isz[0] and z16:
                v = zp >> 4 << 22
            return (v & 0xFFC00000) | o >> 4
        if z16 and r == 0x2C28:
            return v & ~0x31FFF | zp
        if z16 and r == 0x2124 and isz[0]:
            return v & ~0xF00 | 0x100
        if scissor and r == 0x2C80:
            return 0x8001
        if scissor and r == 0x2C84:
            return (v & 0x20000000) | 1
        return v

    base = {0x2C00: 0x10, 0x2C30: 0, 0x2C34: 0x80000000, 0x2C38: 0, 0x2C80: 0x8000 | 768,
            0x2C84: (0x20000000 if bpp == 2 else 0) | 1024, 0x2C94: 0xFFFFFFFF}
    for r, v in R0.items():
        if 0x2C00 <= r < 0x2DE0 and r not in (0x2CBC, 0x2CC0):
            base[r] = v
    for r in sorted(base):
        w.append(reg(r))
        w.append(put(r, patch(-1, r, base[r]) if patch else base[r]))
    w.append(NOP | fmt0)
    for i, (k, h, d) in enumerate(pk):
        if i in drop:
            continue
        ws = capdec.writes(k, h, d)
        if not ws:
            w.append(h)
            w.extend(d)
            continue
        if noclear and any(0x2100 <= a < 0x2200 for a, v, m in ws):
            continue
        if k == "reg" and ws[0][0] in (0x216C, 0x2F10, 0x2FFC):
            continue
        if noclearc and ws[0][0] == 0x2124 and not isz[0]:
            continue
        w.append(h)
        for a, v, m in ws:
            v = patch(i, a, v) if patch else v
            w.append(put(a, v))
    while len(w) & 3:
        w.append(NOP)
    return w, rel


def opaque_textures(R0, fmt0, pk, base):
    """Pakiety klatki z mieszaniem wyłączonym przy trójkątach z naprawdę nieprzezroczystą teksturą (krok 3b).

    Alfa tekseli z pamięci karty zapisanej razem z listami (BASE-1.fb, BASE-2.fb). Zwraca funkcję: gasnące bity
    0x2C04 → pakiety z dodanymi zapisami tego rejestru; dodaje je też tam, gdzie gra stanu nie zmieniała."""
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import texalpha
    fb, tex, idx = [memoryview(open("%s-%d.fb" % (base, i), "rb").read()) for i in (1, 2)], {}, {}
    for key, t, uv in texalpha.triangles(R0, fmt0, pk):
        if key and t["alfa"] and t["a255"]:
            x = tex.setdefault(key, None) or texalpha.Tex(fb, key)
            tex[key] = x
            idx[t["i"]] = x.kind() == "nieprzezroczysta"

    def make(clear):
        want = cur = R0.get(0x2C04, 0)
        out, n = [], 0
        for i, (k, h, d) in enumerate(pk):
            for a, v, m in capdec.writes(k, h, d):
                if a == 0x2C04:
                    want = cur = v
            if k in ("tri3", "tri1"):
                v = want & ~clear if idx.get(i) else want
                if v != cur:
                    out.append(("reg", reg(0x2C04), (v,)))
                    cur, n = v, n + 1
            out.append((k, h, d))
        print("  krok 3b: trójkątów bez mieszania %d, dodatkowych zmian stanu %d" % (sum(idx.values()), n))
        return out
    return make


def variants(R0, fmt0, pk, base=None):
    T = annotate(R0, fmt0, pk)
    byen, bytex = {}, {}        # grupy trójkątów według ostatniego zapisu 0x2C04 i rozmiaru tekstury
    for t in T:
        byen.setdefault(t["eni"], []).append(t)
        bytex.setdefault(t["ti"], []).append(t)
    blend_ok = {i for i, q in byen.items() if all(t["a255"] and t["alfa"] and t["tf"] in (0x22, 0x25) or not t["tex"] and t["a255"] and t["alfa"] for t in q)}

    def en(clear, only=None):
        return lambda i, r, v: v & ~clear if r == 0x2C04 and (only is None or i in only) else v

    lod = {}
    for i, q in bytex.items():
        s = sum(t["area"] for t in q)
        lod[i] = int(sum(t["area"] * t["lod"] for t in q) / s + 0.5) if s > 0 else 0

    def size(f):
        """Zmiana log2 rozmiaru tekstury; blok rejestrów rozmiaru leży tuż przed i po 0x2DC8."""
        at = sorted(bytex)

        def p(i, r, v):
            if r not in (0x2D80, 0x2D98, 0x2DB0, 0x2DC8, 0x2DD4, 0x2DD8):
                return v
            j = next((x for x in at if x >= i), None)
            if j is None or not bytex[j][0]["n"]:
                return v
            old = bytex[j][0]["n"]
            n = min(old, f(j, old))
            if r == 0x2D80:
                p0 = v >> 16 & 0x1FFF
                return (v & 0xE000FFFF) | max(16, p0 >> (old - n)) << 16
            if r in (0x2D98, 0x2DB0):
                return n << 28 | (1 << n) << 16
            if r == 0x2DC8:
                return n << 28 | n << 20 | (v & 0xFFFF)
            return (4096 >> n) * 0x10001
        return p

    def drop(f):
        return frozenset(t["i"] for t in T if f(t))
    part = lambda f: {i for i in blend_ok if all(f(t) for t in byen[i])}
    a, b = en(0x8002, blend_ok), size(lambda j, o: max(3, o - lod.get(j, 0)))
    ab = lambda i, r, v: b(i, r, a(i, r, v))
    cars = drop(lambda t: t["tex"] and t["en"] & 0x100000 and (t["n"] >= 8 or t["tf"] == 0x23 and t["n"] == 7))
    sky = drop(lambda t: not t["en"] & 0x100000)
    out = [("pelna klatka", {}),
           ("tylko geometria i stan (nozyczki 1x1)", dict(scissor=True)),
           ("bez Clear koloru", dict(noclearc=True)),
           ("mieszanie wyl. dla nieprzezroczystych", dict(patch=a)),
           ("mipmapy (przyblizone na grupe)", dict(patch=b)),
           ("bez samochodow (tekstury 256 i chrom)", dict(drop=cars)),
           ("bez warstw bez Z (niebo, HUD)", dict(drop=sky)),
           ("Z16", dict(z16=True)),
           ("Z16 + mieszanie", dict(z16=True, patch=a)),
           ("Z16 + mipmapy", dict(z16=True, patch=b)),
           ("Z16 + mieszanie + mipmapy", dict(z16=True, patch=ab)),
           ("Z16 + mieszanie + mipmapy, bez Clear koloru", dict(z16=True, patch=ab, noclearc=True)),
           ("Z16 + mieszanie wyl. wszedzie (granica)", dict(z16=True, patch=en(2))),
           ("Z16 + tekstury 8x8 (granica)", dict(z16=True, patch=size(lambda j, o: 3))),
           ("mieszanie wyl.: bez tekstury (niebo)", dict(patch=en(2, part(lambda t: not t["tex"])))),
           ("mieszanie wyl.: niebo i 1555", dict(patch=en(2, part(lambda t: not t["tex"] or t["tf"] == 0x22)))),
           ("Z16 + mieszanie wyl.: niebo", dict(z16=True, patch=en(2, part(lambda t: not t["tex"])))),
           ("Z16 + mieszanie wyl.: niebo i 1555", dict(z16=True, patch=en(2, part(lambda t: not t["tex"] or t["tf"] == 0x22))))]
    # Zapis z opcją opaque: mieszanie wyłączone przez HAL z powrotem włączone; obraz ma być ten sam. Oraz sam dithering.
    hal = lambda bit: lambda i, r, v: v | bit if r == 0x2C04 and not v & 0x402 else v
    out += [("mieszanie, ktore wylaczyl HAL, z powrotem", dict(patch=hal(2))), ("bez mieszania, ale z ditheringiem", dict(patch=hal(1)))]
    # Same trójkąty bez tekstury: pełna klatka odtworzona dwa razy różni się sama z siebie o kilkadziesiąt pikseli.
    tex = drop(lambda t: t["tex"])
    out += [("tylko bez tekstury", dict(drop=tex)),
            ("tylko bez tekstury, mieszanie wyl.", dict(drop=tex, patch=en(2, part(lambda t: not t["tex"]))))]
    if base and os.path.exists(base + "-2.fb"):
        make = opaque_textures(R0, fmt0, pk, base)
        out += [("krok 3b: tekstury nieprzezroczyste", dict(pk=make(2))),
                ("krok 3b i bez testu alfa", dict(pk=make(0x8002)))]
    if os.environ.get("MKFRAME"):       # tylko wybrane warianty, np. MKFRAME=0,14,15; 18-21 to próby opcji opaque, 22,23 krok 3b
        out = [out[int(x)] for x in os.environ["MKFRAME"].split(",")]
    opa = sum(t["area"] for t in T if t["eni"] in blend_ok)
    print("  trójkąty %d, pole %.2f ekranu, z tego do rysowania bez mieszania %.2f; grup stanu %d" % (
        len(T), sum(t["area"] for t in T) / 786432, opa / 786432, len(byen)))
    return [(n, build(R0, fmt0, **{"pk": pk, **kw})) for n, kw in out]


def main():
    lists = []
    for spec in sys.argv[2:]:
        p = spec.split(":")
        fr = frames(p[0])
        i = int(p[1])
        ok = [j for j, f in enumerate(fr) if f]
        if i < 0 or not fr[i]:
            i = ok[len(ok) // 2]
        print("%s: klatki bez dziur %s, biorę %d" % (p[0], ok, i))
        lab = p[2] if len(p) > 2 else "k%d" % i
        for n, (w, rel) in variants(*fr[i], base=p[0][:-4]):
            lists.append(("%s: %s" % (lab, n), w, rel))
    with open(sys.argv[1], "wb") as f:
        f.write(b"FRM1" + struct.pack("<I", len(lists)))
        for n, w, rel in lists:
            assert len(w) * 4 <= 1 << 20, "lista dłuższa niż 1 MB"
            f.write(n.encode("ascii", "replace")[:47].ljust(48, b"\0") + struct.pack("<II", len(w), len(rel)))
            f.write(struct.pack("<%dI" % len(w), *w))
            f.write(struct.pack("<%dI" % len(rel), *[a | s << 28 for a, s in rel]))
    print("%s: list %d, %d KB" % (sys.argv[1], len(lists), os.path.getsize(sys.argv[1]) >> 10))


if __name__ == "__main__":
    main()
