#!/usr/bin/env python3
"""Dekoder zapisu list komend oryginalnego HAL-a (CAPDUMP.EXE, tools/tecra/tridcap.h).

    python3 -I tools/tecra/capdec.py CAP.BIN                 podsumowanie na znacznik testu
    python3 -I tools/tecra/capdec.py CAP.BIN --regs          do tego zapisy rejestrów na znacznik
    python3 -I tools/tecra/capdec.py CAP.BIN --dump 8 --n 200   pakiety jednego znacznika

Pakiety (docs/03, tabela pakietów list; pewność opisana tam):
  0xFF800000             NOP
  0xFF80_0000 | v        zapis rejestru wierzchołków: v z bitem 0 to komenda trójkąta (0x281C;
                         bity 9-15: 0x8000 = trzy nowe wierzchołki, 0x7000/0x3800/0x4600 = jeden,
                         docs/08), bez bitu 0 format
                         (0x2818, liczba słów wierzchołka; młodszy bajt to rodzaj prymitywu)
  0x7FD0..0x7FD5        opis VB 6046, komenda, format, trójki indeksów, 0x7FD04210
                         (tylko zaobserwowany układ listy trójkątów, docs/25)
  0x7F88_iiiM            zapis rejestru 0x2000 + 4*iii, maska bajtów M, jedno słowo
  0x7F9x / 0x7FAx        zapis 2 albo 3 rejestrów ((bity 20-21) + 1 słów danych): bity 10-19 to
                         indeks pierwszego rejestru, bity 0-4 młodsze 5 bitów indeksu ostatniego,
                         przy trzech rejestrach bity 5-9 młodsze bity środkowego; starsze bity
                         jak u pierwszego (prawdopodobne: zgodne z polami cienia oryginału)
  0x7FB0 | n<<10 | iii   zapis seryjny n słów od rejestru 0x2000 + 4*iii
Słowa wierzchołka: x i y, potem po jednym słowie na każdy zapalony bit 8-15 formatu
(0x8000 z, 0x4000 rhw, 0x2000 kolor, 0x0C00 współrzędne tekstury; prawdopodobne,
zgodne z zapisem `D3DBENCH`; dekoder zgłasza słowa, których nie umie przypisać).
"""
import argparse
import collections
import struct
import sys

RTAG = 0x43455243
NAMES = {0x0501: "ContextCreate", 0x0502: "ContextDestroy", 0x0203: "Flip", 0x0205: "Lock",
         0x0206: "Unlock", 0x0207: "Blt", 0x0705: "DrawPrimitives2", 0x0705 | 0: "DrawPrimitives2"}


def records(data):
    h = struct.unpack_from("<16I", data, 0)
    if h[0] != 0x50414354:
        raise SystemExit("to nie jest zapis TCAP")
    hdr = dict(budget=h[3], used=h[4], dropped=h[5], records=h[6], base=h[9])
    o, end = 64, 64 + h[4]
    out = []
    while o + 32 <= end:
        tag, rid, mark, nw, p0, p1, tsc, extra = struct.unpack_from("<8I", data, o)
        if tag != RTAG:
            break
        out.append(dict(id=rid & 0xFFFF, multi=bool(rid & 0x80000000), mark=mark, extra=extra,
                        words=struct.unpack_from("<%dI" % nw, data, o + 32)))
        o += 32 + nw * 4
    return hdr, out


def vertex_words(fmt):
    return 2 + bin(fmt & 0xFF00).count("1")


def vb_triangles(ws, i):
    """Rozpoznaje zapis emitera 6046. Nie przesądza, czy GPU wykonał pobranie."""
    if len(ws) - i < 12 or any(ws[i+j] >> 16 != 0x7FD0+j for j in range(6)):
        return None
    if ws[i+5] != 0x7FD50000 or ws[i+6] != 0xFFE88081 or ws[i+7] != 0xFFC3E020:
        return None
    k = i+8
    while k < len(ws) and ws[k] <= 0xFFFF:
        k += 1
    count = k-i-8
    if not count or count % 3 or k == len(ws) or ws[k] != 0x7FD04210:
        return None
    addr = (ws[i+1] & 0xFFFF) | ((ws[i+2] & 0xFFFF) << 16)
    fields = (ws[i+3] & 0xFFFF) | ((ws[i+4] & 0xFFFF) << 16)
    stride = (ws[i] >> 11 & 31) * 4
    note = f"VB={addr:08x} krok={stride} mapa={fields:08x} trójkąty={count//3}"
    return k+1, note


