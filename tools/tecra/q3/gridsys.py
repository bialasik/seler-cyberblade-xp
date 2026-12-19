#!/usr/bin/env python3
"""Różnice systematyczne próbek GRID.BIN: próbki zgodne we wszystkich przebiegach wzorca
(--ref, co najmniej dwa), różne w badanym przebiegu. Szum gry (próbki niezgodne we wzorcu)
odpada. Obszar komunikatów konsoli (--msg, domyślnie 512x100) liczony osobno.

    python3 -I tools/tecra/q3/gridsys.py --ref A.bin B.bin C.bin -- X.bin [Y.bin ...]
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gridcmp  # noqa: E402

N = gridcmp.N


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--ref', nargs='+', required=True)
    ap.add_argument('--last', type=int, default=1346)
    ap.add_argument('--msg', default='512x100')
    ap.add_argument('--show', type=int, default=12)
    ap.add_argument('runs', nargs='+')
    args = ap.parse_args()
    mw, mh = (int(x) for x in args.msg.split('x'))
    ref = [gridcmp.load(p)[-args.last:] for p in args.ref]
    n = min(len(r) for r in ref)
    for path in args.runs:
        run = gridcmp.load(path)[-n:]
        inmsg, out, noisy = 0, [], 0
        for k in range(n):
            _, w, h, px, py, _ = ref[0][k]
            sx, sy = w // N, h // N
            for i in range(N * N):
                vals = {r[k][5][i] for r in ref}
                if len(vals) > 1:
                    noisy += 1
                    continue
                v = vals.pop()
                if run[k][5][i] == v:
                    continue
                x, y = px + (i % N) * sx, py + (i // N) * sy
                if x < mw and y < mh:
                    inmsg += 1
                else:
                    out.append((k, x, y, v, run[k][5][i]))
        maxd = max((max(abs(p - q) for p, q in zip(gridcmp.chan(a), gridcmp.chan(b)))
                    for _, _, _, a, b in out), default=0)
        small = sum(1 for _, _, _, a, b in out
                    if max(abs(p - q) for p, q in zip(gridcmp.chan(a), gridcmp.chan(b))) <= 16)
        print(f'{os.path.basename(path)}: systematycznych poza komunikatami {len(out)}'
              f' (w tym do 16/255: {small}, największa różnica kanału {maxd}),'
              f' w obszarze komunikatów {inmsg} (szum wzorca {noisy})')
        for k, x, y, a, b in out[:args.show]:
            print(f'  klatka {k} ({x},{y}) {a:#06x} -> {b:#06x}')


if __name__ == '__main__':
    main()
