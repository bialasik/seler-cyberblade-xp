"""Porównanie deklaracji T&L i tablic DP2 Tridenta z docs/12, bez ładowania DLL.

python3 -I tools/tnlcompare.py work/files/trid9910.dll work/tl/*/tridxp*.dll
Pierwszy plik stanowi odniesienie dla nagłówków list. Sygnatury są
heurystykami dla opisanych wersji, brak dopasowania nie rozstrzyga o sprzęcie.
"""
import argparse
from pathlib import Path
import re
import struct


def dwords(data, size):
    word = struct.Struct(f"<{size // 4}I")
    for m in re.finditer(re.escape(struct.pack("<I", size)), data):
        if m.start() + size <= len(data):
            yield m.start(), word.unpack_from(data, m.start())


def caps(data):
    # D3DDEVICEDESC_V1: rozmiary osadzonych struktur transformacji,
    # oświetlenia i obu D3DPRIMCAPS ograniczają przypadkowe dopasowania.
    for off, v in dwords(data, 172):
        if (v[4], v[7], v[11], v[25]) == (8, 16, 56, 56):
            yield (f"V1@{off:x} DevCaps={v[3]:08x} HW_TL={int(bool(v[3] & 0x10000))}"
                   f" transform={v[5]:x} lighting={v[8]:x}")
    for off, v in dwords(data, 116):
        if v[1] == v[3] == 1 and v[2] == v[4] and v[2] in (2048, 4096):
            yield (f"EXT@{off:x} vertex={v[24]:x} lights={v[21]:08x}"
                   f" matrices={v[23] >> 16}")


def dp2(data):
    # XP–XP2: tablica indeksowana kodem polecenia minus 1. Kody
    # zarezerwowane 4–7, 9–10, 12–14 mają wspólną ścieżkę domyślną.
    for m in re.finditer(rb"\x00\x01\x02(.)\1\1\1\x03\1\1.\1\1\1", data, re.S):
        t = data[m.start():m.start()+42]
        if len(t) == 42 and all(t[k-1] != t[3] for k in (18, 25, 41, 42)):
            yield f"DP2@{m.start():x} default={t[3]} op33..36={list(t[32:36])}"

    # XP4: pary (funkcja, liczba bajtów). Rozpoznanie po rozmiarach
    # innych poleceń, niezależnie od tego, czy geometria ma obsługę.
    for m in re.finditer(struct.pack("<I", 16), data):
        off = m.start() - 28*8 - 4
        if off < 0 or off + 43*8 > len(data):
            continue
        table = struct.unpack_from("<86I", data, off)
        fn, size = table[::2], table[1::2]
        if (size[1:4] == (4, 4, 8) and size[25] == 8 and size[29:31] == (8, 12)
                and size[38:42] == (36, 12, 8, 8) and not fn[0] and fn[42]):
            handlers = [k for k in range(33, 37) if fn[k]]
            yield f"DP2@{off:x} handlers={handlers} sizes={list(size[33:37])}"


def registers(data):
    # Kandydaci na literały 0x7F88iiif, pełna maska i indeks 10-bitowy.
    return {0x2000 + 4*(int.from_bytes(m[1], 'little') >> 4)
            for m in re.finditer(rb"(?=(.[\x00-\x3f])\x88\x7f)", data, re.S)
            if m[1][0] & 15 == 15}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dll", nargs="+", type=Path)
    base = None
    for path in parser.parse_args().dll:
        data = path.read_bytes()
        print(path)
        for line in (*caps(data), *dp2(data)):
            print(" ", line)
        regs = registers(data)
        if base is None:
            base = regs
        added = " ".join(f"{r:04x}" for r in sorted(regs - base))
        print(f"  7F88: {len(regs)}, brak względem wzorca: {len(base - regs)}, nowe: {added or '-'}")


if __name__ == "__main__":
    main()
