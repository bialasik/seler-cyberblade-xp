#!/usr/bin/env python3
"""dos.py: Tecra w trybie MS-DOS (docs-pl/05). Rozmawia z DAGENT.COM, który zostaje w pamięci pod programem.

  dos.py [-n NAZWA] [-t] [krok ...]

Każde wywołanie wykonuje kroki, wypisuje stan i ekran: tekst wprost, grafikę jako work/results/dos/NAZWA.png.
Program na Tecrze działa dalej między wywołaniami.

  dos.py install                    raz: linia w AUTOEXEC.BAT (z kopią AUTOEXEC.DAG); uninstall ją usuwa
  dos.py enter                      wgraj agenta, zrestartuj Tecrę i poczekaj na DOS (z Windows albo z DOS-u)
  dos.py                            co teraz widać
  dos.py 'run=C:\\WOLF3D|WOLF3D.EXE' pause=5   uruchom program (COMMAND.COM /C dla poleceń: 'cmd=C:\\|DIR')
  dos.py wait=60                    czekaj na koniec programu, najwyżej 60 s
  dos.py still=30,2                 czekaj, aż obraz będzie stał 2 s, najwyżej 30 s
  dos.py key=enter key=up,500 type=abc         klawisze (po przecinku: ile ms trzymać); też down= i up=
  dos.py 'put=plik|C:\\X\\PLIK' 'get=C:\\X\\PLIK|plik' 'ls=C:\\X\\*.*' 'rm=…' 'mkdir=…'    gdy nic nie działa
  dos.py freeze | thaw              zatrzymaj program (najwyżej 20 s) i puść dalej
  dos.py kill                       zakończ program; nie pomoże w trybie chronionym, wtedy reboot
  dos.py limit=600                  po tylu sekundach ciszy Tecra sama się zrestartuje (0: nigdy)
  dos.py quit=90                    koniec agenta, dalej startuje Windows; czekaj na niego najwyżej 90 s
  dos.py reboot=90                  restart, wstaje Windows

  -t  bez obrazu, sam stan
Kod wyjścia: 0, 1 krok się nie udał, 2 brak łączności. Uruchamiać przez python3 -I.
"""
import argparse
import hashlib
import os
import random
import re
import socket
import struct
import sys
import time
import zlib
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import tecractl as T

ROOT = os.path.dirname(os.path.dirname(HERE))
OUT = os.path.join(ROOT, "work", "results", "dos")
BUILD = os.path.join(HERE, "dos", "build")
DIR = "C:\\TRIDTEST\\DOS\\"
LINE = "IF EXIST C:\\TRIDTEST\\DOS\\GO.FLG CALL C:\\TRIDTEST\\DOS\\DOSRUN.BAT"
PORT = 7098
MAX = 1400

(STATUS, PEEK, POKE, IO, KBC, FREEZE, THAW, REBOOT, KILL, LIMIT) = range(10)
(EXEC, READ, WRITE, LIST, DELETE, MKDIR, RMDIR, QUIT, MODE, CLOSE) = range(32, 42)


class DosError(Exception):
    pass


DOSERR = {1: "zła funkcja", 2: "nie ma pliku", 3: "nie ma katalogu", 5: "odmowa dostępu", 8: "za mało pamięci",
          15: "nie ma dysku", 18: "nie ma więcej plików", 21: "dysk niegotowy", 39: "pełny dysk", 80: "już istnieje"}
STAT = struct.Struct("<HBBBB HH IIIIIIII HHHHHHH BBBBBB H 64s")
FIELDS = ("version running job freeze cpu code runs ticks now started took quiet limit frames resets "
          "stray ss sp cs ip seg psp indos mode irq pic1 pic2 a20 mhz name").split()


