#!/usr/bin/env python3
"""Obrazy testów 3dfx z sdk.sh: ta sama scena przez glide2x.dll i glide3x.dll.
  sdkcmp.py A.img B.img KATALOG [arkusz.png]     obrazy i różnice do KATALOG; uruchamiać przez python3 -I"""
import multiprocessing
import os
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import imgcmp


def job(a):
    n, x, y, out = a
    for k, i in (("a", x), ("b", y)):
        if i:
            imgcmp.png_write(os.path.join(out, "%s_%s.png" % (n, k)), *i)
    if not x or not y:
        return n, "tylko %s" % ("pierwszy" if x else "drugi")
    return n, imgcmp.compare(x, y, 8, 0.0005, False, os.path.join(out, n + "_diff.png"))[0]


def half(i, w=320, h=240):
    if not i:
        return [b"\0" * w * 3] * h
    iw, ih, d = i
    return [b"".join(d[(y * ih // h * iw + x * iw // w) * 3:][:3] for x in range(w)) for y in range(h)]


if __name__ == "__main__":
    a, b, out = imgcmp.unpack(sys.argv[1]), imgcmp.unpack(sys.argv[2]), sys.argv[3]
    os.makedirs(out, exist_ok=True)
    names = sorted(set(a) | set(b))
    with multiprocessing.get_context("fork").Pool() as p:
        for n, s in p.imap(job, [(n, a.get(n), b.get(n), out) for n in names], 1):
            print("%-6s %s" % (n, s))
    if len(sys.argv) > 4:                       # pary obok siebie, trzy w wierszu
        rows = []
        for k in range(0, len(names), 3):
            c = [half(i, 213, 160) for n in names[k:k + 3] for i in (a.get(n), b.get(n))]
            c += [[b"\0" * 639] * 160] * (6 - len(c))
            rows += [b"\xff\xff\xff".join(r[:639] for r in line) for line in zip(*c)] + [b"\xff" * (6 * 639 + 15)] * 2
        imgcmp.png_write(sys.argv[4], len(rows[0]) // 3, len(rows), b"".join(rows))
