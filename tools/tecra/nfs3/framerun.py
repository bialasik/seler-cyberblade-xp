#!/usr/bin/env python3
"""framerun.py: puszcza klatki z m2kframe.py przez FRAMEBENCH.EXE na Tecrze, pod strażnikiem GPUWD.EXE (docs-pl/46).

    python3 -I tools/tecra/nfs3/framerun.py KATALOG NAZWA [NAZWA ...] [obraz=0,5]

Pulpit Tecry stoi przez kilka sekund na klatkę. Wyniki: KATALOG/NAZWA.txt. Z obraz= także
obrazy podanych wariantów: KATALOG/NAZWA-nn.png.
"""
import os
import struct
import sys
import zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nfsrun as N
D = "C:\\TRIDTEST\\"



def png(path, raw):
    """Obraz 1024x768 RGB565 do PNG."""
    v = struct.unpack("<%dH" % (1024 * 768), raw)
    rows = b"".join(b"\0" + b"".join(bytes(((x >> 11) * 255 // 31, (x >> 5 & 63) * 255 // 63, (x & 31) * 255 // 31)) for x in v[y * 1024:y * 1024 + 1024])
                    for y in range(768))
    chunk = lambda t, c: struct.pack(">I", len(c)) + t + c + struct.pack(">I", zlib.crc32(t + c))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 1024, 768, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows, 6))
                + chunk(b"IEND", b""))


def main():
    d, names = sys.argv[1], [x for x in sys.argv[2:] if not x.startswith("obraz=")]
    imgs = [int(y) for x in sys.argv[2:] if x.startswith("obraz=") for y in x[6:].split(",")]
    exe = os.path.join(os.path.dirname(N.TECRA), "tecra", "bench", "build", "framebench.exe")
    N.agent("PUT", D + "FRAMEBEN.EXE", data=open(exe, "rb").read(), timeout=60)
    N.desk("start=%s|GPUWD.EXE %sWD.TXT 600" % (D[:-1], D), "pause=1500")
    try:
        N.agent("RUN", 5000, 0, D[:-1], D + "GPUWD.EXE check")
        for n in names:
            for ext in ("frm", "tex"):
                N.agent("PUT", "%sF.%s" % (D, ext.upper()), data=open(os.path.join(d, n + "." + ext), "rb").read(), timeout=120)
            N.agent("RUN", 90000, 0, D[:-1], D + "FRAMEBEN.EXE %sF.TXT %sF.FRM %sF.TEX%s" % (D, D, D, " %sFI" % D if imgs else ""), timeout=120)
            t = N.agent("GET", D + "F.TXT", timeout=30).decode("utf-8", "replace")
            open(os.path.join(d, n + ".txt"), "w").write(t)
            for i in imgs:
                png(os.path.join(d, "%s-%02d.png" % (n, i)), N.agent("GET", "%sFI%02d.IMG" % (D, i), timeout=60))
            if imgs:
                for i in range(24):
                    try:
                        N.agent("DEL", "%sFI%02d.IMG" % (D, i))
                    except Exception:
                        break
            print("==", n, *[x for x in t.splitlines() if " us " in x or "inne niz" in x or "kod" in x or "przerw" in x or "skoncz" in x],
                  sep="\n", flush=True)
    finally:
        N.agent("RUN", 10000, 0, D[:-1], D + "GPUWD.EXE stop")
        for f in ("F.FRM", "F.TEX"):
            try:
                N.agent("DEL", D + f)
            except Exception:
                pass


if __name__ == "__main__":
    main()