class Dos:
    def __init__(self, host, port, token):
        self.to, self.token = (host, port), token
        self.s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.nr = random.randrange(65536)
        self.lost = 0

    def call(self, op, data=b"", timeout=10.0, busy=0):
        """Jedno pytanie; powtarzane, aż przyjdzie odpowiedź. busy: ile razy ponowić wynik „zajęty”."""
        while True:
            self.nr = self.nr + 1 & 0xFFFF
            q = self.token + struct.pack("<HBB", self.nr, op, 0) + data
            end, gap, first = time.monotonic() + timeout, 0.05, True
            while True:
                if time.monotonic() > end:
                    raise DosError("brak odpowiedzi")
                try:
                    self.s.sendto(q, self.to)
                except OSError:                 # sieć chwilowo niedostępna
                    time.sleep(0.2)
                self.lost += not first
                first = False
                r = self.answer(op, min(gap, max(0.01, end - time.monotonic())))
                gap = min(gap * 1.6, 0.5)
                if r is None:
                    continue
                if r[0] == 1:                   # w toku
                    time.sleep(0.05)
                    end = max(end, time.monotonic() + 5) if op >= EXEC else end
                    continue
                break
            if r[0] == 2 and busy > 0:
                busy -= 1
                time.sleep(0.003)
                continue
            if r[0] & 0x80:
                e = r[0] & 0x7F
                raise DosError("błąd DOS-u %d%s" % (e, " (%s)" % DOSERR[e] if e in DOSERR else ""))
            if r[0]:
                raise DosError({2: "zajęty: działa program", 3: "zła operacja",
                                4: "nie w tym trybie procesora"}.get(r[0], "wynik %d" % r[0]))
            return r[1]

    def answer(self, op, wait):
        end = time.monotonic() + wait
        while (left := end - time.monotonic()) > 0:
            self.s.settimeout(left)
            try:
                d = self.s.recv(2048)
            except OSError:
                return None
            if len(d) >= 6 and d[:2] == b"DA" and struct.unpack_from("<H", d, 2)[0] == self.nr and d[5] == op:
                return d[4], d[6:]
        return None

    def status(self, timeout=10.0):
        d = self.call(STATUS, timeout=timeout)
        st = dict(zip(FIELDS, STAT.unpack(d[:STAT.size])))
        st["name"] = st["name"].split(b"\0")[0].decode("cp852", "replace")
        return st

    def peek(self, at, n, size=4):
        out = []
        while n:
            k = min(n, MAX)
            out.append(self.call(PEEK, struct.pack("<IHB", at, k, size if k % size == 0 and at % size == 0 else 1)))
            at, n = at + k, n - k
        return b"".join(out)

    def poke(self, at, data, size=1):
        for i in range(0, len(data), MAX - 8):
            self.call(POKE, struct.pack("<IB", at + i, size) + data[i:i + MAX - 8])

    def io(self, *ops):
        """("in8", port), ("out8", port, v), ("regs", port, pierwszy, ile), ("many", port, ile) … → bajty"""
        code = {"in8": 0, "out8": 1, "in16": 2, "out16": 3, "in32": 4, "out32": 5, "regs": 6, "wait": 7, "many": 8}
        b = b""
        for o in ops:
            k = code[o[0]]
            b += struct.pack("<BH", k, o[1])
            b += {1: "<B", 3: "<H", 5: "<I", 6: "<BB", 8: "<H"}.get(k) and struct.pack(
                {1: "<B", 3: "<H", 5: "<I", 6: "<BB", 8: "<H"}[k], *o[2:]) or b""
        return self.call(IO, b)

    def pci(self, bus, dev, fn, reg):
        a = 0x80000000 | bus << 16 | dev << 11 | fn << 8 | reg
        return struct.unpack("<I", self.io(("out32", 0xCF8, a), ("in32", 0xCFC)))[0]

    # pliki -------------------------------------------------------------
    def put(self, data, remote):
        name, at = remote.encode("cp852") + b"\0", 0
        step = MAX - len(name) - 5
        while at == 0 or at < len(data):
            self.call(WRITE, struct.pack("<IB", at, len(name)) + name + data[at:at + step], 30)
            at += step
        self.call(CLOSE)

    def get(self, remote):
        out, at = [], 0
        while True:
            d = self.call(READ, struct.pack("<IH", at, MAX) + remote.encode("cp852") + b"\0", 30)
            out.append(d)
            at += len(d)
            if len(d) < MAX:
                return b"".join(out)

    def ls(self, pattern):
        out = []
        while True:
            d = self.call(LIST, struct.pack("<H", len(out)) + pattern.encode("cp852") + b"\0", 30)
            for i in range(0, len(d), 22):
                a, t, dt, size, name = struct.unpack("<BHHI13s", d[i:i + 22])
                out.append((name.split(b"\0")[0].decode("cp852", "replace"), size, a,
                            "%04d-%02d-%02d %02d:%02d" % (1980 + (dt >> 9), dt >> 5 & 15, dt & 31, t >> 11, t >> 5 & 63)))
            if len(d) + 22 <= MAX:
                return out

    # klawisze -----------------------------------------------------------
    def scan(self, codes, up=False):
        for c in codes:
            self.call(KBC, bytes((0xD2, c | 0x80 if up and c != 0xE0 else c)), busy=300)

    def press(self, name, ms=60):
        c = keycode(name)
        self.scan(c)
        time.sleep(ms / 1000)
        self.scan(c, True)

    def type(self, text):
        for ch in text:
            shift = ch in SHIFTED or ch.isupper()
            c = keycode(SHIFTED.get(ch, ch.lower()))
            if shift:
                self.scan([0x2A])
            self.scan(c)
            time.sleep(0.03)
            self.scan(c, True)
            if shift:
                self.scan([0x2A], True)
            time.sleep(0.03)

    # obraz ---------------------------------------------------------------
    def screen(self):
        """("text", wiersze) albo ("grafika", szerokość, wysokość, RGB, opis); program na ten czas stoi"""
        self.call(FREEZE)
        try:
            return self.screen_frozen()
        finally:
            self.call(THAW)

    def regs(self, port, n):
        old = self.io(("in8", port))[0]
        return self.io(("regs", port, 0, n), ("out8", port, old))

    def screen_frozen(self):
        misc = self.io(("in8", 0x3CC))[0]
        crt = 0x3D4 if misc & 1 else 0x3B4
        gr, cr, sr = self.regs(0x3CE, 9), self.regs(crt, 0x40), self.regs(0x3C4, 5)
        start = cr[0x0C] << 8 | cr[0x0D]
        height = (cr[0x12] | (cr[7] & 2) << 7 | (cr[7] & 0x40) << 3) + 1
        width = (cr[1] + 1) * 8
        if not gr[6] & 1:
            cols, rows = cr[1] + 1, height // ((cr[9] & 31) + 1)
            base = 0xB0000 if (gr[6] >> 2 & 3) == 2 else 0xB8000
            d = self.peek(base + start * 2 % 0x8000, min(cols * rows * 2, 0x8000 - start * 2 % 0x8000), 2)
            return "text", [d[y * cols * 2:(y + 1) * cols * 2:2].replace(b"\0", b" ").decode("cp852", "replace").rstrip()
                            for y in range(rows)]
        lines = ((cr[9] & 31) + 1) * (2 if cr[9] & 0x80 else 1)
        split = ((cr[0x18] | (cr[7] & 0x10) << 4 | (cr[9] & 0x40) << 3) + 1) // lines   # stąd obraz od adresu 0
        height //= lines
        split = min(split, height)
        idx = self.io(("in8", 0x3C8))[0]
        d = self.io(("out8", 0x3C7, 0), ("many", 0x3C9, 768), ("out8", 0x3C8, idx))
        pal = [bytes(min(255, (v & 63) * 255 // 63) for v in d[i * 3:i * 3 + 3]) for i in range(256)]
        pitch, ext = cr[0x13] * 8, self.trident()
        if ext and ext["linear"]:
            return self.linear(ext, width, height, start, pal)
        if gr[5] & 0x40:                        # 256 kolorów: 13h albo tryb X
            width //= 2
            if sr[4] & 8:
                px = self.wrap(start * 4, pitch * split) + self.wrap(0, pitch * (height - split))
            else:
                px, pl = bytearray(pitch * height), self.planes(start, pitch // 4, split, height)
                for k in range(4):
                    px[k::4] = pl[k]
            note = "tryb %s, 256 kolorów" % ("13h" if sr[4] & 8 else "X")
            rgb = b"".join(b"".join([pal[c] for c in px[y * pitch:y * pitch + width]]) for y in range(height))
        else:                                   # 16 kolorów w płaszczyznach
            pitch = cr[0x13] * 2
            pl = self.planes(start, pitch, split, height)
            self.io(("in8", 0x3DA))
            a = b"".join(self.io(("in8", 0x3DA), ("out8", 0x3C0, i), ("in8", 0x3C1)) for i in range(16))
            self.io(("in8", 0x3DA), ("out8", 0x3C0, 0x20))
            at = [pal[a[i * 2 + 1] & 63] for i in range(16)]
            note, rows = "16 kolorów", []
            for y in range(height):
                r = [p[y * pitch:y * pitch + width // 8] for p in pl]
                rows.append(b"".join(at[(r[0][x] >> b & 1) | (r[1][x] >> b & 1) << 1 | (r[2][x] >> b & 1) << 2
                                        | (r[3][x] >> b & 1) << 3] for x in range(width // 8) for b in range(7, -1, -1)))
            rgb = b"".join(rows)
        return "grafika", width, height, rgb, note

    def wrap(self, at, n):
        """Okno A0000 z zawijaniem po 64 KB, jak przy wyświetlaniu."""
        out = b""
        while len(out) < n:
            o = (at + len(out)) % 0x10000
            out += self.peek(0xA0000 + o, min(n - len(out), 0x10000 - o))
        return out

    def planes(self, start, pitch, split, height):
        old = self.regs(0x3CE, 9)
        idx, out = self.io(("in8", 0x3CE))[0], []
        self.io(("out16", 0x3CE, 5 | (old[5] & ~8) << 8))
        for k in range(4):
            self.io(("out16", 0x3CE, 4 | k << 8))
            out.append(self.wrap(start, pitch * split) + self.wrap(0, pitch * (height - split)))
        self.io(("out16", 0x3CE, 4 | old[4] << 8), ("out16", 0x3CE, 5 | old[5] << 8), ("out8", 0x3CE, idx))
        return out

    def trident(self):
        return None

    def linear(self, ext, width, height, start, pal):
        raise DosError("tryb liniowy: do zrobienia")


SHIFTED = dict(zip('!@#$%^&*()_+{}|:"<>?~', "1234567890-=[]\\;',./`"))
KEYS = {"esc": 1, "backspace": 14, "tab": 15, "enter": 28, "ctrl": 29, "lshift": 42, "shift": 42, "rshift": 54, "alt": 56,
        "space": 57, " ": 57, "caps": 58, "gray*": 55, "gray-": 74, "gray+": 78}
KEYS.update({c: i + 2 for i, c in enumerate("1234567890-=")})
KEYS.update({c: i + 16 for i, c in enumerate("qwertyuiop[]")})
KEYS.update({c: i + 30 for i, c in enumerate("asdfghjkl;'`")})
KEYS.update({c: i + 43 for i, c in enumerate("\\zxcvbnm,./")})
KEYS.update({"f%d" % i: 58 + i for i in range(1, 11)}, f11=87, f12=88)
GRAY = {"up": 72, "down": 80, "left": 75, "right": 77, "home": 71, "end": 79, "pgup": 73, "pgdn": 81, "ins": 82,
        "del": 83, "ralt": 56, "rctrl": 29}


def keycode(name):
    n = name.lower() if len(name) > 1 else name
    if n in GRAY:
        return [0xE0, GRAY[n]]
    if n in KEYS:
        return [KEYS[n]]
    raise DosError("nie znam klawisza „%s”" % name)


def png(path, w, h, rgb):
    def ch(t, c):
        return struct.pack(">I", len(c)) + t + c + struct.pack(">I", zlib.crc32(t + c))
    raw = b"".join(b"\0" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + ch(b"IDAT", zlib.compress(raw, 6)) + ch(b"IEND", b""))


def describe(st):
    sec = lambda t: (t & 0xFFFFFFFF) * 1.048576 / st["mhz"]
    if st["running"]:
        s = "działa %s od %.0f s (CS:IP %04X:%04X%s)" % (st["name"], sec(st["now"] - st["started"]), st["cs"], st["ip"],
                                                        ", DOS w środku operacji" if st["indos"] else "")
    elif st["runs"]:
        how = {0: "", 1: ", przerwany Ctrl+C", 2: ", błąd urządzenia", 3: ", został w pamięci"}
        c = st["code"]
        s = "%s: %s po %.1f s" % (st["name"], "nie uruchomił się, błąd %d" % (c & 127) if c & 0x8000 else
                                  "zakończony na żądanie" if c & 255 == 0x7F else
                                  "koniec, kod %d%s" % (c & 255, how.get(c >> 8, "")), sec(st["took"]))
    else:
        s = "nic nie działa"
    if st["freeze"]:
        s += ", zatrzymany"
    if st["stray"] > 5000:
        s += "; linia IRQ karty zajęta przez inne urządzenie"
    return s


def autoexec(s, on):
    """Linia w AUTOEXEC.BAT; pierwsza kopia zostaje jako AUTOEXEC.DAG."""
    _, d = s.call("GET", "C:\\AUTOEXEC.BAT", timeout=30)
    t = d.decode("latin-1")
    rows = [r for r in t.replace("\r\n", "\n").split("\n") if "\\DOSRUN.BAT" not in r.upper()]
    while rows and not rows[-1].strip():
        rows.pop()
    if on:
        if LINE in t:
            return "linia już jest"
        if not T.remote_exists(s, "C:\\AUTOEXEC.DAG"):
            s.call("PUT", "C:\\AUTOEXEC.DAG", data=d, timeout=30)
        rows.append(LINE)
    s.call("PUT", "C:\\AUTOEXEC.BAT", data=("\r\n".join(rows) + "\r\n").encode("latin-1"), timeout=30)
    return "dopisana" if on else "usunięta"


def in_dos(d, timeout):
    try:
        d.call(STATUS, timeout=timeout)
        return True
    except DosError:
        return False


def enter(conf, d, timeout):
    """Świeży DOS z aktualnym agentem, z Windows albo z DOS-u."""
    files = [(f, open(os.path.join(BUILD, f), "rb").read()) for f in ("DAGENT.COM", "DOSRUN.BAT")]
    files += [("DAGENT.CFG", d.token + socket.inet_aton(d.to[0]) + struct.pack("<H", d.to[1])), ("GO.FLG", b"1\r\n")]
    if in_dos(d, 1):
        for f, b in files:
            d.put(b, DIR + f)
        d.call(REBOOT)
        time.sleep(3)
    else:
        s = T.wait_agent(conf, 60, quiet=True)
        try:
            _, a = s.call("GET", "C:\\AUTOEXEC.BAT", timeout=30)
            if LINE.encode() not in a:
                raise DosError("najpierw: dos.py install")
            s.call("MKDIR", DIR[:-1])
            for f, b in files:
                s.call("PUT", DIR + f, data=b, timeout=60)
            s.call("REBOOT")
        finally:
            s.close()
    print("Tecra się restartuje do DOS-u")
    t0 = time.monotonic()
    while time.monotonic() - t0 < timeout:
        if in_dos(d, 2):
            print("DOS po %d s" % (time.monotonic() - t0))
            return
    raise DosError("brak odpowiedzi z DOS-u po %d s" % timeout)


def back(conf, limit):
    """Czekanie na Windows po quit albo reboot."""
    if conf and limit > 0:
        t0 = time.monotonic()
        T.wait_agent(conf, limit, quiet=True).close()
        print("Windows po %d s" % (time.monotonic() - t0))


def show(d, a, st):
    kind, *r = d.screen()
    if kind == "text":
        rows = r[0]
        while rows and not rows[-1]:
            rows.pop()
        print("\n".join("| " + x for x in rows) or "(pusty ekran)")
        return
    w, h, rgb, note = r
    name = a.name
    if not name:
        k = [int(f[:-4]) for f in os.listdir(OUT) if re.fullmatch(r"\d+\.png", f)]
        name = "%04d" % (max(k, default=0) + 1)
    path = os.path.join(OUT, name + ".png")
    png(path, w, h, rgb)
    print("zrzut %s: %d×%d, %s" % (os.path.relpath(path, ROOT), w, h, note))


def step(d, a, conf, s):
    """Jeden krok; zwraca False, gdy po nim nie ma już czego oglądać."""
    k, _, v = s.partition("=")
    if k in ("install", "uninstall"):
        w = T.wait_agent(conf, 60, quiet=True)
        try:
            print("AUTOEXEC.BAT: " + autoexec(w, k == "install"))
        finally:
            w.close()
        return False
    if k == "enter":
        enter(conf, d, int(v or 240))
    elif k in ("run", "cmd"):
        where, _, prog = v.partition("|")
        prog, _, args = prog.partition(" ") if k == "run" else ("C:\\COMMAND.COM", "", "/C " + prog)
        if k == "run" and "\\" not in prog:
            prog = where.rstrip("\\") + "\\" + prog
        d.call(EXEC, b"\0".join(x.encode("cp852") for x in (where, prog, " " + args if args else "")) + b"\0", 15)
        time.sleep(0.3)
    elif k == "wait":
        end = time.monotonic() + float(v)
        while d.status()["running"] and time.monotonic() < end:
            time.sleep(0.3)
    elif k == "still":
        lim, _, n = v.partition(",")
        end, last, since = time.monotonic() + float(lim), None, 0
        while time.monotonic() < end:
            now = d.screen()
            if now != last:
                last, since = now, time.monotonic()
            elif time.monotonic() - since >= float(n or 2):
                break
            time.sleep(0.5)
    elif k == "pause":
        time.sleep(float(v))
    elif k == "key":
        n, _, ms = v.rpartition(",") if re.search(r".,\d+$", v) else (v, "", "60")
        d.press(n, int(ms))
        time.sleep(0.1)
    elif k in ("down", "up"):
        d.scan(keycode(v), k == "up")
    elif k == "type":
        d.type(v)
        time.sleep(0.1)
    elif k == "put":
        l, _, r = v.partition("|")
        d.put(open(l, "rb").read(), r)
    elif k == "get":
        r, _, l = v.partition("|")
        b = d.get(r)
        if l:
            open(l, "wb").write(b)
            print("%s: %d B" % (l, len(b)))
        else:
            print(b.decode("cp852", "replace").replace("\r\n", "\n").rstrip())
    elif k == "ls":
        for n, size, at, t in d.ls(v or "C:\\*.*"):
            print("%-13s %10s  %s" % (n, "<DIR>" if at & 16 else size, t))
    elif k in ("rm", "mkdir", "rmdir"):
        d.call({"rm": DELETE, "mkdir": MKDIR, "rmdir": RMDIR}[k], v.encode("cp852") + b"\0", 20)
    elif k == "limit":
        d.call(LIMIT, struct.pack("<I", int(v)))
    elif k in ("freeze", "thaw"):
        d.call(FREEZE if k == "freeze" else THAW)
    elif k == "kill":
        d.call(KILL)
        end = time.monotonic() + 5
        while (run := d.status()["running"]) and time.monotonic() < end:
            time.sleep(0.2)
        if run:
            raise DosError("program nie daje się zakończyć (zostaje reboot)")
    elif k == "reboot":
        d.call(REBOOT)
        back(conf, float(v or 0))
        return False
    elif k == "quit":
        d.call(QUIT, timeout=5)
        back(conf, float(v or 0))
        return False
    elif k != "look":
        raise DosError("nie znam kroku „%s”" % s)
    return True


def main(argv):
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("-n", "--name")
    a.add_argument("-t", "--text", action="store_true")
    a.add_argument("--host", help="adres i port zamiast work/tecra.ini (próby w emulatorze)")
    a.add_argument("--token", help="token zamiast work/tecra.ini, szesnastkowo")
    a.add_argument("steps", nargs="*")
    a = a.parse_args(argv)
    os.makedirs(OUT, exist_ok=True)
    conf = None
    if a.host:
        h, _, p = a.host.partition(":")
        d = Dos(h, int(p or PORT), bytes.fromhex(a.token))
    else:
        conf = T.load_conf(argparse.Namespace(agent_timeout=60, port=None, conf=None))
        d = Dos(conf["agent_ip"], PORT, hashlib.sha256(conf["token"].encode()).digest()[:8])
    try:
        for s in a.steps:
            if not step(d, a, conf, s):
                return 0
        st = d.status(5)
        print(describe(st))
        if not a.text:
            show(d, a, st)
        return 0
    except (DosError, T.AgentError) as e:
        print("%s" % e)
        return 2 if str(e) == "brak odpowiedzi" else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
