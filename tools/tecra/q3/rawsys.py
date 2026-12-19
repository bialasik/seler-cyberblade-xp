#!/usr/bin/env python3
"""Różnice systematyczne pełnych zrzutów (fullshot): piksele zgodne we wszystkich przebiegach
wzorca i we wszystkich badanych, a różne między grupami. Szum (piksele niezgodne w grupie)
odpada. Wypisuje liczbę na klatkę, największą różnicę kanału i kilka przykładów.

    python3 -I tools/tecra/q3/rawsys.py --ref A B [..] -- X Y [..]
"""
import argparse
import os
import struct


def chan(v):
    return ((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31


def load(d, n):
    b = open(os.path.join(d, n), 'rb').read()
    return struct.unpack('<%dH' % (len(b) // 2), b)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--ref', nargs='+', required=True)
    ap.add_argument('--w', type=int, default=1024)
    ap.add_argument('--show', type=int, default=6)
    ap.add_argument('runs', nargs='+')
    a = ap.parse_args()
    total = 0
    for n in sorted(os.listdir(a.ref[0])):
        if not n.lower().endswith('.raw'):
            continue
        R = [load(d, n) for d in a.ref]
        T = [load(d, n) for d in a.runs]
        out = []
        for i in range(len(R[0])):
            r = R[0][i]
            t = T[0][i]
            if r != t and all(x[i] == r for x in R) and all(x[i] == t for x in T):
                out.append((i % a.w, i // a.w, r, t,
                            max(abs(p - q) for p, q in zip(chan(r), chan(t)))))
        total += len(out)
        md = max((o[4] for o in out), default=0)
        ex = ' '.join(f'({x},{y}) {r:#06x}->{t:#06x}' for x, y, r, t, _ in out[:a.show])
        print(f'{n}: systematycznych {len(out)}, największa różnica kanału {md} {ex}')
    print('razem', total)


if __name__ == '__main__':
    main()
