#!/usr/bin/env python3
"""gtarun.py: GTA III od startu przez intro, z obserwacją postojów układu (docs-pl/45).

  python3 -I tools/tecra/gta3/gtarun.py NAZWA [-s SEK] [-g] [-p PO [-c | -e]] [-m tryb] [-o opcja=wartość ...]

Wpisuje opcje do [new] w HAL.INI (i, z -m, tryb HAL-a), uruchamia grę, pomija filmy, wybiera Start new game i przez
SEK sekund (domyślnie 60) pilnuje układu programem D3DHANG.EXE (tylko odczyt). Potem prosi grę o zamknięcie i przywraca
HAL.INI. Z -p zamiast pilnowania mierzy klatki programem d3dprof.py przez SEK sekund, zaczynając PO sekund po starcie intro
(scena jest zawsze ta sama, więc przebiegi z różnymi opcjami da się porównać). Intro trwa ponad 75 s, więc bez -g to zawsze film.
Z -g pomija intro, idzie pieszo ulicą do skraju miasta (ok. 65 s, zawsze tak samo, ale ruch uliczny i przechodnie są losowi), robi zrzut
i dopiero tam pilnuje układu albo mierzy (wtedy PO to dodatkowe sekundy, np. 0). Z -p i -c zamiast pomiaru zapisuje pamięć
karty i listy kilku klatek (work/results/gta3/NAZWA.cap, NAZWA-1.fb i zrzut ekranu; dla m2kframe.py i gtaframe.py). Z -p i -e mierzy, w której funkcji
sterownika jest procesor (eipmap.py). Ustawień gry nie zmienia. Wyniki: work/results/gta3/NAZWA.txt (postoje) i NAZWA.bin (listy, dla hanglist.py).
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


def record(name):
    """Pamięć karty i listy klatek jak w m2kgames.py -c."""
    os.makedirs(RES, exist_ok=True)
    for cmd in ("FBDUMP.EXE %sGTA.FB" % D, "CAPDUMP.EXE - r", "MARKTICK.EXE %sMT.TXT 1 %sGPUBUSY.EXE %sGPUBUSY.TXT 2" % (D, D, D),
                "CAPDUMP.EXE %sGTA.CAP" % D):
        N.agent("RUN", 40000, 0, "C:\\TRIDTEST", D + cmd, timeout=60)
    for f, out in (("GTA.CAP", ".cap"), ("GTA.FB", "-1.fb")):
        data = N.agent("GET", D + f, timeout=120)
        N.agent("DEL", D + f)
        open(os.path.join(RES, name + out), "wb").write(data)
        print("%s%s: %d B" % (name, out, len(data)))
    print(N.agent("GET", D + "GPUBUSY.TXT", timeout=30).decode("latin1")[-900:])


def walk(name):
    """Z intra do gry: Enter i spacja pomijają film, strzałka w górę prowadzi postać ulicą do miasta."""
    time.sleep(20)
    N.desk(ONLY, "key=13,160", "pause=1500", "key=32,160", "pause=9000")
    N.desk(ONLY, *["key=38,9000", "pause=200"] * 3, "key=38,8000", "pause=200")
    N.desk(name="gta-" + name)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("name")
    a.add_argument("-s", "--secs", type=int, default=60)
    a.add_argument("-g", "--game", action="store_true")
    a.add_argument("-p", "--prof", type=float)
    a.add_argument("-c", "--capture", action="store_true")
    a.add_argument("-e", "--eip", action="store_true")
    a.add_argument("-m", "--mode")
    a.add_argument("-o", "--opt", action="append", default=[])
    a = a.parse_args()
    if "GTA3.EXE" in N.desk("ps"):
        sys.exit("GTA3 już działa: najpierw ją zamknij")
    old = N.agent("GET", N.INI, timeout=30)
    text = N.with_opts(old.decode("latin-1"), a.opt)
    if a.mode:
        text = text.replace("mode=new", "mode=" + a.mode, 1)
    if a.capture:
        text = text.replace("[hal]\r\n", "[hal]\r\ncapture=4000\r\n", 1)
    N.agent("PUT", N.INI, data=text.encode("latin-1"), timeout=30)
    try:
        go = ["start=%s|gta3.exe" % GAME, "pause=9000", ONLY, "key=13,160", "pause=2500", "key=13,160", "pause=9000",
              "key=13,160", "pause=2000"]
        if a.prof is not None:
            N.desk(*go, "key=13,160")
            if a.game:
                walk(a.name)
            time.sleep(a.prof)
            if a.capture:
                N.desk(name="gta-" + a.name)
                record(a.name)
                close()
                return
            if a.eip:
                N.desk(name="gta-" + a.name)
                subprocess.run([sys.executable, "-I", os.path.join(N.HERE, "eipmap.py"), "gta-" + a.name, "GTA3.EXE", str(a.secs)])
            else:
                subprocess.run([sys.executable, "-I", os.path.join(N.HERE, "d3dprof.py"), "gta-" + a.name, str(a.secs)])
            close()
            return
        watch = "start=C:\\TRIDTEST|D3DHANG.EXE %sHANG.TXT %sHANG.BIN %d" % (D, D, a.secs)
        if a.game:                                  # pilnowanie obejmuje też dojście
            N.desk(*go, "key=13,160", watch)
            walk(a.name)
        else:
            N.desk(*go, watch, "pause=300", "key=13,160")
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
