#!/usr/bin/env python3
"""Kolejność rysowania w jednej klatce D3D z zapisu list (CAPDUMP.EXE): grupy trójkątów o tym samym stanie.

    python3 -I tools/tecra/nfs3/drawseq.py ZAPIS.cap KLATKA [ile_pierwszych] [ile_ostatnich]
"""
import os
import sys
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import capdec
fl = capdec.fl
hdr, recs = capdec.records(open(sys.argv[1], "rb").read())
want = int(sys.argv[2])
na, nb = (int(sys.argv[3]) if len(sys.argv) > 3 else 60), (int(sys.argv[4]) if len(sys.argv) > 4 else 40)
st, R, fr, seq = {}, {}, -1, []
for r in recs:
    if fr > want:
        break
    for k, h, d, n in capdec.packets(r["words"], st):
        for a, v, m in capdec.writes(k, h, d):
            R[a] = v
        if fr != want or k not in ("tri3", "tri1") or st["fmt"] & 0xE000 != 0xE000:
            continue
        vw = capdec.vertex_words(st["fmt"])
        key = (R.get(0x2C04, 0), R.get(0x2C3C, 0), R.get(0x2C28, 0) >> 29, R.get(0x2D50, 0), R.get(0x2D00, 0) >> 10 & 63,
               1 << (R.get(0x2DC8, 0) >> 28), st["fmt"] & 0xFF)
        if not seq or seq[-1][0] != key:
            seq.append([key, 0, [1e9, 1e9, 1e9], [-1e9] * 3, set()])
        s = seq[-1]
        s[1] += 1
        for j in range(0, len(d) - vw + 1, vw):
            for i in range(3):
                x = fl(d[j + i])
                s[2][i], s[3][i] = min(s[2][i], x), max(s[3][i], x)
            s[4].add(d[j + 4] >> 24)
    if r["id"] == 0x203:
        fr += 1
print("grup stanu w klatce: %d, trójkątów %d" % (len(seq), sum(s[1] for s in seq)))
for i, s in enumerate(seq):
    if na <= i < len(seq) - nb:
        continue
    k = s[0]
    print("%4d n=%-4d %08x %s z=%d tex=%06x fmt=%02x %3d%s  x %5.0f..%-5.0f y %5.0f..%-5.0f z %.4f..%.4f alfa %d..%d" % (
        i, s[1], k[0], "ADD " if k[1] & 0xFFFF == 0x4100 else "alfa", k[2], k[3], k[4], k[5], "" if k[6] == 0x20 else " LINIE",
        s[2][0], s[3][0], s[2][1], s[3][1], s[2][2], s[3][2], min(s[4] or {0}), max(s[4] or {0})))
