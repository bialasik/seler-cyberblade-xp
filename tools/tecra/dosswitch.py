#!/usr/bin/env python3
"""dosswitch.py: pełnoekranowy DOS w trakcie Direct3D (docs-pl/46).

  python3 -I tools/tecra/dosswitch.py [-s SEK] [-d SEK] [-g] [-n RAZY] [-w SEK] [-m tryb] [-o opcja=wartość ...] [opcje BLTTEX, domyślnie clw]

BLTTEX.EXE rysuje i sprawdza obraz przez SEK sekund (domyślnie 30), a w tym czasie RAZY razy (domyślnie raz) wchodzi na ekran
FSDOS.COM ze skrótu z pełnym ekranem (domyślnie 8 s; -g: tryb 13h i zapisy do pamięci VGA zamiast tekstu),
kolejny raz po -w sekundach (4; w pełnym ekranie 9, bo powrót trwa do kilku sekund). Opcja l programu
BLTTEX zapisuje, kiedy DOS miał ekran, i odtwarza utracone powierzchnie. -m i -o zmieniają tryb HAL-a
i opcje [new] w HAL.INI na czas próby. Kod wyjścia 1: złe pola, błąd albo brak końca programu. Klatki niedorysowane w chwili,
gdy DOS przejmuje pamięć VGA, liczą się osobno: oryginał też pomija wtedy rysowanie.
"""
import argparse
import os
import struct
import sys
import time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "nfs3")]
import dos
import nfsrun as N

D = "C:\\TRIDTEST\\"
TXT = D + "DSW.TXT"


def shortcut(args):
    """Skrót z pełnym ekranem (0x8) w zwykłej maszynie wirtualnej, a nie w trybie MS-DOS."""
    b, old = dos.pif(D + "FSDOS.COM", args, D[:-1]), struct.pack("<I", 0x10821002)
    assert b.count(old) == 1
    return b.replace(old, struct.pack("<I", 0x0002100A))


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("opts", nargs="?", default="clw")
    a.add_argument("-s", "--secs", type=int, default=30)
    a.add_argument("-d", "--dos", type=int, default=8)
    a.add_argument("-g", "--graphics", action="store_true")
    a.add_argument("-n", "--times", type=int, default=1)
    a.add_argument("-w", "--wait", type=int, default=4)
    a.add_argument("-m", "--mode")
    a.add_argument("-o", "--opt", action="append", default=[])
    a = a.parse_args()
    old = N.agent("GET", N.INI, timeout=30)
    text = N.with_opts(old.decode("latin-1"), a.opt)
    if a.mode:
        text = text.replace("mode=new", "mode=" + a.mode, 1)
    try:
        if text.encode("latin-1") != old:
            N.agent("PUT", N.INI, data=text.encode("latin-1"), timeout=30)
        return run(a)
    finally:
        if text.encode("latin-1") != old:
            N.agent("PUT", N.INI, data=old, timeout=30)


def run(a):
    if "BLTTEX.EXE" in N.desk("ps"):
        sys.exit("BLTTEX już działa")
    for path, name in ((os.path.join(HERE, "bench", "build", "blttex.exe"), "BLTTEX.EXE"),
                       (os.path.join(HERE, "dos", "build", "FSDOS.COM"), "FSDOS.COM")):
        N.agent("PUT", D + name, data=open(path, "rb").read(), timeout=30)
    N.agent("PUT", D + "FSDOS.PIF", data=shortcut("%d%s" % (a.dos, "g" * a.graphics)), timeout=30)
    t0, txt = time.time(), ""
    N.desk("start=%s|BLTTEX.EXE %s %d %s 7" % (D[:-1], TXT, a.secs, a.opts), "pause=5000")
    for i in range(a.times):
        N.desk("start=%s|FSDOS.PIF" % D[:-1])
        time.sleep(a.dos + a.wait)
    while time.time() - t0 < a.secs + 90 and "\nkoniec" not in txt:
        time.sleep(2)
        try:
            txt = N.agent("GET", TXT, timeout=20).decode("latin-1")
        except Exception as e:                      # agent nie odpowiada albo plik jeszcze zajęty
            print("  %3.0f s: %s" % (time.time() - t0, str(e)[:80]), flush=True)
    print(txt.replace("\r", ""))
    if "\nkoniec" not in txt:
        print("BŁĄD: program nie skończył, zostaje na ekranie")
        return 1
    for f in ("DSW.TXT", "FSDOS.PIF", "FSDOS.COM"):
        N.agent("DEL", D + f)
    return 0 if "zlych pol 0, zlych blokow przy Lock i kopii 0" in txt and "BLAD" not in txt else 1


if __name__ == "__main__":
    sys.exit(main())
