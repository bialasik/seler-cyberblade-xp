#!/usr/bin/env python3
"""Porównanie pełnych zrzutów Fnnnnn.RAW (opcja ICD fullshot, RGB565 albo z --bpp 32 XRGB8888,
1024x768, wiersze od góry) z dwóch katalogów: liczba różnych pikseli, obrys, największa różnica
kanału (0-255).
Z --bmp KATALOG zapisuje dla każdej klatki BMP: obraz A z różnicami na czerwono.

    python3 -I tools/tecra/q3/rawdiff.py [--w 1024] [--bpp 32] [--bmp OUT] KATALOG_A KATALOG_B
"""
import argparse
import os
import struct


def chan16(v):
    return ((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31


def chan32(v):
    return (v >> 16) & 255, (v >> 8) & 255, v & 255


chan = chan16


def save_bmp(path, w, h, a, mask):
    row = (w * 3 + 3) & ~3
    out = bytearray(54 + row * h)
    struct.pack_into('<2sIHHIIiiHHIIiiII', out, 0, b'BM', len(out), 0, 0, 54, 40, w, h, 1, 24,
                     0, row * h, 2835, 2835, 0, 0)
    for y in range(h):
        o = 54 + (h - 1 - y) * row
        for x in range(w):
            i = y * w + x
            r, g, b = (255, 0, 0) if mask[i] else tuple(c // 2 for c in chan(a[i]))
            out[o + 3 * x:o + 3 * x + 3] = bytes((b, g, r))
    with open(path, 'wb') as f:
        f.write(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--w', type=int, default=1024)
    ap.add_argument('--bpp', type=int, choices=(16, 32), default=16)
    ap.add_argument('--bmp')
    ap.add_argument('a')
    ap.add_argument('b')
    args = ap.parse_args()
    if args.bpp == 32:
        global chan
        chan = chan32
    size, code = (2, 'H') if args.bpp == 16 else (4, 'I')
    for name in sorted(os.listdir(args.a)):
        if not name.lower().endswith('.raw') or not os.path.exists(os.path.join(args.b, name)):
            continue
        da = open(os.path.join(args.a, name), 'rb').read()
        db = open(os.path.join(args.b, name), 'rb').read()
        n = min(len(da), len(db)) // size
        h = n // args.w
        a = struct.unpack('<%d%s' % (n, code), da[:size * n])
        b = struct.unpack('<%d%s' % (n, code), db[:size * n])
        mask = [x != y and chan(x) != chan(y) for x, y in zip(a, b)]
        idx = [i for i, m in enumerate(mask) if m]
        if idx:
            xs = [i % args.w for i in idx]
            ys = [i // args.w for i in idx]
            md = max(max(abs(p - q) for p, q in zip(chan(a[i]), chan(b[i]))) for i in idx)
            print(f'{name}: różnych {len(idx)}, obrys x {min(xs)}..{max(xs)} y {min(ys)}..{max(ys)},'
                  f' największa różnica kanału {md}')
        else:
            print(f'{name}: bez różnic')
        if args.bmp and idx:
            os.makedirs(args.bmp, exist_ok=True)
            save_bmp(os.path.join(args.bmp, name[:-4] + '.bmp'), args.w, h, a, mask)


if __name__ == '__main__':
    main()
