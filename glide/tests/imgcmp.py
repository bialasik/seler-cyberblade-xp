#!/usr/bin/env python3
"""Porównanie obrazów CONFORM.EXE (CT.IMG) ze wzorcami RetroGPU (PNG).

  imgcmp.py WZORCE KATALOG MANIFEST TEST...    KATALOG/ct.img; obrazy i różnice zapisuje obok jako PNG

Reguła jak w RetroGPU: oba obrazy w RGB565, piksel zgodny, gdy żaden kanał nie różni się o więcej
niż tol; krawędzie wzorca pominięte (edge); obraz zgodny, gdy niezgodnych jest najwyżej frac.
Uruchamiać przez python3 -I.
"""
import json
import os
import struct
import sys
import zlib


def png(path):
    d = open(path, "rb").read()
    assert d[:8] == b"\x89PNG\r\n\x1a\n", path
    pos, idat, plte = 8, b"", None
    while pos < len(d):
        n, t = struct.unpack(">I4s", d[pos:pos + 8])
        c = d[pos + 8:pos + 8 + n]
        if t == b"IHDR":
            w, h, bits, ctype, _, _, inter = struct.unpack(">IIBBBBB", c)
        elif t == b"PLTE":
            plte = c
        elif t == b"IDAT":
            idat += c
        pos += 12 + n
    assert bits == 8 and ctype in (2, 3, 6) and not inter, (bits, ctype, inter)
    bpp = {2: 3, 3: 1, 6: 4}[ctype]
    raw, st = zlib.decompress(idat), w * bpp
    out, prev = bytearray(), bytearray(st)
    for y in range(h):
        f = raw[y * (st + 1)]
        r = bytearray(raw[y * (st + 1) + 1:(y + 1) * (st + 1)])
        if f == 1:
            for i in range(bpp, st):
                r[i] = (r[i] + r[i - bpp]) & 255
        elif f == 2:
            for i in range(st):
                r[i] = (r[i] + prev[i]) & 255
        elif f == 3:
            for i in range(st):
                r[i] = (r[i] + (((r[i - bpp] if i >= bpp else 0) + prev[i]) >> 1)) & 255
        elif f == 4:
            for i in range(st):
                a = r[i - bpp] if i >= bpp else 0
                b, c = prev[i], prev[i - bpp] if i >= bpp else 0
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                r[i] = (r[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        out += r
        prev = r
    if ctype == 3:
        out = b"".join(plte[i * 3:i * 3 + 3] for i in out)
    elif ctype == 6:
        out = b"".join(out[i:i + 3] for i in range(0, len(out), 4))
    return w, h, bytes(out)


def png_write(path, w, h, rgb):
    def ch(t, c):
        return struct.pack(">I", len(c)) + t + c + struct.pack(">I", zlib.crc32(t + c))
    raw = b"".join(b"\0" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                           + ch(b"IDAT", zlib.compress(raw, 6)) + ch(b"IEND", b""))


def unpack(path):
    """CT.IMG -> {nazwa: (szerokość, wysokość, rgb)}"""
    d, pos, out = open(path, "rb").read(), 0, {}
    while pos + 20 <= len(d):
        m, test, fr, w, h, n = struct.unpack("<2s8sHHHI", d[pos:pos + 20])
        assert m == b"IM"
        q = struct.unpack("<%dH" % (n // 2), d[pos + 20:pos + 20 + n])
        pos += 20 + n
        px, i = [], 0
        while i < len(q):
            c = q[i]
            if c & 0x8000:
                px += [q[i + 1]] * (c & 0x7FFF)
                i += 2
            else:
                px += q[i + 1:i + 1 + c]
                i += 1 + c
        tab = {v: bytes(((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31)) for v in set(px)}
        out["%s_%s" % (test.rstrip(b"\0").decode(), "d" if fr == 99 else fr)] = (w, h, b"".join(tab[v] for v in px))
    return out


def px565(rgb):
    return [(rgb[i] >> 3, rgb[i + 1] >> 2, rgb[i + 2] >> 3) for i in range(0, len(rgb), 3)]


def full(p):
    return (p[0] * 255 // 31, p[1] * 255 // 63, p[2] * 255 // 31)


def compare(ref, got, tol, frac, edge, diff, ignore=()):
    w, h, a = png(ref) if isinstance(ref, str) else ref
    gw, gh, b = got
    if (w, h) != (gw, gh):
        return "ŹLE rozmiar %dx%d" % (gw, gh), 0
    pa, pb = px565(a), px565(b)
    cache = {}
    d = bytearray()
    bad = exact = n = worst = skipped = 0
    sign = [0, 0, 0]
    for i in range(w * h):
        x, y = i % w, i // w
        p, q = pa[i], pb[i]
        if p == q:
            e = 0
        else:
            k = (p, q)
            e = cache.get(k)
            if e is None:
                fp, fq = full(p), full(q)
                e = cache[k] = max(abs(fp[j] - fq[j]) for j in range(3))
        skip = any(x0 <= x < x1 and y0 <= y < y1 for x0, y0, x1, y1 in ignore)
        if e > tol and edge and not skip:
            fp = full(p)
            for j in ((i + 1) if x + 1 < w else i, (i - 1) if x else i,
                      (i + w) if y + 1 < h else i, (i - w) if y else i):
                fj = full(pa[j])
                if max(abs(fp[c] - fj[c]) for c in range(3)) > 24:
                    skip = True
                    break
        if skip:
            skipped += 1
            if diff:
                d += b"\x28\x28\x60"
            continue
        n += 1
        exact += not e
        worst = max(worst, e)
        bad += e > tol
        for c in range(3):
            sign[c] += q[c] - p[c]
        if diff:
            g = sum(full(p)) // 6
            d += b"\xff\0\0" if e > tol else bytes((g, g, g))
    ok = bad <= frac * max(n, 1)
    if diff and bad:
        png_write(diff, w, h, bytes(d))
    return "%s niezgodnych %d (%.3f%%), najwięcej %d, identycznych %.1f%%, pominięte krawędzie %d, średnia różnica RGB565 %+.2f %+.2f %+.2f" % (
        "OK " if ok else "ŹLE", bad, 100.0 * bad / max(n, 1), worst, 100.0 * exact / max(n, 1), skipped,
        sign[0] / n, sign[1] / n, sign[2] / n), ok


# Nasze odstępstwa od manifestu. t04: układ sam ustawia trójkąty z pozycji w szesnastych piksela;
# inaczej niż Voodoo wypadają tylko piksele o środku najwyżej 1/16 piksela od krawędzi (0,08%).
# Tak samo ocenia RetroGPU karty S3, Radeon i NV30.
# Wzorzec liczy sam test i zapisuje go jako następny obraz (t_tmu.c).
PAIRS = {"t30", "t33", "t34", "t35", "t36", "t37", "t38", "t39", "t40",
         "t50", "t51", "t52", "t53", "t54", "t55", "t57", "t58", "t60", "t61", "t62", "t63", "t64"}
OURS = {"t04": {"edge": True},
        # Voodoo 1 nie liczy mgły ze współrzędnej Z, sterownik Voodoo 3 tak (dolne dwa paski)
        # gamma początkowa: Voodoo 1 ma 1,7, sterownik Voodoo 3 1,3
        "t22": {"frames": {"t22_d.png": {"gate": False}}},
        "t17": {"frames": {"t17_0.png": {"ignore": [[0, 240, 640, 460]]}}}}


def job(a):
    name, ref, got, path, o = a
    if got:
        png_write(path + ".png", *got)
    if not ref:
        return name, "bez wzorca", True
    if not got:
        return name, "brak wyniku", False
    s, ok = compare(ref, got, o["tol"], o["frac"], o["edge"], path + "_diff.png", o.get("ignore", ()))
    if not o.get("gate", True):
        ok = True
    return name, s, ok


def main(a):
    import multiprocessing
    refs, out, man = a[:3]
    if any(x.startswith("--v3") for x in a):  # komórki DELTA0: w 3.x nie ma grConstantColorValue4
        OURS["t13"] = {"frames": {"t13_0.png": {"ignore": [[324, 9, 426, 121], [114, 126, 216, 238]]}}}
    a = [x for x in a if not x.startswith("--")]
    m = json.load(open(man))
    got = unpack(os.path.join(out, "ct.img"))
    jobs = []
    for t in a[3:]:
        if t in PAIRS:
            for k in range(0, 100, 2):
                n = "%s_%d" % (t, k)
                if n in got:
                    jobs.append((n, got["%s_%d" % (t, k + 1)], got[n], os.path.join(out, n), {**m["_default"], **OURS.get(t, {})}))
            continue
        d = os.path.join(refs, t)
        have = [f[:-4] for f in os.listdir(d) if f.endswith(".png")] if os.path.isdir(d) else []
        for n in sorted(set(have) | {g for g in got if g.startswith(t + "_")}):
            o = {**m["_default"], **m.get(t, {}), **OURS.get(t, {})}
            o.update(o.get("frames", {}).get(n + ".png", {}))
            jobs.append((n, os.path.join(d, n + ".png") if n in have else None, got.get(n), os.path.join(out, n), o))
    fails = 0
    with multiprocessing.get_context("fork").Pool() as p:
        for n, s, ok in p.imap(job, jobs, 1):
            print("%-8s %s" % (n, s))
            fails += not ok
    print("obrazów %d, niezgodnych %d" % (len(jobs), fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
