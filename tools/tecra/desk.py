#!/usr/bin/env python3
"""desk.py: ekran i okna Tecry na żywo (docs-pl/05). Program na Tecrze działa dalej między wywołaniami.

  desk.py [-n NAZWA] [-t] [krok ...]

Każde wywołanie wykonuje kroki, wypisuje otwarte okna z treścią (napisy, przyciski, komunikaty) i zapisuje
zrzut ekranu do work/results/desk/NAZWA.png (domyślnie kolejny numer). Kroki, pełny opis w desk/desk.c:

  desk.py                                       co teraz widać
  desk.py 'start=C:\\GRA|SETUP.EXE' wait=20      uruchom i wróć, gdy coś się pojawi, najpóźniej po 20 s
  desk.py 'click=Next >' wait=30                naciśnij przycisk po napisie i poczekaj na skutek
  desk.py 'type=C:\\GRA' key=13 wait=60          pisz, Enter, czekaj na następny komunikat
  desk.py only=GAME.EXE at=320,240 still=20,3   kliknij w punkt, ale tylko gdy na wierzchu jest GAME.EXE;
                                                wróć, gdy obraz stoi od 3 s
  desk.py mods=GAME.EXE                         biblioteki wczytane przez grę
  desk.py close=GAME.EXE wait=5                 poproś o zamknięcie (kill= kończy proces)

  -t  bez zrzutu, sam tekst
Kod wyjścia: 0, 1 krok się nie udał, 2 brak łączności. Uruchamiać przez python3 -I.
"""
import argparse
import hashlib
import os
import re
import struct
import sys
import zlib
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import tecractl as T

ROOT = os.path.dirname(os.path.dirname(HERE))
OUT = os.path.join(ROOT, "work", "results", "desk")
DIR = "C:\\TRIDTEST\\"
FILES = ((os.path.join(HERE, "desk", "build", "desk.exe"), "DESK.EXE"),
         (os.path.join(ROOT, "glide", "tests", "build", "keyinj.vxd"), "KEYINJ.VXD"))


def send_tools(s, force=False):
    """Programy na Tecrze: tylko gdy się zmieniły."""
    for path, name in FILES:
        if not os.path.exists(path):
            continue
        d = open(path, "rb").read()
        mark, h = os.path.join(OUT, "." + name), hashlib.sha256(d).hexdigest()
        if force or not os.path.exists(mark) or open(mark).read() != h:
            s.call("PUT", DIR + name, data=d, timeout=60)
            open(mark, "w").write(h)


def unpack(d):
    """DESK.IMG -> szerokość, wysokość, piksele RGB565 w bajtach"""
    m, w, h = struct.unpack("<4sHH", d[:8])
    assert m == b"DSK1", "zły zrzut"
    out, i = [], 8
    while i + 2 <= len(d):
        n = d[i] | d[i + 1] << 8
        if n & 0x8000:
            out.append(d[i + 2:i + 4] * (n & 0x7FFF))
            i += 4
        else:
            out.append(d[i + 2:i + 2 + n * 2])
            i += 2 + n * 2
    return w, h, b"".join(out)


def png(path, w, h, px):
    v = struct.unpack("<%dH" % (w * h), px)
    tab = {c: bytes(((c >> 11) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31)) for c in set(v)}

    def ch(t, c):
        return struct.pack(">I", len(c)) + t + c + struct.pack(">I", zlib.crc32(t + c))
    raw = b"".join(b"\0" + b"".join([tab[c] for c in v[y * w:y * w + w]]) for y in range(h))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + ch(b"IDAT", zlib.compress(raw, 6)) + ch(b"IEND", b""))


def changed(w, h, px):
    """Czym obraz różni się od poprzedniego zrzutu."""
    path = os.path.join(OUT, ".last")
    old = open(path, "rb").read() if os.path.exists(path) else b""
    open(path, "wb").write(struct.pack("<HH", w, h) + px)
    if old[:4] != struct.pack("<HH", w, h):
        return "inny rozmiar niż poprzednio"
    old, n = old[4:], w * 2
    rows = [y for y in range(h) if old[y * n:y * n + n] != px[y * n:y * n + n]]
    if not rows:
        return "bez zmian od poprzedniego"
    x0, x1 = w, 0
    for y in rows:
        a, b = old[y * n:y * n + n], px[y * n:y * n + n]
        d = int.from_bytes(a, "little") ^ int.from_bytes(b, "little")
        x0, x1 = min(x0, ((d & -d).bit_length() - 1) // 16), max(x1, (d.bit_length() - 1) // 16)
    return "zmiana od poprzedniego: %d,%d–%d,%d" % (x0, rows[0], x1, rows[-1])


def main(argv):
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("-n", "--name")
    a.add_argument("-t", "--text", action="store_true")
    a.add_argument("--agent-timeout", type=int, default=60)
    a.add_argument("steps", nargs="*")
    a = a.parse_args(argv)
    os.makedirs(OUT, exist_ok=True)
    steps = list(a.steps)
    if "look" not in steps:
        steps.append("look")
    if not a.text and "shot" not in steps:
        steps.append("shot")
    limit = 30 + sum(int(m[1]) for m in (re.match(r"(?:wait|still)=(\d+)", s) for s in steps) if m) \
        + sum(int(m[1]) / 1000 for m in (re.match(r"pause=(\d+)", s) for s in steps) if m)
    conf = T.load_conf(argparse.Namespace(agent_timeout=a.agent_timeout, port=None, conf=None))
    try:
        s = T.wait_agent(conf, a.agent_timeout, quiet=True)
    except T.AgentError as e:
        print("brak łączności: %s" % e)
        return 2
    try:
        send_tools(s)
        s.call("PUT", DIR + "DESK.CMD", data="\r\n".join(steps).encode("cp1250") + b"\r\n")
        for again in (0, 1):
            try:
                r, _ = s.call("RUN", int(limit * 1000), 0, DIR[:-1], DIR + "DESK.EXE", timeout=limit + 30)
                break
            except T.AgentError:                # program skasowany z Tecry
                if again:
                    raise
                send_tools(s, True)
        _, log = s.call("GET", DIR + "DESK.LOG", timeout=30)
        print(log.decode("cp1250", "replace").replace("\r\n", "\n").rstrip())
        if r[1] == "1":
            print("DESK.EXE nie skończył w %d s" % limit)
        if not a.text and r[1] != "1":
            _, d = s.call("GET", DIR + "DESK.IMG", timeout=60)
            w, h, px = unpack(d)
            name = a.name
            if not name:
                k = [int(f[:-4]) for f in os.listdir(OUT) if re.fullmatch(r"\d+\.png", f)]
                name = "%04d" % (max(k, default=0) + 1)
            path = os.path.join(OUT, name + ".png")
            png(path, w, h, px)
            print("zrzut %s (%s)" % (os.path.relpath(path, ROOT), changed(w, h, px)))
        return 1 if int(r[0]) else 0
    except (T.AgentError, OSError) as e:
        print("przerwane: %s" % e)
        return 2
    finally:
        s.close()


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
