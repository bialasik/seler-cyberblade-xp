#!/usr/bin/env python3
"""gtarun.py: GTA III od startu przez intro, z obserwacją postojów układu (docs-pl/45).

  python3 -I tools/tecra/gta3/gtarun.py NAZWA [-s SEK] [-p PO] [-m tryb] [-o opcja=wartość ...]

Wpisuje opcje do [new] w HAL.INI (i, z -m, tryb HAL-a), uruchamia grę, pomija filmy, wybiera Start new game i przez
SEK sekund (domyślnie 60) pilnuje układu programem D3DHANG.EXE (tylko odczyt). Potem prosi grę o zamknięcie i przywraca
HAL.INI. Z -p zamiast pilnowania mierzy klatki programem d3dprof.py przez SEK sekund, zaczynając PO sekund po starcie intro
(scena jest zawsze ta sama, więc przebiegi z różnymi opcjami da się porównać). Ustawień gry nie zmienia. Wyniki: work/results/gta3/NAZWA.txt (postoje) i NAZWA.bin (listy, dla hanglist.py).
"""
import argparse
import os
import subprocess
import sys
import time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "nfs3"))
import nfsrun as N

RES = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(HERE))), "work", "results", "gta3")
GAME = "C:\\Program Files\\Rockstar Games\\GTAIII"
D = "C:\\TRIDTEST\\"
ONLY = "only=GTA3.EXE"


def close():
    N.desk("close=GTA3.EXE", "pause=5000")
    if "GTA3.EXE" in N.desk("ps"):
        print("UWAGA: GTA3 nadal działa")
        return False
    return True


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("name")
    a.add_argument("-s", "--secs", type=int, default=60)
    a.add_argument("-p", "--prof", type=float)
    a.add_argument("-m", "--mode")
    a.add_argument("-o", "--opt", action="append", default=[])
    a = a.parse_args()
    if "GTA3.EXE" in N.desk("ps"):
        sys.exit("GTA3 już działa: najpierw ją zamknij")
    old = N.agent("GET", N.INI, timeout=30)
    text = N.with_opts(old.decode("latin-1"), a.opt)
    if a.mode:
        text = text.replace("mode=new", "mode=" + a.mode, 1)
    N.agent("PUT", N.INI, data=text.encode("latin-1"), timeout=30)
    try:
        go = ["start=%s|gta3.exe" % GAME, "pause=9000", ONLY, "key=13,160", "pause=2500", "key=13,160", "pause=9000",
              "key=13,160", "pause=2000"]
        if a.prof is not None:
            N.desk(*go, "key=13,160")
            time.sleep(a.prof)
            subprocess.run([sys.executable, "-I", os.path.join(N.HERE, "d3dprof.py"), "gta-" + a.name, str(a.secs)])
            close()
            return
        N.desk(*go, "start=C:\\TRIDTEST|D3DHANG.EXE %sHANG.TXT %sHANG.BIN %d" % (D, D, a.secs),
               "pause=300", "key=13,160")
        time.sleep(a.secs + 1)
        for i in range(10):
            txt = N.agent("GET", D + "HANG.TXT", timeout=60).decode("latin-1")
            if "koniec:" in txt:
                break
            time.sleep(2)
        os.makedirs(RES, exist_ok=True)
        open(os.path.join(RES, a.name + ".txt"), "w").write(txt)
        open(os.path.join(RES, a.name + ".bin"), "wb").write(N.agent("GET", D + "HANG.BIN", timeout=120))
        print(a.name, a.mode or "new", " ".join(a.opt) or "HAL.INI bez zmian")
        print(txt)
        N.desk(name=a.name)
        close()
    finally:
        N.agent("PUT", N.INI, data=old, timeout=30)


if __name__ == "__main__":
    main()
