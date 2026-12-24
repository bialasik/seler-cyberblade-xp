#!/usr/bin/env python3
"""Zamienia DLL albo EXE z MinGW (PE, z relokacjami) na moduł LE dla DOS/4GW.

  pe2le.py dll wejście.dll wyjście.ovl NAZWA_MODUŁU     eksporty wielkimi literami, z podkreśleniem i @N
  pe2le.py exe wejście.exe wyjście.exe NAZWA [STOS_KB]  program; uruchamia go DOS32A.EXE wyjście.exe

Cały obraz staje się jednym obiektem (odczyt, zapis, wykonanie): pod DOS/4GW kod i dane leżą w tej samej płaskiej
pamięci, a wskaźnik trochę przed początkiem tablicy nie trafia wtedy do sąsiedniego obiektu. Program ma drugi obiekt,
na stos. Obraz musi się obyć bez importów z Windows. Układ pól LE: opis formatu z OS/2 i VxD, wartości jak w bibliotekach DOS/4G.
"""
import struct
import sys

PAGE = 4096


class PE:
    def __init__(self, b):
        self.b = b
        o = struct.unpack_from("<I", b, 0x3C)[0]
        if b[o:o + 4] != b"PE\0\0":
            sys.exit("to nie jest plik PE")
        nsec, optsize = struct.unpack_from("<H", b, o + 6)[0], struct.unpack_from("<H", b, o + 20)[0]
        opt = o + 24
        self.entry, self.base = struct.unpack_from("<I", b, opt + 16)[0], struct.unpack_from("<I", b, opt + 28)[0]
        self.dirs = [struct.unpack_from("<II", b, opt + 96 + 8 * i) for i in range(16)]
        self.sec = []
        for i in range(nsec):
            s = opt + optsize + 40 * i
            name = b[s:s + 8].rstrip(b"\0").decode()
            vsize, va, rsize, raw = struct.unpack_from("<4I", b, s + 8)
            data = b[raw:raw + min(rsize, vsize)] if raw else b""
            self.sec.append((name, va, vsize, data.ljust(vsize, b"\0") if raw else data))
        if self.dirs[1][1] and struct.unpack_from("<I", self.at(self.dirs[1][0], 20), 12)[0]:
            sys.exit("plik ma importy z Windows")

    def at(self, va, n):
        for _, a, size, d in self.sec:
            if a <= va < a + max(size, len(d)):
                return (d + bytes(max(0, size - len(d))))[va - a:va - a + n]
        sys.exit("adres %x poza sekcjami" % va)

    def text(self, va):
        return self.at(va, 256).split(b"\0")[0].decode()

    def exports(self):
        va, size = self.dirs[0]
        if not size:
            return []
        n, funcs, names, ords = struct.unpack("<4I", self.at(va + 24, 16))
        return [(self.text(struct.unpack("<I", self.at(names + 4 * i, 4))[0]),
                 struct.unpack("<I", self.at(funcs + 4 * struct.unpack("<H", self.at(ords + 2 * i, 2))[0], 4))[0])
                for i in range(n)]

    def relocs(self):
        va, size = self.dirs[5]
        d, i, out = self.at(va, size), 0, []
        while i + 8 <= size:
            page, n = struct.unpack_from("<II", d, i)
            if not n:
                break
            for k in range(8, n, 2):
                v = struct.unpack_from("<H", d, i + k)[0]
                if v >> 12 == 3:
                    out.append(page + (v & 0xFFF))
            i += n
        return sorted(out)


