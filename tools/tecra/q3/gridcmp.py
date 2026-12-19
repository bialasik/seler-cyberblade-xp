#!/usr/bin/env python3
"""Porównanie próbek obrazu z GRID.BIN (ICD z grid=1, gl/surf.c) dwóch przebiegów.

    python3 -I tools/tecra/q3/gridcmp.py A.bin B.bin [--last 1346] [--box 256x96]

Rekordy wyrównane od końca (ostatnie --last prezentacji). Liczy próbki RGB565 różne
w obu plikach, osobno w lewym górnym prostokącie --box (komunikaty gry zależne od czasu),
największą różnicę kanału (w skali 0-255) i klatki z największą liczbą różnic.
"""
import argparse
import struct
import sys

N = 32
REC = 5 * 4 + N * N * 2


def load(path):
    data = open(path, 'rb').read()
    if len(data) % REC:
        sys.exit(f'{path}: rozmiar {len(data)} nie jest wielokrotnością {REC}')
    recs = []
    for o in range(0, len(data), REC):
        frame, w, h, px, py = struct.unpack_from('<5I', data, o)
        s = struct.unpack_from(f'<{N * N}H', data, o + 20)
        recs.append((frame, w, h, px, py, s))
    return recs


def chan(v):
    return ((v >> 11) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('a')
    ap.add_argument('b')
    ap.add_argument('--last', type=int, default=1346)
    ap.add_argument('--box', default='256x96')
    ap.add_argument('--top', type=int, default=8)
    args = ap.parse_args()
    bw, bh = (int(x) for x in args.box.split('x'))
    a, b = load(args.a), load(args.b)
    n = min(args.last, len(a), len(b))
    a, b = a[-n:], b[-n:]
    total = inbox = maxd = 0
    per = []
    for k, (ra, rb) in enumerate(zip(a, b)):
        if ra[1:5] != rb[1:5]:
            sys.exit(f'prezentacja {k}: inny rozmiar albo faza ({ra[1:5]} / {rb[1:5]})')
        _, w, h, px, py, sa = ra
        sb = rb[5]
        sx, sy = w // N, h // N
        d = 0
        for i in range(N * N):
            if sa[i] == sb[i]:
                continue
            d += 1
            x, y = px + (i % N) * sx, py + (i // N) * sy
            if x < bw and y < bh:
                inbox += 1
            ca, cb = chan(sa[i]), chan(sb[i])
            maxd = max(maxd, *(abs(p - q) for p, q in zip(ca, cb)))
        total += d
        per.append((d, k))
    print(f'prezentacji {n}, próbek {n * N * N}, różnych {total}, w lewym górnym {bw}x{bh}: {inbox},'
          f' poza nim: {total - inbox}, największa różnica kanału {maxd}')
    worst = sorted(per, reverse=True)[:args.top]
    print('klatki z różnicami (indeks od 0: liczba):',
          ', '.join(f'{k}: {d}' for d, k in worst if d))


if __name__ == '__main__':
    main()
