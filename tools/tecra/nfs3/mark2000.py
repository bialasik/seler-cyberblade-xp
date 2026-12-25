#!/usr/bin/env python3
"""mark2000.py: 3DMark 2000 z podanymi opcjami HAL-a (docs-pl/44).

  python3 -I tools/tecra/nfs3/mark2000.py NAZWA [-o z16=1 -o maxq=1]

Wpisuje opcje do [new] w HAL.INI, uruchamia domyślny zestaw (Run Default Benchmark), czeka na wynik, otwiera szczegóły i zapisuje
teksty okien do work/results/3dm/NAZWA.txt. Potem zamyka program i przywraca HAL.INI. W trakcie testu nie odpytuje.
"""
import argparse
import os
import sys
import time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nfsrun as N

DIR = "C:\\Program Files\\MadOnion.com\\3DMark2000"
EXE = "3DMARK2000.EXE"


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("name")
    a.add_argument("-o", "--opt", action="append", default=[])
    a.add_argument("-q", "--quiet", type=int, default=330, help="sekundy bez odpytywania")
    a.add_argument("-a", "--attach", action="store_true", help="test już ruszył: tylko zbierz wynik (bez -o)")
    a = a.parse_args()
    if not a.attach and EXE in N.desk("ps").upper():
        sys.exit("3DMark 2000 już działa: najpierw go zamknij")
    out = os.path.join(os.path.dirname(N.T.RESULTS), "results", "3dm")
    os.makedirs(out, exist_ok=True)
    old = N.agent("GET", N.INI, timeout=30)
    N.agent("PUT", N.INI, data=N.with_opts(old.decode("latin-1"), a.opt).encode("latin-1"), timeout=30)
    try:
        t0 = time.time()
        if not a.attach:
            N.desk("start=%s|3DMark2000.exe" % DIR, "pause=3000")
            while "Run Default &Benchmark" not in N.desk() and time.time() - t0 < 60:
                time.sleep(1)
            text = N.desk("click=Run Default Benchmark", "pause=6000")
            if "Display Window" not in text:
                sys.exit("BŁĄD: test nie ruszył\n" + text)
            t0 = time.time()
            print("test ruszył", flush=True)
        time.sleep(a.quiet)
        while time.time() - t0 < 420:
            text = N.desk()
            if "successfully" in text:
                break
            time.sleep(8)
        print(a.name, " ".join(a.opt) or "bez opcji", "%.0f s" % (time.time() - t0))
        text += N.desk("click=Show Details", "pause=1500", name="3dm-" + a.name)
        N.desk("at=400,300", "pause=300")               # lista szczegółów: wyniki testów niżej
        for i in range(1, 6):
            N.desk("only=3DMARK2000.EXE", "key=34", "pause=300", name="3dm-%s-%d" % (a.name, i))
        for line in text.splitlines():
            if line.strip().strip('"').split('"')[0].isdigit() and len(line.strip()) > 5:
                print("wynik:", line.strip())
                break
        open(os.path.join(out, a.name + ".txt"), "w").write(text)
        N.desk("close=3DMark2000.exe", "pause=2000")
        if EXE in N.desk("ps").upper():
            print("UWAGA: 3DMark nadal działa")
    finally:
        N.agent("PUT", N.INI, data=old, timeout=30)


if __name__ == "__main__":
    main()