def convert(pe, module, stack=0):
    drop = (".reloc", ".edata", ".idata", ".rsrc")
    sec = [s for s in pe.sec if s[0] not in drop and not s[0].startswith(("/", ".debug"))]
    lo = min(s[1] for s in sec)                     # początek obiektu
    image = bytearray(max(s[1] + len(s[3]) for s in sec) - lo)
    for _, va, _, d in sec:
        image[va - lo:va - lo + len(d)] = d
    size = max(s[1] + max(s[2], len(s[3])) for s in sec) - lo
    if any(s[0] != ".bss" and s[1] + s[2] - lo > len(image) for s in sec):
        sys.exit("dane zerowane poza .bss")         # loader ich nie czyści, .bss zeruje kod startowy programu
    npages = (len(image) + PAGE - 1) // PAGE
    fix = [[] for _ in range(npages)]
    for r in pe.relocs():
        o = r - lo
        if not any(s[1] <= r < s[1] + len(s[3]) for s in sec):
            continue
        t = struct.unpack_from("<I", image, o)[0] - pe.base - lo
        if not 0 <= t <= size:
            print("uwaga: odwołanie %x poza obrazem (%x)" % (o, t), file=sys.stderr)
        t &= 0xFFFFFFFF
        struct.pack_into("<I", image, o, 0)
        rec = (struct.pack("<BBh", 7, 0x10, o % PAGE) + b"\1" + struct.pack("<I", t),)
        fix[o // PAGE] += rec
        if o % PAGE > PAGE - 4:                     # odwołanie przecina granicę stron: także w następnej
            fix[o // PAGE + 1].append(struct.pack("<BBh", 7, 0x10, o % PAGE - PAGE) + b"\1" + struct.pack("<I", t))
    total = size + 15 & ~15
    head = 0xC4
    objtab = struct.pack("<6I", total, 0x10000, 0x2047, 1, npages, 0)
    if stack:                                       # osobny obiekt: extender bierze z niego selektor DS i SS
        objtab += struct.pack("<6I", stack, 0x10000 + (total + 0xFFFF & ~0xFFFF), 0x2043, npages + 1, 0, 0)
    pagemap = b"".join(struct.pack(">I", (i + 1) << 8) for i in range(npages))
    names = bytes((len(module),)) + module.encode() + b"\0\0"
    exp = pe.exports()
    entries = b""
    for i in range(0, len(exp), 255):
        part = exp[i:i + 255]
        entries += struct.pack("<BBH", len(part), 3, 1) + b"".join(struct.pack("<BI", 1, va - lo) for _, va in part)
    for i, (n, _) in enumerate(exp):
        n = n.upper() if n.startswith("_") else "_" + n.upper()
        names += bytes((len(n),)) + n.encode() + struct.pack("<H", i + 1)
    names += b"\0"
    entries += b"\0"
    recs, table = b"", []
    for f in fix:
        table.append(len(recs))
        recs += b"".join(f)
    table.append(len(recs))
    fpt = struct.pack("<%dI" % len(table), *table)
    o_map = head + len(objtab)
    o_nam = o_map + len(pagemap)
    o_ent = o_nam + len(names)
    o_fpt = o_ent + len(entries)
    o_rec = o_fpt + len(fpt)
    o_imp = o_rec + len(recs)
    end = o_imp + 1
    data = (0x80 + end + 511) & ~511
    dll = not stack
    h = struct.pack("<2sBBIHHI", b"LE", 0, 0, 0, 2, 1, 0)
    h += struct.pack("<I", 0x8200 if dll else 0x200)
    h += struct.pack("<I", npages)
    h += struct.pack("<II", 1, pe.entry - lo)                       # wejście
    h += struct.pack("<II", 0 if dll else 2, stack)                 # stos
    h += struct.pack("<II", PAGE, len(image) - (npages - 1) * PAGE)
    h += struct.pack("<4I", end - o_fpt, 0, end - head, 0)
    h += struct.pack("<II", head, 1 if dll else 2)
    h += struct.pack("<5I", o_map, 0, o_nam, 0, o_nam)              # strony, iterowane, zasoby, nazwy
    h += struct.pack("<3I", o_ent, 0, 0)
    h += struct.pack("<2I", o_fpt, o_rec)
    h += struct.pack("<4I", o_imp, 0, o_imp, 0)
    h += struct.pack("<2I", data, 0)
    h += struct.pack("<4I", 0, 0, 0, 1 if dll else 2)               # nazwy nierezydentne, automatyczne DS
    h = h.ljust(head, b"\0")
    msg = ("%s: biblioteka dla DOS/4GW\r\n$" if dll else "%s: uruchamia go DOS32A.EXE\r\n$") % module
    stub = struct.pack("<14H", 0x5A4D, 0x80, 1, 0, 4, 0, 0xFFFF, 0, 0xB8, 0, 0, 0, 0x40, 0).ljust(0x3C, b"\0")
    stub += struct.pack("<I", 0x80) + bytes.fromhex("0e1fba0e00b409cd21b8014ccd21") + msg.encode("ascii", "replace")
    if len(stub) > 0x80:
        sys.exit("za długa nazwa modułu")
    out = stub.ljust(0x80, b"\0") + h + objtab + pagemap + names + entries + fpt + recs + b"\0"
    return out.ljust(data, b"\0") + bytes(image), len(exp), total + stack, len(recs)


def main(a):
    if len(a) < 5 or a[1] not in ("dll", "exe"):
        sys.exit(__doc__)
    pe = PE(open(a[2], "rb").read())
    out, n, size, recs = convert(pe, a[4], 0 if a[1] == "dll" else int(a[5]) * 1024 if len(a) > 5 else 65536)
    with open(a[3], "wb") as f:
        f.write(out)
    print("%s: %d B, w pamięci %d KB, eksportów %d, relokacji %d B" % (a[3], len(out), size >> 10, n, recs))


if __name__ == "__main__":
    main(sys.argv)
