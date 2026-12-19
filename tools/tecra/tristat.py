#!/usr/bin/env python3
"""Statystyka trójkątów w zapisie list oryginału (CAPDUMP.EXE, capdec.py), na znacznik testu.

    python3 -I tools/tecra/tristat.py CAP.BIN

Kolumny: słowa w próbce, trójkąty (trzy nowe / jeden nowy wierzchołek), słowa na trójkąt razem
z komendą, udział komend z bitem cullingu (16) i drugiej tekstury (4), formaty (słowa na
wierzchołek: liczba), udział słów stanu, czas układu z modelu TRICOST (narysowany trójkąt
max(345 ns, 23,3 ns na słowo), docs/33 D0.2) i minimum 345 ns na trójkąt.
"""
import os
import sys, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import capdec
if len(sys.argv) != 2:
    raise SystemExit(__doc__)
data = open(sys.argv[1], 'rb').read()
hdr, recs = capdec.records(data)
bym = collections.defaultdict(list)
for r in recs:
    bym[r['mark']].extend(r['words'])
tot = collections.Counter()
print("zn  słowa  trójk  3new 1new  sł/tri  cull%  2tex%  fmt(słów/wierzch.)  stan%  model_us  min_us")
for m in sorted(bym):
    ws = bym[m]; st = {}
    n = n3 = n1 = cull = tex2 = 0; trw = 0; fmts = collections.Counter(); model = 0.0; other = 0
    for kind, h, d, note in capdec.packets(ws, st):
        if kind.startswith('tri'):
            w = 1 + len(d)
            n += 1; trw += w
            n3 += kind == 'tri3'; n1 += kind == 'tri1'
            cull += bool(h & 0x10000); tex2 += bool(h & 0x10)
            fmts[capdec.vertex_words(st.get('fmt', 0))] += 1
            model += max(345.0, 23.3 * w)
        else:
            other += 1 + len(d)
    if not n:
        continue
    tot['n'] += n; tot['w'] += len(ws); tot['trw'] += trw; tot['model'] += model; tot['min'] += 345 * n
    tot['other'] += other
    print("%2d %6d %6d %5d %4d %6.1f %5.0f %5.0f  %-18s %5.0f %8.0f %7.0f" % (m, len(ws), n, n3, n1, trw / n,
          100 * cull / n, 100 * tex2 / n, ",".join("%d:%d" % kv for kv in fmts.most_common(3)),
          100 * other / len(ws), model / 1000, 345 * n / 1000))
print("razem: trójkąty %d, słowa %d, sł/tri %.1f, stan %.0f%% słów, model %.0f us, minimum %.0f us (%.0f%%)" % (
    tot['n'], tot['w'], tot['trw'] / tot['n'], 100 * tot['other'] / tot['w'], tot['model'] / 1000, tot['min'] / 1000,
    100 * tot['min'] / tot['model']))
print("dane całego przebiegu: %.0f MB (zapisane + pominięte)" % ((hdr['used'] + hdr['dropped']) / 1e6))
