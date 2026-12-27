#!/usr/bin/env python3
"""tribench.py: koszt zapisu trójkątów w oryginale i we własnej pętli, na Tecrze (docs-pl/46, etap 6).

  python3 -I tools/tecra/nfs3/tribench.py DANE.TRI[:SZERxWYS] [...]      dane z mktri.py; "-": tylko koszt palet; rozmiar ekranu
                                                                        dla filtra pustych trójkątów (docs-pl/48), domyślnie 640x480

Pulpit Tecry stoi przez 1-2 sekundy na plik. Układ niczego nie rysuje: słowa idą do nieużywanego bufora listy. Wyniki obok
danych, z rozszerzeniem .txt.
"""
import os
import sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import nfsrun as N
D = "C:\\TRIDTEST\\"
EXE = os.path.join(HERE, "..", "bench", "build", "tribench.exe")


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    N.agent("PUT", D + "TRIBENCH.EXE", data=open(EXE, "rb").read(), timeout=30)
    try:
        for path in sys.argv[1:]:
            path, _, size = path.partition(":")
            if path != "-":
                N.agent("PUT", D + "TB.TRI", data=open(path, "rb").read(), timeout=60)
            r = N.agent("RUN", 60000, 0, D[:-1], D + "TRIBENCH.EXE " + D + "TB.TXT " + (path if path == "-" else D + "TB.TRI") + " " + size.replace("x", " "), timeout=80)
            txt = N.agent("GET", D + "TB.TXT", timeout=30).decode("latin-1").replace("\r", "")
            N.agent("DEL", D + "TB.TXT")
            if path != "-":
                open(os.path.splitext(path)[0] + ".txt", "w").write(txt)
            print("=== %s %s\n%s" % (os.path.basename(path), r[:4].hex() if isinstance(r, bytes) else r, txt), flush=True)
    finally:
        if any(p != "-" for p in sys.argv[1:]):
            N.agent("DEL", D + "TB.TRI")


if __name__ == "__main__":
    main()
