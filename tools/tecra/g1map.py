#!/usr/bin/env python3
"""Mapa stanów Direct3D na rejestry silnika 3D z przemiatania STATESWP (docs/07, etap G1).

    python3 -I tools/tecra/g1map.py CAPG1.BIN STATESWP.TXT              eksperymenty po kolei
    python3 -I tools/tecra/g1map.py CAPG1.BIN STATESWP.TXT --by-reg     zmiany według rejestru
    python3 -I tools/tecra/g1map.py CAPG1.BIN STATESWP.TXT --mark 1010  jeden eksperyment

Każdy znacznik STATESWP (od 1000) to: ustawienie stanu, trójkąt, przywrócenie stanu,
trójkąt. Zapisy rejestrów przed pierwszą komendą trójkąta to kodowanie badanej wartości
(odcinek 0), między pierwszym a drugim trójkątem powrót (odcinek 1), po drugim reszta
(np. koniec listy przy Lock). Skrypt śledzi wartości rejestrów przez cały zapis, więc
pokazuje dla każdego zapisu wartość poprzednią, nową i zmienione bity.
"""
import argparse
import collections
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import capdec  # noqa: E402

FIRST = 1000


def load_names(path):
    names, hrs = {}, {}
    for line in open(path, encoding="latin-1"):
        line = line.rstrip("\r\n")
        m = re.match(r"^\s+(\d+) nazwa (.*)$", line)
        if m:
            names[int(m.group(1))] = m.group(2)
            continue
        m = re.match(r"^(\d+) (RS|TSS|TEX) .* hr ([0-9a-f]{8}) ([0-9a-f]{8}) draw ([0-9a-f]{8}) ([0-9a-f]{8})", line)
        if m:
            hrs[int(m.group(1))] = m.group(3, 4, 5, 6)
            continue
        m = re.match(r"^(\d+) (rozgrzewka|jednostka 1 wlaczona)$", line)
        if m:
            names[int(m.group(1))] = "(" + m.group(2) + ")"
    return names, hrs


def segments(recs):
    """Na znacznik: lista odcinków, każdy to lista (rejestr, stara, nowa, maska)."""
    shadow = {}
    state = {}
    per = collections.OrderedDict()
    for r in recs:
        segs = per.setdefault(r["mark"], [[]])
        for kind, h, d, note in capdec.packets(r["words"], state):
            if kind.startswith("tri"):
                segs.append([])
                continue
            for reg, val, bm in capdec.writes(kind, h, d):
                old = shadow.get(reg)
                new = val if old is None else (old & ~bm) | (val & bm)
                shadow[reg] = new
                segs[-1].append((reg, old, new, bm))
    return per


def fmt_write(reg, old, new):
    if old is None:
        return "%04X=%08x" % (reg, new)
    if old == new:
        return "%04X=%08x(bez zmian)" % (reg, new)
    return "%04X %08x->%08x ^%08x" % (reg, old, new, old ^ new)


def changed(seg):
    """Ostatnia wartość na rejestr w odcinku, tylko gdy różni się od wartości sprzed odcinka."""
    first_old, last = {}, {}
    for reg, old, new, bm in seg:
        first_old.setdefault(reg, old)
        last[reg] = new
    return [(reg, first_old[reg], last[reg]) for reg in last if first_old[reg] != last[reg]]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("cap")
    ap.add_argument("txt")
    ap.add_argument("--mark", type=int, help="wszystkie zapisy jednego znacznika")
    ap.add_argument("--by-reg", action="store_true", help="zmiany odcinka 0 według rejestru")
    ap.add_argument("--same", action="store_true", help="pokazuj też zapisy bez zmiany wartości")
    a = ap.parse_args()
    hdr, recs = capdec.records(open(a.cap, "rb").read())
    names, hrs = load_names(a.txt)
    per = segments(recs)
    print("zapis: %d rekordów, pominięte %d B; eksperymentów w opisie: %d"
          % (hdr["records"], hdr["dropped"], len(names)))

    if a.mark is not None:
        for i, seg in enumerate(per.get(a.mark, [])):
            print("odcinek %d:" % i)
            for reg, old, new, bm in seg:
                print("  " + fmt_write(reg, old, new) + ("" if bm == 0xFFFFFFFF else " maska %08x" % bm))
        return 0

    if a.by_reg:
        byreg = collections.defaultdict(list)
        for m, segs in per.items():
            if m < FIRST:
                continue
            for reg, old, new in changed(segs[0]):
                byreg[reg].append((m, old, new))
        for reg in sorted(byreg):
            print("%04X:" % reg)
            for m, old, new in byreg[reg]:
                print("  %-44s %s" % (names.get(m, str(m))[:44],
                                      "%08x -> %08x ^%08x" % (old or 0, new, (old or 0) ^ new)))
        return 0

    for m, segs in per.items():
        if m < FIRST:
            continue
        name = names.get(m, "?")
        hr = hrs.get(m)
        bad = hr and any(x != "00000000" for x in hr)
        print("%d %s%s" % (m, name, ("  hr " + " ".join(hr)) if bad else ""))
        if len(segs) < 3:
            print("  UWAGA: %d komend trójkąta zamiast 2" % (len(segs) - 1))
        for i, label in ((0, "ustaw"), (1, "wróć")):
            if i >= len(segs):
                break
            ch = changed(segs[i])
            same = sorted({reg for reg, old, new, bm in segs[i] if old == new})
            line = ", ".join(fmt_write(reg, old, new) for reg, old, new in ch) or "-"
            if a.same and same:
                line += "; bez zmian: " + " ".join("%04X" % r for r in same)
            print("  %s: %s" % (label, line))
        ch0 = {reg: (old, new) for reg, old, new in changed(segs[0])}
        if len(segs) > 1:
            ch1 = {reg: new for reg, old, new in changed(segs[1])}
            left = [reg for reg, (old, new) in ch0.items() if ch1.get(reg, new) != old]
            if left:
                print("  nie wróciły: " + " ".join("%04X" % r for r in left))
        rest = [w for s in segs[2:] for w in s]
        if rest:
            ch = changed(rest)
            if ch:
                print("  po drugim trójkącie: " + ", ".join(fmt_write(*c) for c in ch))
    return 0


if __name__ == "__main__":
    sys.exit(main())
