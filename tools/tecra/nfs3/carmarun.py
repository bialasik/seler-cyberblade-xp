#!/usr/bin/env python3
"""carmarun.py: Carmageddon 2 Demo (Direct3D, 640x480x16) od startu do zamknięcia, z pomiarem klatki (docs-pl/46).

  python3 -I tools/tecra/nfs3/carmarun.py NAZWA [-s SEK] [-o kick=1 ...]

Wpisuje opcje do [new] w HAL.INI, uruchamia grę, rusza pierwszy wyścig i mierzy stojące auto programem d3dprof.py
(domyślnie 8 s). Zrzut: work/results/desk/carma-NAZWA.png, zdarzenia: work/results/nfs3/carma-NAZWA.udp. Na koniec zamyka
grę przez jej menu i przywraca HAL.INI. Demo przy wyjściu pokazuje czasem okno błędu Windows, także ze sterownikiem
oryginalnym; skrypt je zamyka. Cały przebieg trwa ok. 1 min.
"""
import argparse
import os
import subprocess
import sys
import time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nfsrun as N
EXE = "CARMA2_D3D.EXE"
ONLY = "only=" + EXE


def running():
    return EXE in N.desk("ps").upper()


def leave():
    N.desk(ONLY, "key=27,150", "pause=1500", "key=13,120", "pause=6000")
    for _ in range(6):
        text = N.desk(ONLY, "key=27,120", "pause=2500", "ps")
        if "Zamknij" in text:
            N.desk("click=Zamknij", "pause=2500")
        if EXE not in text.upper() or not running():
            return
    print("UWAGA: gra nadal działa")


def drawn():
    """Ile razy gra wołała DrawPrimitives2 (licznik HAL-a)."""
    t = subprocess.run([sys.executable, "-I", os.path.join(os.path.dirname(N.HERE), "tecractl.py"), "stats"], capture_output=True, text=True).stdout
    return sum(int(l.split()[1]) for l in t.splitlines() if "D3D3.DrawPrimitives2" in l)


def race(name):
    """Pomija film i czeka na wyścig. Film rysuje raz na klatkę, wczytywanie wcale, wyścig setki razy na klatkę. Klawisz naciśnięty
    już w wyścigu kończyłby grę, a wczytywanie trwa 20-40 s, zależnie od pamięci podręcznej dysku."""
    end, was = time.time() + 75, drawn()
    while time.time() < end:
        N.desk(ONLY, "pause=1000", name="carma-" + name)
        now = drawn()
        if now - was > 1000:
            N.desk(ONLY, "pause=5000", name="carma-" + name)
            return
        if now > was:
            N.desk(ONLY, "key=13,120", "pause=500", name="carma-" + name)
        was = now
    print("UWAGA: wyścig nie ruszył w 75 s")


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("name")
    a.add_argument("-s", "--secs", type=int, default=8)
    a.add_argument("-o", "--opt", action="append", default=[])
    a = a.parse_args()
    if running():
        sys.exit("BŁĄD: gra już działa")
    old = N.agent("GET", N.INI, timeout=30)
    N.agent("PUT", N.INI, data=N.with_opts(old.decode("latin-1"), a.opt).encode("latin-1"), timeout=30)
    try:
        N.desk("start=C:\\CARMA2|Carma2_D3D.exe", "pause=12000")
        race(a.name)
        if not running():
            sys.exit("BŁĄD: gra nie działa")
        print("== carma %s %s" % (a.name, " ".join(a.opt)), flush=True)
        subprocess.run([sys.executable, "-I", os.path.join(N.HERE, "d3dprof.py"), "carma-" + a.name, str(a.secs)])
        leave()
    finally:
        N.agent("PUT", N.INI, data=old, timeout=30)


if __name__ == "__main__":
    main()
