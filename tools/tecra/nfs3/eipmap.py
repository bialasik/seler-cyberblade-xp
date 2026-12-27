#!/usr/bin/env python3
"""eipmap.py: gdzie jest procesor w działającej grze (EIPPROF.EXE), w podziale na funkcje sterownika (docs-pl/46, etap 6).

  python3 -I tools/tecra/nfs3/eipmap.py NAZWA PROGRAM.EXE [sekundy] [-r]  pomiar działającej gry, wynik work/results/nfs3/NAZWA.eip
  python3 -I tools/tecra/nfs3/eipmap.py -f PLIK.eip [ile]               samo czytanie

-r zapisuje też każdą próbkę z adresami ze stosu (NAZWA.eip.raw, opis w eipprof.c).

Profiler zostaje przy grze do jej końca (gdyby wyszedł, Windows zabiłby grę), więc po pomiarze grę trzeba zamknąć. Funkcje
oryginału: work/out/trid9910.dll.functions.tsv, nasze: hal/build/*.o połączone jeszcze raz z tablicą symboli. HAL na Tecrze musi być tym
z hal/build.
"""
import bisect
import collections
import os
import subprocess
import sys
import tempfile
import time
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
sys.path.insert(0, HERE)
D = "C:\\TRIDTEST\\"
ORIG, OURS = 0xB00B0000, 0xB0400000


def measure(name, exe, secs, raw=False):
    import nfsrun as N
    N.agent("PUT", D + "EIPPROF.EXE", data=open(os.path.join(HERE, "..", "bench", "build", "eipprof.exe"), "rb").read(), timeout=30)
    N.agent("PUT", D + "EIP.TXT", data=b"-", timeout=20)      # nic, co otwiera okno: gra bez pierwszego planu przestaje rysować
    N.desk("start=C:\\TRIDTEST|EIPPROF.EXE %sEIP.TXT %s %d%s" % (D, exe, secs, " %sEIP.RAW" % D if raw else ""))
    time.sleep(secs + 2)
    for i in range(10):
        txt = N.agent("GET", D + "EIP.TXT", timeout=30).decode("latin-1")
        if "koniec" in txt:
            break
        time.sleep(1)
    path = os.path.join(ROOT, "work", "results", "nfs3", name + ".eip")
    open(path, "w").write(txt.replace("\r", ""))
    if raw:
        open(path + ".raw", "wb").write(N.agent("GET", D + "EIP.RAW", timeout=60))
        N.agent("DEL", D + "EIP.RAW")
    return path


def symbols():
    """[(początek, koniec, nazwa)] oryginału i naszego HAL-a."""
    out = []
    for l in open(os.path.join(ROOT, "work", "out", "trid9910.dll.functions.tsv")).read().split("\n")[1:]:
        f = l.split("\t")
        if len(f) > 2:
            out.append((int(f[0], 16), int(f[0], 16) + int(f[2]), "orig " + f[1]))
    b = os.path.join(ROOT, "hal", "build")
    with tempfile.TemporaryDirectory() as t:
        dll = os.path.join(t, "sym.dll")
        objs = [os.path.join(b, o + ".o") for o in "proxy measure newhal dp2 texup texblt texalpha kick capture crt".split()]
        subprocess.run(["i686-w64-mingw32-gcc", "-shared", "-nostdlib", "-Wl,--entry,_DllMain@12", "-Wl,--image-base,0x%X" % OURS,
                        "-Wl,--file-alignment,0x200,--section-alignment,0x1000", "-Wl,--disable-dynamicbase", "-o", dll] + objs
                       + [os.path.join(ROOT, "hal", "trid9910.def"), "-lkernel32", "-luser32", "-lgcc"], check=True)
        nm = subprocess.run(["i686-w64-mingw32-nm", "-n", dll], capture_output=True, text=True, check=True).stdout
    s = [(int(l.split()[0], 16), l.split()[2]) for l in nm.split("\n") if len(l.split()) == 3 and l.split()[1] in "tT" and not l.split()[2].startswith(".")]
    out += [(a, b, "HAL " + n) for (a, n), (b, _) in zip(s, s[1:] + [(s[-1][0] + 256, "")]) if b > a]
    return sorted(out)


def show(path, top=40):
    n, mod, cnt, ms = 0, [], {}, 0
    for l in open(path):
        w = l.split()
        if l.startswith("modul "):
            mod.append((int(w[1], 16), int(w[2], 16), w[3]))
        elif l.startswith("probek"):
            n, ms = int(w[1]), int(w[3])
            print(l.strip())
        elif len(w) == 2 and len(w[0]) == 8:
            cnt[int(w[0], 16)] = int(w[1])
    if not n:
        sys.exit("brak próbek:\n" + open(path).read()[:500])
    sym = symbols()
    starts = [s[0] for s in sym]
    by, bymod = collections.Counter(), collections.Counter()
    for a, c in cnt.items():
        name = next((m[2] for m in mod if m[0] <= a < m[0] + m[1]), "%08x" % (a & 0xFFF00000))
        i = bisect.bisect_right(starts, a + 15) - 1
        if i >= 0 and a < sym[i][1]:
            by[sym[i][2]] += c
            name = sym[i][2].split()[0]
        elif ORIG <= a < ORIG + 0x69000:
            name = "orig"
            by["orig ?"] += c
        bymod[name] += c
    print("\nmoduły:")
    for k, c in bymod.most_common(14):
        print("  %6.2f%%  %s" % (100. * c / n, k))
    print("\nfunkcje sterownika:")
    for k, c in by.most_common(top):
        print("  %6.2f%%  %s" % (100. * c / n, k))


def main():
    a = sys.argv[1:]
    if len(a) >= 2 and a[0] == "-f":
        return show(a[1], int(a[2]) if len(a) > 2 else 40)
    raw = "-r" in a
    a = [x for x in a if x != "-r"]
    if len(a) < 2:
        sys.exit(__doc__)
    show(measure(a[0], a[1], int(a[2]) if len(a) > 2 else 20, raw))


if __name__ == "__main__":
    main()
