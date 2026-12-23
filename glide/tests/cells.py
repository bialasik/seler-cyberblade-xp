#!/usr/bin/env python3
"""t30: które pola się nie zgadzają. cells.py CT.IMG [klatka]      uruchamiać przez python3 -I"""
import os
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import imgcmp

NAMES = ("MULTIPLY ADD SUBTRACT OTHER DECAL ONE O*(1-L) O*La O*(1-La) O*Oa BLEND(La) BLEND(1-La) BLEND(Oa) "
         "ADDSMOOTH MUL,a=L ZERO").split()
got = imgcmp.unpack(sys.argv[1])
for fr in ([int(sys.argv[2])] if len(sys.argv) > 2 else [0, 2]):
    a, b = got["t30_%d" % fr][2], got["t30_%d" % (fr + 1)][2]
    print("klatka %d: odsetek niezgodnych pikseli (największa różnica); przykład układ/wzorzec" % fr)
    for k in range(16):
        s = "%-12s" % NAMES[k]
        for view in range(3):
            x0, y0, bad, worst, ex = 8 + k % 8 * 80, 8 + (view * 2 + k // 8) * 80, 0, 0, ""
            for y in range(y0 + 4, y0 + 64, 8):         # środki tekseli
                for x in range(x0 + 4, x0 + 64, 8):
                    o = (y * 640 + x) * 3
                    p, q = a[o:o + 3], b[o:o + 3]
                    e = max(abs(p[i] - q[i]) for i in range(3))
                    worst = max(worst, e)
                    if e > 24:
                        bad += 1
                        ex = ex or " %02x%02x%02x/%02x%02x%02x" % (tuple(p) + tuple(q))
            s += " | %3d%% (%3d)%-14s" % (bad * 100 // 64, worst, ex)
        print(s)