def packets(ws, state):
    """Rozbiór słów na pakiety: lista (rodzaj, nagłówek, dane, uwaga)."""
    i, n = 0, len(ws)
    out = []
    while i < n:
        w = ws[i]
        if w >> 16 == 0x7FD0 and (vb := vb_triangles(ws, i)):
            end, note = vb
            out.append(("vbtri", w, ws[i+1:end], note))
            i = end
        elif w == 0xFF800000:
            out.append(("nop", w, (), ""))
            i += 1
        elif (w & 0xFF800000) == 0xFF800000:
            v = w & 0x7FFFFF
            if not v & 1:
                state["fmt"] = v
                out.append(("fmt", w, (), "format, %d słów na wierzchołek" % vertex_words(v)))
                i += 1
            else:
                # gniazda (docs/08): 0x8000 trzy nowe; 0x7000, 0x3800, 0x4600 jeden nowy
                nv = 3 if v & 0x8000 else 1 if v & 0x7E00 else 0
                k = nv * vertex_words(state.get("fmt", 0))
                out.append(("tri%d" % nv, w, ws[i + 1:i + 1 + k], ""))
                i += 1 + k
        elif (w & 0xFFF00000) == 0x7FB00000:
            cnt = (w >> 10) & 0x3FF
            out.append(("burst", w, ws[i + 1:i + 1 + cnt], "0x%04X x %d" % (0x2000 + 4 * (w & 0x3FF), cnt)))
            i += 1 + cnt
        elif (w & 0xFFFF0000) == 0x7F880000:
            out.append(("reg", w, ws[i + 1:i + 2], "0x%04X" % (0x2000 + 4 * ((w >> 4) & 0xFFF))))
            i += 2
        elif (w & 0xFF800000) == 0x7F800000 and ((w >> 20) & 0xF) in (8, 9, 0xA):
            cnt = ((w >> 20) & 3) + 1
            out.append(("multi", w, ws[i + 1:i + 1 + cnt], ""))
            i += 1 + cnt
        else:
            out.append(("?", w, (), "nieznane słowo"))
            i += 1
    return out


def multi_regs(h):
    """Rejestry pakietu 0x7F9x/0x7FAx w kolejności słów danych."""
    cnt = ((h >> 20) & 3) + 1
    first = (h >> 10) & 0x3FF
    page = first & ~0x1F
    idx = [first]
    if cnt >= 3:
        idx.append(page | ((h >> 5) & 0x1F))
    if cnt >= 2:
        idx.append(page | (h & 0x1F))
    return [0x2000 + 4 * i for i in idx]


def writes(kind, h, d):
    """Zapisy rejestrów pakietu: lista (rejestr, wartość, maska bajtów)."""
    if kind == "reg":
        m = h & 0xF
        bm = sum(0xFF << (8 * b) for b in range(4) if m & (1 << b))
        return [(0x2000 + 4 * ((h >> 4) & 0xFFF), d[0], bm)] if d else []
    if kind == "burst":
        r = 0x2000 + 4 * (h & 0x3FF)
        return [(r + 4 * j, v, 0xFFFFFFFF) for j, v in enumerate(d)]
    if kind == "multi":
        return [(r, v, 0xFFFFFFFF) for r, v in zip(multi_regs(h), d)]
    return []


def fl(w):
    return struct.unpack("<f", struct.pack("<I", w))[0]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("file")
    ap.add_argument("--regs", action="store_true", help="zapisy rejestrów na znacznik")
    ap.add_argument("--dump", type=int, help="pakiety jednego znacznika")
    ap.add_argument("--n", type=int, default=120, help="ile pakietów przy --dump")
    a = ap.parse_args()
    hdr, recs = records(open(a.file, "rb").read())
    print("budżet %d B na znacznik, zajęte %d B, pominięte %d B, rekordów %d, baza oryginału %08x"
          % (hdr["budget"], hdr["used"], hdr["dropped"], hdr["records"], hdr["base"]))
    state = {}
    if a.dump is not None:
        shown = 0
        for r in recs:
            if r["mark"] != a.dump:
                continue
            print("--- %s, %d słów%s" % (NAMES.get(r["id"], "%04x" % r["id"]), len(r["words"]),
                                        ", kilka buforów" if r["multi"] else ""))
            for kind, h, d, note in packets(r["words"], state):
                vals = " ".join("%08x" % x for x in d[:8]) + (" …" if len(d) > 8 else "")
                if kind.startswith("tri") and d:
                    vals = " | ".join(" ".join("%.4g" % fl(x) for x in d[j:j + 4])
                                      for j in range(0, len(d), vertex_words(state.get("fmt", 0))))
                print("  %-6s %08x %s %s" % (kind, h, note, vals))
                shown += 1
                if shown >= a.n:
                    return 0
        return 0
    per = collections.OrderedDict()
    for r in recs:
        s = per.setdefault(r["mark"], dict(calls=collections.Counter(), words=0, kinds=collections.Counter(),
                                           regs=collections.Counter(), unknown=0))
        s["calls"][NAMES.get(r["id"], "%04x" % r["id"])] += 1
        s["words"] += len(r["words"])
        for kind, h, d, note in packets(r["words"], state):
            s["kinds"][kind] += 1
            if kind == "reg":
                s["regs"][note] += 1
            elif kind == "burst":
                s["regs"]["seria " + note] += 1
            elif kind == "multi":
                s["regs"]["multi " + " ".join("0x%04X" % r for r in multi_regs(h))] += 1
            elif kind == "?":
                s["unknown"] += 1
    for m, s in per.items():
        print("znacznik %d: %d słów; wywołania: %s" % (m, s["words"], ", ".join(
            "%s %d" % kv for kv in s["calls"].most_common())))
        print("  pakiety: %s; nieznane słowa: %d" % (", ".join("%s %d" % kv for kv in s["kinds"].most_common()),
                                                   s["unknown"]))
        if a.regs:
            print("  rejestry: %s" % ", ".join("%s %d" % kv for kv in s["regs"].most_common(24)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
