#!/usr/bin/env python3
"""tecractl.py: sterowanie agentem na Tecrze (docs/05-testing-on-the-tecra.md).

Agent (tools/tecra/agent, C:\\TRIDTEST\\TAGENT.EXE na Tecrze) sam łączy się z Makiem i ponawia
połączenie co sekundę. Każde wywołanie tego skryptu otwiera port TCP, czeka na agenta,
wykonuje polecenie i kończy sesję. Zdarzenia i puls przychodzą osobno po UDP ("watch").

Pierwsze kroki:
  tecractl.py init --mac-ip 192.168.1.10 [--agent-ip 192.168.1.50]
  tecractl.py serve-agent          # na Tecrze w IE: http://<mac-ip>:8000/, pobrać i uruchomić
  tecractl.py info
  tecractl.py setup-orig           # raz: kopia oryginalnego HAL-a jako TRI9910O.DLL
  tecractl.py deploy-hal hal/build/trid9910.dll

Konfiguracja: work/tecra.ini (ignorowany przez git). Uruchamiać przez python3 -I.

Protokół TCP (wiersze ASCII):
  wiadomość = pola rozdzielone spacją, "\\n", potem dane; ostatnie pole to długość danych.
  Pola: bajty spoza 0x21..0x7E oraz '%' jako %XX (tekst w cp1250), pusty tekst jako %00.
  Najwyżej 16 pól i 1023 znaki w wierszu.
  agent -> Mac na początku: HELLO proto token wersja bootid uptime_ms crashed nazwa 0
  Mac -> agent: polecenie; agent -> Mac: "OK pola... n" albo "ERR opis 0".
    PING 0                         -> OK uptime_ms 0
    INFO 0                         -> OK n, tekst klucz=wartość
    PUT ścieżka n + dane           -> OK 0 (zapis do ścieżka.tmp, potem zamiana)
    GET ścieżka 0                  -> OK n + dane
    LIST katalog|wzorzec 0         -> OK n, wiersze: nazwa TAB nazwa8.3 TAB rozmiar TAB atrybuty(hex)
    DEL ścieżka 0 | MKDIR ścieżka 0 | COPY źródło cel 0
    REPLACE cel źródło 0           -> wpis w WININIT.INI [rename] (pełne ścieżki 8.3)
    RUN limit_ms flagi katalog wiersz 0 -> OK kod przekroczony(0/1) czas_ms 0
                                      flagi: bit 0 = znacznik RUNNING na czas programu
    MARK 0|1 0 | HALMODE tryb 0 | STREAM 0|1 0
    REBOOT 0                       -> OK 0, potem restart z EWX_FORCE
    BYE 0                          -> OK 0, agent połączy się znowu po chwili
Datagramy UDP: opis w tools/tecra/tridev.h.
"""
import argparse
import configparser
import datetime
import hashlib
import http.server
import os
import secrets
import socket
import socketserver
import struct
import subprocess
import sys
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
WORK = os.path.join(ROOT, "work")
CONF = os.environ.get("TECRA_CONF") or os.path.join(WORK, "tecra.ini")   # TECRA_CONF: do testów
RESULTS = os.path.join(WORK, "results")
AGENT_EXE = os.path.join(ROOT, "tools", "tecra", "agent", "build", "tagent.exe")
ORIG_PKG = os.path.join(WORK, "files", "trid9910.dll")
ENC = "cp1250"                         # polski Windows 98
CFG_MARK = b"TAGENT-CONFIG-BLOCK\0"
CFG_SIZE = 256
TEST_DIR = "C:\\TRIDTEST"

UDP_HB = 0x42484454                    # "TDHB"
UDP_EV = 0x56454454                    # "TDEV"
EV_TYPES = {1: "MARK", 2: "DRIVERINIT", 3: "ENTER", 4: "LEAVE", 5: "TIMEOUT", 6: "CALL", 7: "REGS", 8: "BLT", 9: "QSTAT", 10: "OPAQUE", 11: "GUARD", 12: "TEXUP", 13: "GATE", 14: "KICK", 15: "TEXBLT", 16: "ALPHAZERO", 17: "TEXOPAQUE", 18: "PRESENT", 19: "BLENDFIX", 20: "EDGEFIX", 21: "DROPEMPTY"}
HAL_MODES = {0: "-", 1: "orig", 2: "measure", 3: "new"}

# Tabele callbacków (tools/tecra/tridev.h, TRIDEV_TAB_*): nazwa i pola od numeru 0
# (numer pola = offset w strukturze DDI / 4).
_D3D = (["dwSize", "ContextCreate", "ContextDestroy", "ContextDestroyAll", "SceneCapture",
         "lpReserved10", "lpReserved11", "RenderState", "RenderPrimitive", "dwReserved",
         "TextureCreate", "TextureDestroy", "TextureSwap", "TextureGetSurf"]
        + ["lpReserved%d" % i for i in range(12, 22)] + ["GetState"])
CB_TABLES = {
    1: ("DD", ["dwSize", "dwFlags", "DestroyDriver", "CreateSurface", "SetColorKey", "SetMode",
               "WaitForVerticalBlank", "CanCreateSurface", "CreatePalette", "GetScanLine",
               "SetExclusiveMode", "FlipToGDISurface"]),
    2: ("Surf", ["dwSize", "dwFlags", "DestroySurface", "Flip", "SetClipList", "Lock", "Unlock",
                 "Blt", "SetColorKey", "AddAttachedSurface", "GetBltStatus", "GetFlipStatus",
                 "UpdateOverlay", "SetOverlayPosition", "reserved4", "SetPalette"]),
    3: ("Pal", ["dwSize", "dwFlags", "DestroyPalette", "SetEntries"]),
    4: ("ExeBuf", ["dwSize", "dwFlags", "CanCreateExecuteBuffer", "CreateExecuteBuffer",
                   "DestroyExecuteBuffer", "LockExecuteBuffer", "UnlockExecuteBuffer"]),
    5: ("D3D", _D3D),
    6: ("HalInfo", {0x68: "GetDriverInfo"}),
    7: ("D3D3", ["dwSize", "dwFlags", "Clear2", "lpvReserved", "ValidateTextureStageState",
                 "DrawPrimitives2"]),
    8: ("Misc2", ["dwSize", "dwFlags", "Reserved", "CreateSurfaceEx", "GetDriverState",
                  "DestroyDDLocal"]),
    9: ("Misc", ["dwSize", "dwFlags", "GetAvailDriverMemory", "UpdateNonLocalHeap",
                 "GetHeapAlignment", "GetSysmemBltStatus"]),
    10: ("D3D2", ["dwSize", "dwFlags", "SetRenderTarget", "Clear", "DrawOnePrimitive",
                  "DrawOneIndexedPrimitive", "DrawPrimitives"]),
}


DP2_ID = 7 << 8 | 5                    # D3D3.DrawPrimitives2


def cb_name(cid):
    tab, field = (cid >> 8) & 0xFF, cid & 0xFF
    name, fields = CB_TABLES.get(tab, ("T%d" % tab, []))
    try:
        f = fields[field]
    except (IndexError, KeyError):
        f = "pole%d" % field
    return "%s.%s" % (name, f)


class AgentError(Exception):
    pass


def say(msg):
    print(msg, flush=True)


# ---------- kodowanie pól ----------

def enc_tok(v):
    b = str(v).encode(ENC)
    if not b:
        return "%00"
    return "".join(chr(c) if 0x21 <= c <= 0x7E and c != 0x25 else "%%%02X" % c for c in b)


def dec_tok(t):
    out = bytearray()
    i = 0
    while i < len(t):
        h = t[i + 1:i + 3]
        if t[i] == "%" and len(h) == 2 and all(ch in "0123456789abcdefABCDEF" for ch in h):
            out.append(int(h, 16))
            i += 3
        else:
            out.append(ord(t[i]))
            i += 1
    return bytes(out).split(b"\0")[0].decode(ENC, "replace")


# ---------- konfiguracja ----------

def load_conf(args):
    cp = configparser.ConfigParser()
    cp.read(CONF, encoding="utf-8")
    sec = cp["tecra"] if cp.has_section("tecra") else {}
    conf = {
        "mac_ip": sec.get("mac_ip", ""),
        "agent_ip": sec.get("agent_ip", ""),
        "port": int(sec.get("port", "7099")),
        "udp": int(sec.get("udp", "7100")),
        "token": sec.get("token", ""),
    }
    for k in ("agent_ip", "port", "udp"):
        v = getattr(args, k, None)
        if v not in (None, ""):
            conf[k] = v
    return conf


def cmd_init(args):
    cp = configparser.ConfigParser()
    cp.read(CONF, encoding="utf-8")
    if not cp.has_section("tecra"):
        cp.add_section("tecra")
    sec = cp["tecra"]
    sec["mac_ip"] = args.mac_ip
    if args.agent_ip is not None:
        sec["agent_ip"] = args.agent_ip
    sec.setdefault("agent_ip", "")
    sec["port"] = str(args.port or sec.get("port", "7099"))
    sec["udp"] = str(args.udp or sec.get("udp", "7100"))
    if args.new_token or not sec.get("token"):
        sec["token"] = secrets.token_hex(8)
    os.makedirs(WORK, exist_ok=True)
    with open(CONF, "w", encoding="utf-8") as f:
        f.write("; konfiguracja tools/tecra/tecractl.py (docs/05-testing-on-the-tecra.md)\n")
        cp.write(f)
    say("zapisano %s: Mac %s, Tecra %s, port %s, UDP %s" % (
        CONF, sec["mac_ip"], sec["agent_ip"] or "(dowolny adres)", sec["port"], sec["udp"]))
    say("token się zmienił: pobierz agenta od nowa (serve-agent)" if args.new_token else
        "agent musi mieć ten sam token: pobierz go przez serve-agent")
    return 0


# ---------- sesja z agentem ----------

class Session:
    def __init__(self, sock, addr, hello):
        self.s = sock
        self.addr = addr
        self.hello = hello
        self.f = sock.makefile("rb")

    def _send(self, fields, data=b""):
        line = " ".join(enc_tok(x) for x in fields) + " %d\n" % len(data)
        if len(line) > 1023 or len(fields) + 1 > 16:
            raise AgentError("polecenie za długie dla agenta: %s" % line[:80])
        self.s.sendall(line.encode("ascii") + data)

    def _recv_fields(self):
        line = self.f.readline(4096)
        if not line.endswith(b"\n"):
            raise AgentError("agent zerwał połączenie")
        toks = line.decode("ascii").rstrip("\n").split(" ")
        n = int(toks[-1])
        return [dec_tok(t) for t in toks[:-1]], n

    def _read(self, n, sink=None):
        chunks = []
        left = n
        while left:
            b = self.f.read(min(left, 65536))
            if not b:
                raise AgentError("agent zerwał połączenie w trakcie danych")
            left -= len(b)
            if sink:
                sink(b)
            else:
                chunks.append(b)
        return b"".join(chunks)

    def call(self, *fields, data=b"", timeout=60):
        self.s.settimeout(timeout)
        try:
            self._send(fields, data)
            f, n = self._recv_fields()
            payload = self._read(n)
        except socket.timeout:
            raise AgentError("brak odpowiedzi agenta przez %d s" % timeout)
        if f and f[0] == "ERR":
            raise AgentError("agent: " + " ".join(f[1:]))
        if not f or f[0] != "OK":
            raise AgentError("nieoczekiwana odpowiedź: %r" % f)
        return f[1:], payload

    def info(self):
        _, text = self.call("INFO", timeout=30)
        out = {}
        for ln in text.decode(ENC, "replace").splitlines():
            k, _, v = ln.partition("=")
            out[k] = v
        return out

    def close(self, bye=True):
        try:
            if bye:
                self.call("BYE", timeout=5)
        except (AgentError, OSError):
            pass
        for x in (self.f, self.s):
            try:
                x.close()
            except OSError:
                pass


def ping_once(host):
    """Jeden ping bez czekania na wynik (proces w tle)."""
    cmd = ["ping", "-c", "1", "-t" if sys.platform == "darwin" else "-W", "1", host]
    try:
        subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    except OSError:
        pass


def wait_agent(conf, timeout, quiet=False, t0=None):
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        srv.bind(("", conf["port"]))
    except OSError as e:
        raise AgentError("nie mogę otworzyć portu %d (%s): czy działa inne wywołanie?" % (conf["port"], e))
    srv.listen(2)
    srv.settimeout(1.0)
    deadline = time.time() + timeout
    next_note = (t0 + 60) if t0 else None
    nudge = time.time() + 2
    if not quiet:
        say("czekam na agenta na porcie %d (do %d s)..." % (conf["port"], timeout))
    try:
        while True:
            try:
                s, addr = srv.accept()
            except socket.timeout:
                now = time.time()
                if conf["agent_ip"] and now >= nudge:
                    # Tecra po starcie potrafi minutami nie znaleźć Maca w sieci (ARP przez
                    # Wi-Fi, docs/05), dopóki Mac sam się do niej nie odezwie. Ping co 2 s.
                    ping_once(conf["agent_ip"])
                    nudge = now + 2
                if now > deadline:
                    raise AgentError("agent nie połączył się w %d s" % timeout)
                if next_note and now >= next_note:
                    say("  +%3.0f s: czekam na agenta" % (now - t0))
                    next_note += 60
                continue
            if conf["agent_ip"] and addr[0] != conf["agent_ip"]:
                say("odrzucam połączenie z %s (oczekuję %s)" % (addr[0], conf["agent_ip"]))
                s.close()
                continue
            s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            s.settimeout(10)
            sess = Session(s, addr, None)
            try:
                f, n = sess._recv_fields()
                sess._read(n)
            except (AgentError, OSError, ValueError, socket.timeout):
                s.close()
                continue
            if len(f) < 8 or f[0] != "HELLO":
                say("odrzucam %s: zły powitalny wiersz %r" % (addr[0], f[:2]))
                s.close()
                continue
            hello = {"proto": f[1], "token": f[2], "version": f[3], "bootid": f[4],
                     "uptime_ms": int(f[5]), "crashed": f[6] == "1", "name": f[7], "ip": addr[0]}
            if conf["token"] and hello["token"] != conf["token"]:
                say("odrzucam %s: inny token (agent z innej konfiguracji?)" % addr[0])
                s.close()
                continue
            sess.hello = hello
            return sess
    finally:
        srv.close()


def describe_hello(h):
    return "agent %s na %s (%s), start %s, działa od %d s%s" % (
        h["version"], h["name"], h["ip"], h["bootid"], h["uptime_ms"] // 1000,
        ", PO ZAWIESZENIU (HAL ustawiony na orig)" if h["crashed"] else "")


def connect(conf, args):
    sess = wait_agent(conf, args.agent_timeout)
    say(describe_hello(sess.hello))
    return sess


# ---------- polecenia ----------

def sha(data):
    return hashlib.sha256(data).hexdigest()


def cmd_wait(conf, args):
    connect(conf, args).close()
    return 0


def cmd_ping(conf, args):
    sess = connect(conf, args)
    t = time.time()
    f, _ = sess.call("PING")
    say("PING: %.1f ms, uptime %s ms" % ((time.time() - t) * 1000, f[0]))
    sess.close()
    return 0


def cmd_info(conf, args):
    sess = connect(conf, args)
    for k, v in sess.info().items():
        say("  %s = %s" % (k, v))
    sess.close()
    return 0


def cmd_ls(conf, args):
    sess = connect(conf, args)
    _, text = sess.call("LIST", args.remote)
    for ln in text.decode(ENC, "replace").splitlines():
        name, short, size, attr = (ln.split("\t") + ["", "", "", ""])[:4]
        d = "<DIR>" if int(attr or "0", 16) & 0x10 else size
        say("  %10s  %-12s %s" % (d, short if short != "-" else "", name))
    sess.close()
    return 0


def cmd_put(conf, args):
    data = open(args.local, "rb").read()
    sess = connect(conf, args)
    sess.call("PUT", args.remote, data=data, timeout=120)
    say("PUT %s -> %s (%d B, sha256 %s)" % (args.local, args.remote, len(data), sha(data)[:16]))
    sess.close()
    return 0


def cmd_putdir(conf, args):
    """Cały katalog jednym połączeniem: brakujące podkatalogi zakłada, istniejące pliki nadpisuje."""
    if not os.path.isdir(args.local):
        raise AgentError("%s nie jest katalogiem" % args.local)
    todo = []
    for root, dirs, files in os.walk(args.local):
        dirs[:] = [] if args.top else sorted(dirs)
        rel = os.path.relpath(root, args.local)
        rdir = args.remote if rel == "." else args.remote + "\\" + rel.replace(os.sep, "\\")
        todo.append((rdir, [os.path.join(root, f) for f in sorted(files)]))
    sess = connect(conf, args)
    t, count, size = time.time(), 0, 0
    for rdir, files in todo:
        try:
            sess.call("MKDIR", rdir)
        except AgentError:
            sess.call("LIST", rdir)     # już jest; gdy nie, to jest prawdziwy błąd
        for f in files:
            with open(f, "rb") as h:
                data = h.read()
            sess.call("PUT", rdir + "\\" + os.path.basename(f), data=data, timeout=120)
            count += 1
            size += len(data)
    say("PUTDIR %s -> %s: plików %d, katalogów %d, %d B w %.1f s" % (
        args.local, args.remote, count, len(todo), size, time.time() - t))
    sess.close()
    return 0


def cmd_rm(conf, args):
    sess = connect(conf, args)
    for x in args.remote:
        sess.call("DEL", x)
    say("DEL: OK" if len(args.remote) == 1 else "DEL: OK, plików %d" % len(args.remote))
    sess.close()
    return 0


def cmd_get(conf, args):
    sess = connect(conf, args)
    _, data = sess.call("GET", args.remote, timeout=120)
    with open(args.local, "wb") as f:
        f.write(data)
    say("GET %s -> %s (%d B, sha256 %s)" % (args.remote, args.local, len(data), sha(data)[:16]))
    sess.close()
    return 0


def simple(cmd, *fields):
    def run(conf, args):
        sess = connect(conf, args)
        sess.call(cmd, *[getattr(args, x) for x in fields])
        say("%s: OK" % cmd)
        sess.close()
        return 0
    return run


STATS_BYTES = 16 * 4 + 64 * 32         # TRIDEV_STATS_BYTES


def parse_stats(data):
    hdr = struct.unpack_from("<16I", data, 0)
    slots = []
    for i in range(hdr[6]):
        cid, orig, calls, errors, busy, mx, lo, hi = struct.unpack_from("<8I", data, 64 + 32 * i)
        w16 = {0: "", 0x20000000: "tak", 0x40000000: "nie", 0x60000000: "oba"}[cid & 0x60000000]
        slots.append({"slot": i, "id": cid & 0xFFFF, "new": bool(cid & 0x80000000), "w16": w16,
                      "name": cb_name(cid & 0xFFFF), "orig": orig, "calls": calls,
                      "errors": errors, "busy": busy, "max": mx, "cycles": (hi << 32) | lo})
    return {"magic": hdr[0], "version": hdr[1], "head": hdr[3], "mode": hdr[4],
            "inits": hdr[5], "nslots": hdr[6], "events": hdr[7], "g": hdr[8], "mmio": hdr[9],
            "fb": hdr[10], "agp": hdr[11], "new_groups": hdr[12], "w16_held": hdr[14],
            "w16_free": hdr[15], "slots": slots}


NEW_GROUPS = [(0x01, "blt"), (0x02, "lock"), (0x04, "flip"), (0x08, "status"),
              (0x10, "queue"), (0x200, "z16"), (0x800, "opaque"), (0x1000, "guard"), (0x2000, "texup"), (0x4000, "kick"), (0x8000, "texblt"), (0x10000, "alphazero"), (0x20000, "texopaque"), (0x40000, "blendfix"), (0x80000, "edgefix"), (0x100000, "nopagelock"), (0x200000, "dropempty")]   # newhal.h


def print_stats(st, mhz, show_all=False):
    say("pośrednik: tryb %s, DriverInit x%d, opakowane funkcje %d, zdarzenia %s (zegar %d MHz)" % (
        HAL_MODES.get(st["mode"], st["mode"]), st["inits"], st["nslots"],
        "tak" if st["events"] else "nie", mhz))
    if st["g"]:
        say("  G %08x, MMIO %08x, framebuffer %08x, AGP %08x" % (st["g"], st["mmio"], st["fb"], st["agp"]))
    if st["w16_held"] or st["w16_free"]:
        say("  Win16Mutex przy wejściu do callbacku: trzymany %d razy, nie %d razy" % (
            st["w16_held"], st["w16_free"]))
    if st["mode"] == 3:
        say("  tryb new, grupy: %s; * = callback obsługuje nasz kod" % (
            " ".join(n for b, n in NEW_GROUPS if st["new_groups"] & b) or "żadna"))
    rows = [x for x in st["slots"] if x["calls"] or show_all]
    rows.sort(key=lambda x: -x["cycles"])
    if not rows:
        say("  (żadnych wywołań)")
        return
    say("  %-38s %9s %10s %9s %9s %7s %7s %5s" % ("callback", "wywołania", "razem ms", "śr. µs",
                                                   "maks. µs", "błędy", "zajęty", "W16"))
    for x in rows:
        us = x["cycles"] / mhz if mhz else 0
        say("  %-38s %9d %10.1f %9.1f %9.1f %7d %7d %5s" % (
            ("*" if x["new"] else "") + x["name"], x["calls"], us / 1000, us / x["calls"] if x["calls"] else 0,
            x["max"] / mhz if mhz else 0, x["errors"], x["busy"], x["w16"]))


def cmd_stats(conf, args):
    sess = connect(conf, args)
    mhz = int(sess.info().get("cpu_mhz", "0") or 0)
    _, data = sess.call("STATS", 1 if args.reset else 0)
    sess.close()
    if len(data) < STATS_BYTES:
        raise AgentError("STATS: za mało danych (%d B)" % len(data))
    if args.save:
        os.makedirs(RESULTS, exist_ok=True)
        path = os.path.join(RESULTS, "stats-%s.bin" % datetime.datetime.now().strftime("%Y%m%d-%H%M%S"))
        with open(path, "wb") as f:
            f.write(struct.pack("<I", mhz) + data)
        say("zapis: %s" % path)
    print_stats(parse_stats(data), mhz, args.all)
    if args.reset:
        say("liczniki wyzerowane")
    return 0


LOG_INIS = (("gl", "OpenGL", "TRIDGL.INI", "gl"), ("glide", "Glide", "GLIDE.INI", "glide"),
            ("hal", "HAL", "HAL.INI", "hal"))


def ini_log(text, section, value=None):
    """Wpis log= w sekcji pliku INI: bez value odczyt (None = brak wpisu), z value nowy tekst."""
    lines, cur, at, found = text.splitlines(), None, None, None
    for i, line in enumerate(lines):
        t = line.strip()
        if t.startswith("[") and t.endswith("]"):
            cur = t[1:-1].strip().lower()
            if cur == section and at is None:
                at = i + 1
        elif cur == section and found is None and t.split("=")[0].strip().lower() == "log" and "=" in t:
            found = i
    if value is None:
        return None if found is None else lines[found].split("=", 1)[1].strip()
    if found is not None:
        lines[found] = "log=%s" % value
    elif at is not None:
        lines.insert(at, "log=%s" % value)
    else:
        lines += ["[%s]" % section, "log=%s" % value]
    return "".join(x + "\r\n" for x in lines)


def cmd_log(conf, args):
    """Logi sterownika na dysku Tecry: na co dzień wyłączone (SSD), włączane na czas debugowania."""
    sess = connect(conf, args)
    listing = sess.call("LIST", TEST_DIR)[1].decode(ENC, "replace")
    names = [ln.split("\t")[0].upper() for ln in listing.splitlines()]
    for key, label, name, section in LOG_INIS:
        if args.only and key not in args.only:
            continue
        path = TEST_DIR + "\\" + name
        text = sess.call("GET", path, timeout=60)[1].decode(ENC) if name in names else ""
        if args.state:
            new = ini_log(text, section, 1 if args.state == "on" else 0)
            if new != text:
                sess.call("PUT", path, data=new.encode(ENC), timeout=60)
            text = new
        v = ini_log(text, section)
        print("%-7s %s" % (label, "log=%s" % v if v is not None else "brak wpisu log="))
    sess.close()
    if args.state:
        say("OpenGL i Glide: od następnego startu gry, HAL: od następnego startu Windows")
    return 0


def cmd_hal_new(conf, args):
    """Tryb new z przełącznikami grup podmian: cały C:\\TRIDTEST\\HAL.INI od nowa."""
    off = set(x for x in (args.off or "").split(",") if x)
    names = [n for _, n in NEW_GROUPS]
    bad = off - set(names)
    if bad:
        raise AgentError("nieznane grupy: %s (są: %s)" % (", ".join(sorted(bad)), ", ".join(names)))
    text = "[hal]\r\nmode=new\r\n" + ("capture=%d\r\n" % args.capture if args.capture else "") + "[new]\r\n" + "".join(
        "%s=%d\r\n" % (n, 0 if n in off else 1) for n in names)
    if args.e1:
        text += "e1=1\r\n"
    text += "".join(o + "\r\n" for o in args.opt)
    sess = connect(conf, args)
    sess.call("PUT", r"C:\TRIDTEST\HAL.INI", data=text.encode("ascii"), timeout=60)
    sess.close()
    say("HAL.INI: mode=new, wyłączone: %s (działa od następnego startu Windows)" % (
        ", ".join(sorted(off)) or "nic"))
    return 0


def cmd_hal_events(conf, args):
    sess = connect(conf, args)
    sess.call("HALEVENTS", 1 if args.state == "on" else 0)
    say("zdarzenia CALL: %s" % ("włączone" if args.state == "on" else "wyłączone"))
    sess.close()
    return 0


def cmd_stream(conf, args):
    sess = connect(conf, args)
    sess.call("STREAM", 1 if args.state == "on" else 0)
    say("strumień zdarzeń: %s" % args.state)
    sess.close()
    return 0


def cmd_run(conf, args):
    cmdline = " ".join(args.cmdline)
    sess = connect(conf, args)
    limit = int(args.timeout * 1000)
    f, _ = sess.call("RUN", limit, 1 if args.guard else 0, args.cwd or "", cmdline,
                     timeout=args.timeout + 30 if args.timeout else 24 * 3600)
    code, timed_out, ms = int(f[0]), f[1] == "1", int(f[2])
    say("RUN %s: kod %d (0x%x), %.1f s%s" % (cmdline, code, code, ms / 1000,
                                             ", PRZERWANY po limicie" if timed_out else ""))
    sess.close()
    return 124 if timed_out else (0 if code == 0 else 1)


class PingWatch(threading.Thread):
    """Co sekundę pinguje Tecrę i wypisuje zmiany stanu.

    Diagnostyka restartu: odróżnia „Tecra nie odpowiada w sieci” od „Tecra odpowiada,
    a agent się nie łączy”. Odpowiedź na ping wymaga, żeby Tecra znała adres sprzętowy
    Maca (ARP), tak samo jak połączenie agenta.
    """

    def __init__(self, host, t0):
        super().__init__(daemon=True)
        self.host, self.t0 = host, t0
        self.stop = threading.Event()
        self.up = None
        self.changes = []

    def _ping(self):
        if sys.platform == "darwin":
            cmd = ["ping", "-c", "1", "-t", "1", self.host]
        else:
            cmd = ["ping", "-c", "1", "-W", "1", self.host]
        try:
            return subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                  timeout=3).returncode == 0
        except (OSError, subprocess.TimeoutExpired):
            return None

    def run(self):
        while not self.stop.is_set():
            t = time.time()
            ok = self._ping()
            if ok is None:
                return
            if ok != self.up and not self.stop.is_set():
                self.up = ok
                self.changes.append((t - self.t0, ok))
                say("  +%3.0f s: ping %s" % (t - self.t0, "odpowiada" if ok else "nie odpowiada"))
            self.stop.wait(max(0.0, 1.0 - (time.time() - t)))


def do_reboot(conf, args, sess):
    sess.call("REBOOT", timeout=10)
    sess.close(bye=False)
    t = time.time()
    say("restart Tecry...")
    pw = PingWatch(conf["agent_ip"], t) if conf["agent_ip"] else None
    if pw:
        pw.start()
    try:
        time.sleep(3)
        new = wait_agent(conf, args.reboot_timeout, quiet=True, t0=t)
    finally:
        if pw:
            pw.stop.set()
    dt = time.time() - t
    up_s = new.hello["uptime_ms"] / 1000
    say("agent wrócił po %.0f s: %s" % (dt, describe_hello(new.hello)))
    say("  Windows ruszył ok. +%.0f s, agent połączył się %.0f s później" % (dt - up_s, up_s))
    return new


def cmd_reboot(conf, args):
    sess = connect(conf, args)
    if args.no_wait:
        sess.call("REBOOT", timeout=10)
        sess.close(bye=False)
        say("REBOOT wysłany")
        return 0
    do_reboot(conf, args, sess).close()
    return 0


def sysdir(sess):
    d = sess.info().get("sysdir", "")
    if not d:
        raise AgentError("agent nie podał katalogu systemowego")
    return d


def remote_exists(sess, path):
    try:
        _, text = sess.call("LIST", path)
    except AgentError:
        return False                       # FindFirstFile: brak pliku
    return bool(text.strip())


def remote_sha(sess, path):
    _, data = sess.call("GET", path, timeout=120)
    return sha(data), data


def cmd_setup_orig(conf, args):
    sess = connect(conf, args)
    sd = sysdir(sess)
    cur = sd + "\\TRID9910.DLL"
    h, data = remote_sha(sess, cur)
    say("zainstalowany %s: %d B, sha256 %s" % (cur, len(data), h))
    if b"tri9910o.dll" in data.lower():
        raise AgentError("zainstalowany TRID9910.DLL to już nasz pośrednik; oryginał powinien być "
                         "w %s\\ORIG albo jako TRI9910O.DLL" % TEST_DIR)
    if os.path.exists(ORIG_PKG):
        ref = sha(open(ORIG_PKG, "rb").read())
        if ref != h and not args.force:
            raise AgentError("różni się od trid9910.dll z pakietu (sha256 %s). Jeśli to inna wersja "
                             "sterownika Tridenta, powtórz z --force" % ref[:16])
        say("zgodny z plikiem z pakietu" if ref == h else "UWAGA: inny niż w pakiecie (--force)")
    os.makedirs(os.path.join(WORK, "tecra"), exist_ok=True)
    with open(os.path.join(WORK, "tecra", "orig-trid9910.dll"), "wb") as f:
        f.write(data)
    sess.call("MKDIR", TEST_DIR + "\\ORIG")
    for dst in (TEST_DIR + "\\ORIG\\TRID9910.DLL", sd + "\\TRI9910O.DLL"):
        sess.call("COPY", cur, dst, timeout=60)
        h2, _ = remote_sha(sess, dst)
        if h2 != h:
            raise AgentError("kopia %s ma inny skrót" % dst)
        say("kopia %s: OK" % dst)
    sess.call("HALMODE", "orig")
    say("gotowe: oryginał zabezpieczony, HAL.INI mode=orig")
    sess.close()
    return 0


def install_hal(conf, args, sess, data):
    sd = sysdir(sess)
    if not remote_exists(sess, sd + "\\TRI9910O.DLL"):
        raise AgentError("brak %s\\TRI9910O.DLL: najpierw setup-orig" % sd)
    new = sd + "\\TRID9910.NEW"
    sess.call("PUT", new, data=data, timeout=120)
    sess.call("REPLACE", sd + "\\TRID9910.DLL", new)
    say("wgrano %s (%d B, sha256 %s), podmiana przy następnym starcie" % (new, len(data), sha(data)[:16]))
    if args.no_reboot:
        return sess
    sess = do_reboot(conf, args, sess)
    h, _ = remote_sha(sess, sysdir(sess) + "\\TRID9910.DLL")
    if h != sha(data):
        raise AgentError("po restarcie TRID9910.DLL ma inny skrót (%s): podmiana się nie udała" % h[:16])
    say("TRID9910.DLL podmieniony")
    return sess


def cmd_update_agent(conf, args):
    data = open(args.exe, "rb").read()
    sess = connect(conf, args)
    old = sess.hello["version"]
    new = TEST_DIR + "\\TAGENT.NEW"
    sess.call("PUT", new, data=data, timeout=120)
    sess.call("REPLACE", TEST_DIR + "\\TAGENT.EXE", new)
    say("wgrano %s (%d B), podmiana przy starcie" % (new, len(data)))
    if args.no_reboot:
        sess.close()
        return 0
    sess = do_reboot(conf, args, sess)
    h, _ = remote_sha(sess, TEST_DIR + "\\TAGENT.EXE")
    sess.close()
    if h != sha(data):
        raise AgentError("TAGENT.EXE po restarcie ma inny skrót: podmiana się nie udała")
    say("agent podmieniony (wersja %s -> %s)" % (old, sess.hello["version"]))
    return 0


def cmd_deploy_hal(conf, args):
    data = open(args.dll, "rb").read()
    sess = connect(conf, args)
    install_hal(conf, args, sess, data).close()
    return 0


def cmd_restore_orig(conf, args):
    sess = connect(conf, args)
    _, data = sess.call("GET", TEST_DIR + "\\ORIG\\TRID9910.DLL", timeout=120)
    install_hal(conf, args, sess, data).close()
    return 0


# ---------- UDP: puls i zdarzenia ----------

def cmd_watch(conf, args):
    u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    u.bind(("", conf["udp"]))
    u.settimeout(1.0)
    os.makedirs(RESULTS, exist_ok=True)
    path = os.path.join(RESULTS, "udp-%s.bin" % datetime.datetime.now().strftime("%Y%m%d-%H%M%S"))
    out = open(path, "wb")
    say("nasłuch UDP na porcie %d, zapis do %s (Ctrl+C kończy)" % (conf["udp"], path))
    last_hb = None
    boot = None
    silent_reported = False
    events = 0
    t_end = time.time() + args.seconds if args.seconds else None
    try:
        while not t_end or time.time() < t_end:
            try:
                data, addr = u.recvfrom(65536)
            except socket.timeout:
                if last_hb and time.time() - last_hb > 3 and not silent_reported:
                    say("%s brak pulsu od %.0f s (zawieszenie albo restart?)" % (
                        time.strftime("%H:%M:%S"), time.time() - last_hb))
                    silent_reported = True
                continue
            if conf["agent_ip"] and addr[0] != conf["agent_ip"]:
                continue
            out.write(struct.pack("<dI", time.time(), len(data)) + data)
            out.flush()
            if len(data) < 16:
                continue
            magic, bootid = struct.unpack_from("<II", data)
            if bootid != boot:
                say("%s agent: start %08x" % (time.strftime("%H:%M:%S"), bootid))
                boot = bootid
            if magic == UDP_HB and len(data) >= 32:
                _, _, up, head, child, child_ms, stream, lost = struct.unpack_from("<8I", data)
                if silent_reported:
                    say("%s puls wrócił" % time.strftime("%H:%M:%S"))
                last_hb = time.time()
                silent_reported = False
                if args.verbose:
                    say("puls: uptime %d s, zdarzenia %d, program %s, zgubione %d" % (
                        up // 1000, head, "%d s" % (child_ms // 1000) if child else "-", lost))
            elif magic == UDP_EV:
                n, lost = struct.unpack_from("<II", data, 8)
                events += n
                if lost:
                    say("zgubione zdarzenia: %d" % lost)
                if args.verbose:
                    for i in range(n):
                        seq, typ, lo, hi, a, b, c, d = struct.unpack_from("<8I", data, 16 + 32 * i)
                        if typ == 6:
                            say("  #%d CALL %s wynik %d, %d cykli, c=%08x d=%08x" % (
                                seq - 1, cb_name(a & 0xFFFF), a >> 16, b, c, d))
                        else:
                            say("  #%d %s tsc=%d a=%08x b=%08x c=%08x d=%08x" % (
                                seq - 1, EV_TYPES.get(typ, typ), (hi << 32) | lo, a, b, c, d))
    except KeyboardInterrupt:
        pass
    out.close()
    say("koniec: %d zdarzeń, zapis %s" % (events, path))
    return 0


def read_udp_events(path):
    """Rekordy zdarzeń (seq, typ, tsc, a, b, c, d) z zapisu polecenia watch, po kolei."""
    d = open(path, "rb").read()
    i, out, lost = 0, [], 0
    while i + 12 <= len(d):
        _, n = struct.unpack_from("<dI", d, i)
        i += 12
        pkt = d[i:i + n]
        i += n
        if len(pkt) < 16 or struct.unpack_from("<I", pkt)[0] != UDP_EV:
            continue
        cnt, ls = struct.unpack_from("<II", pkt, 8)
        lost += ls
        for k in range(cnt):
            seq, typ, lo, hi, a, b, c, dd = struct.unpack_from("<8I", pkt, 16 + 32 * k)
            out.append((seq, typ, (hi << 32) | lo, a, b, c, dd))
    return out, lost


def cmd_calls(conf, args):
    """Podsumowanie zdarzeń CALL z zapisu watch, osobno dla każdego znacznika MARK."""
    evs, lost = read_udp_events(args.file)
    mhz = args.mhz
    say("%s: %d zdarzeń, zgubione %d, zegar %d MHz" % (args.file, len(evs), lost, mhz))
    segs = []                                   # [numer, tsc0, tsc1, {id: [n, cyk, maks, c, d]}]
    cur = None
    for seq, typ, tsc, a, b, c, d in evs:
        if typ == 1:
            if cur:
                cur[2] = tsc
            cur = [a, tsc, tsc, {}]
            segs.append(cur)
        elif typ == 6:
            if not cur:
                cur = [-1, tsc, tsc, {}]
                segs.append(cur)
            key = a & 0xFFFF
            if key == DP2_ID and c & 0x80000000:
                # wersja pośrednika z flagami: osobno wierzchołki z pamięci aplikacji i z bufora
                key |= (0x10000 if (c >> 23) & 1 else 0x20000)
                c &= 0x7FFFFF
            st = cur[3].setdefault(key, [0, 0, 0, 0, 0])
            st[0] += 1
            st[1] += b
            st[2] = max(st[2], b)
            st[3] += c
            st[4] += d
            cur[2] = tsc + b
    for num, t0, t1, st in segs:
        if not st and num == 0:
            continue
        say("znacznik %s, %.1f ms" % (num if num >= 0 else "-", (t1 - t0) / mhz / 1000.0))
        for cid, (n, cyc, mx, c, d) in sorted(st.items(), key=lambda kv: -kv[1][1]):
            extra = ""
            name = cb_name(cid & 0xFFFF)
            if cid & 0xFFFF == DP2_ID:
                extra = "  śr. %d B komend, %d wierzchołków" % (c // n, d // n)
                name += {0x10000: " [aplikacja]", 0x20000: " [bufor]"}.get(cid & 0x30000, "")
            # pole czasu w zdarzeniu ma 32 bity: 0xFFFFFFFF znaczy „co najmniej tyle”
            clip = "≥" if mx == 0xFFFFFFFF else " "
            say("  %-40s %6d  %9.1f ms%s śr. %8.1f µs  maks.%s%9.1f µs%s" % (
                name, n, cyc / mhz / 1000.0, clip if mx == 0xFFFFFFFF else " ", cyc / mhz / n,
                clip, mx / mhz, extra))
    return 0


def cmd_trace(conf, args):
    """Zdarzenia po kolei od znacznika testu: czasy względem znacznika, wywołania, rejestry."""
    evs, lost = read_udp_events(args.file)
    mhz = args.mhz
    t_mark = None
    shown = skipped = 0
    for seq, typ, tsc, a, b, c, d in evs:
        if typ == 1:
            if t_mark is not None:
                break
            if a == args.mark:
                t_mark = tsc
                say("znacznik %d (zgubione zdarzenia w pliku: %d)" % (a, lost))
            continue
        if t_mark is None:
            continue
        if skipped < args.skip:
            skipped += 1
            continue
        t = (tsc - t_mark) / mhz
        if typ == 6:
            name = cb_name(a & 0xFFFF)
            extra = "c=%08x d=%08x" % (c, d)
            if (a & 0xFFFF) == DP2_ID and c & 0x80000000:
                extra = "flagi %02x, %d B komend, %d wierzchołków" % ((c >> 23) & 0xFF, c & 0x7FFFFF, d)
            say("%10.1f µs  %-24s %9.1f µs  wynik %d  %s" % (t, name, b / mhz, a >> 16, extra))
        elif typ == 7:
            say("%10.1f µs  %-24s %s  2120=%08x 2370=%08x 2800=%08x" % (
                t, cb_name(a & 0xFFFF), "wejście" if (a >> 16) == 0 else "wyjście", b, c, d))
        elif typ == 8:
            say("%10.1f µs  BLT cel %dx%d źródło %dx%d%s%s%s, oryginał %d, prostokąty %d, caps %08x" % (
                t, b >> 16, b & 0xFFFF, c >> 16, c & 0xFFFF, " clip" if a & 1 else "",
                " skalowanie" if a & 2 else "", " D3D" if a & 4 else "", (a >> 8) & 0xFF, a >> 16, d))
        elif typ == 9:
            say("%10.1f µs  QSTAT %s%s 2120=%02x kolejka %d B 2800=%08x szacunek %d" % (
                t, {0: "po GetBltStatus", 1: "przed Blt clip", 2: "po skalowaniu"}.get(a & 0xFF, a & 0xFF),
                " (w toku)" if a & 0x100 else "", b & 0xFF, (b >> 16) * 16, c, d))
        elif typ == 10:
            say("%10.1f µs  OPAQUE DrawPrimitives2 %d, zmienione %d, bez zmian przez wejście %d, nieznane %d, trójkąty %d" % (
                t, a, b, c >> 16, c & 0xFFFF, d))
        elif typ == 11:
            say("%10.1f µs  GUARD DrawPrimitives2 %d, poza zakresem %d, przycięte trójkąty %d, niepoprawione %d" % (
                t, a, b, c, d))
        elif typ == 12:
            say("%10.1f µs  TEXUP kopie %d, nasze %d (po czekaniu %d, w trakcie rysowania %d), %d B, czekanie %d µs, "
                "kopiowanie %d µs; oddane: w użyciu %d, rodzaj %d, inne %d, koniec czasu %d" % (
                    t, a & 0xFF, a >> 8 & 0xFF, a >> 16 & 0xFF, a >> 24, b, c >> 16, c & 0xFFFF,
                    d & 0xFF, d >> 8 & 0xFF, d >> 16 & 0xFF, d >> 24))
        elif typ == 13:
            say("%10.1f µs  GATE opaque %s, przerwy %d, klatek %d (układ zajęty na końcu %d), wywołań %d, pikseli bez mieszania %d" % (
                t, "śpi" if a & 1 else "sprawdza", b, a >> 8 & 0xFF, a >> 16, c, d))
        elif typ == 16:
            say("%10.1f µs  ALPHAZERO DrawPrimitives2 %d, z testem alfa %d, poleceń %d, wstawek %d" % (t, a, b, c, d))
        elif typ == 17:
            say("%10.1f µs  TEXOPAQUE poleceń bez mieszania %d; wgrane tekstury: nieprzezroczyste %d, inne %d, niesprawdzone %d, przeczytane %d MB" % (
                t, a, b, c, d >> 16, d & 0xFFFF))
        elif typ == 18:
            say("%10.1f µs  PRESENT zamknięte listy %d -> %d%s, %.1f µs" % (t, a, b, ", poprzednia pokazana w trakcie klatki" if c else "", d / mhz))
        elif typ == 14:
            say("%10.1f µs  KICK lista %s, %.1f µs, startów %d, układ zajęty %d razy" % (
                t, "zamknięta wcześniej" if a == 1 else "%d B" % a, b / mhz, c, d))
        else:
            say("%10.1f µs  %s a=%08x b=%08x c=%08x d=%08x" % (t, EV_TYPES.get(typ, typ), a, b, c, d))
        shown += 1
        if shown >= args.limit:
            break
    if t_mark is None:
        say("nie ma znacznika %d" % args.mark)
        return 1
    return 0


# ---------- pierwsze wgranie agenta przez HTTP ----------

def patched_agent(conf, exe):
    data = bytearray(open(exe, "rb").read())
    i = data.find(CFG_MARK)
    if i < 0:
        raise AgentError("w %s nie ma bloku konfiguracji" % exe)
    if not conf["mac_ip"]:
        raise AgentError("brak mac_ip: najpierw tecractl.py init --mac-ip ...")
    cfg = ("host=%s;port=%d;udp=%d;token=%s" % (conf["mac_ip"], conf["port"], conf["udp"], conf["token"])).encode()
    start = i + len(CFG_MARK)
    room = CFG_SIZE - len(CFG_MARK)
    if len(cfg) >= room:
        raise AgentError("konfiguracja za długa")
    data[start:start + room] = cfg + b"\0" * (room - len(cfg))
    return bytes(data)


def cmd_serve_agent(conf, args):
    body = patched_agent(conf, args.exe)
    page = ("<html><head><meta charset=\"windows-1250\"><title>Agent Tecry</title></head><body>"
            "<h2>Agent stanowiska testowego</h2><p><a href=\"/TAGENT.EXE\">TAGENT.EXE</a> "
            "(%d B, Mac %s:%d)</p><p>Zapisz plik na dysku i uruchom go dwukrotnym kliknięciem. "
            "Agent skopiuje się do C:\\TRIDTEST i doda do autostartu.</p></body></html>"
            % (len(body), conf["mac_ip"], conf["port"])).encode(ENC)
    allowed = conf["agent_ip"]

    class H(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            if allowed and self.client_address[0] != allowed:
                self.send_error(403)
                return
            if self.path in ("/", "/index.html"):
                self._send(page, "text/html; charset=windows-1250")
            elif self.path.upper() == "/TAGENT.EXE":
                self._send(body, "application/octet-stream")
                say("wysłano agenta do %s" % self.client_address[0])
            else:
                self.send_error(404)

        def _send(self, b, ctype):
            self.send_response(200)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(b)))
            self.end_headers()
            self.wfile.write(b)

        def log_message(self, fmt, *a):
            pass

    class Srv(socketserver.TCPServer):
        allow_reuse_address = True       # HTTPServer pyta DNS o własną nazwę, co na macOS potrafi wisieć

    srv = Srv(("", args.http_port), H)
    say("na Tecrze w Internet Explorerze: http://%s:%d/ (Ctrl+C kończy)" % (conf["mac_ip"], args.http_port))
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    return 0


# ---------- wiersz poleceń ----------

def main(argv):
    p = argparse.ArgumentParser(prog="tecractl.py", description="Sterowanie agentem na Tecrze.")
    p.add_argument("--agent-ip", help="przyjmuj połączenia tylko z tego adresu (domyślnie z konfiguracji)")
    p.add_argument("--port", type=int, help="port TCP agenta (domyślnie 7099)")
    p.add_argument("--udp", type=int, help="port UDP pulsu i zdarzeń (domyślnie 7100)")
    p.add_argument("--agent-timeout", type=int, default=30, help="ile sekund czekać na agenta")
    p.add_argument("--reboot-timeout", type=int, default=300, help="ile sekund czekać na agenta po restarcie")
    sub = p.add_subparsers(dest="cmd", required=True)

    s = sub.add_parser("init", help="zapisz work/tecra.ini")
    s.add_argument("--mac-ip", required=True, help="adres Maca w sieci lokalnej (wpisywany do agenta)")
    s.add_argument("--agent-ip", help="adres Tecry (puste: dowolny)")
    s.add_argument("--port", type=int)
    s.add_argument("--udp", type=int)
    s.add_argument("--new-token", action="store_true", help="wylosuj nowy token")

    s = sub.add_parser("serve-agent", help="udostępnij agenta przez HTTP do pierwszej instalacji")
    s.add_argument("--exe", default=AGENT_EXE)
    s.add_argument("--http-port", type=int, default=8000)

    sub.add_parser("wait", help="poczekaj na agenta i pokaż powitanie")
    sub.add_parser("ping")
    sub.add_parser("info", help="informacje o systemie, m.in. kto ma załadowany HAL")
    s = sub.add_parser("ls", help="lista plików na Tecrze")
    s.add_argument("remote")
    s = sub.add_parser("put", help="wyślij plik")
    s.add_argument("local")
    s.add_argument("remote")
    s = sub.add_parser("putdir", help="wyślij cały katalog jednym połączeniem")
    s.add_argument("--top", action="store_true", help="bez podkatalogów")
    s.add_argument("local")
    s.add_argument("remote")
    s = sub.add_parser("get", help="pobierz plik")
    s.add_argument("remote")
    s.add_argument("local")
    s = sub.add_parser("rm", help="usuń pliki (jednym połączeniem)")
    s.add_argument("remote", nargs="+")
    s = sub.add_parser("mkdir")
    s.add_argument("remote")
    s = sub.add_parser("cp", help="kopia na Tecrze")
    s.add_argument("src")
    s.add_argument("dst")
    s = sub.add_parser("replace", help="podmiana pliku przy następnym starcie (WININIT.INI)")
    s.add_argument("dst")
    s.add_argument("src")
    s = sub.add_parser("run", help="uruchom program na Tecrze i poczekaj")
    s.add_argument("--timeout", type=float, default=120, help="limit w sekundach (0: bez limitu)")
    s.add_argument("--guard", action="store_true", help="znacznik RUNNING na czas programu")
    s.add_argument("--cwd")
    s.add_argument("cmdline", nargs=argparse.REMAINDER)
    s = sub.add_parser("hal-new", help="tryb new z przełącznikami grup (cały HAL.INI od nowa)")
    s.add_argument("--off", help="grupy do wyłączenia, po przecinku: blt,lock,flip,status,queue")
    s.add_argument("--capture", type=int, default=0, metavar="KB",
                   help="zapis list komend oryginału, KB na znacznik testu (tridcap.h, CAPDUMP.EXE)")
    s.add_argument("--e1", action="store_true",
                   help="eksperyment E1: kontekst D3D w oknie bez opróżniania (docs/06)")
    s.add_argument("--opt", action="append", default=[], metavar="K=V",
                   help="dowolny wpis [new], np. z16=1 albo maxq=1 (docs/29)")
    s = sub.add_parser("log", help="logi sterownika na dysku Tecry: on, off albo stan")
    s.add_argument("state", nargs="?", choices=["on", "off"])
    s.add_argument("--only", action="append", choices=[x[0] for x in LOG_INIS])
    s = sub.add_parser("hal-mode", help="tryb HAL-a w C:\\TRIDTEST\\HAL.INI")
    s.add_argument("mode", choices=["orig", "measure", "new"])
    s = sub.add_parser("mark", help="ustaw (1) albo usuń (0) znacznik RUNNING")
    s.add_argument("state", choices=["0", "1"])
    s = sub.add_parser("stats", help="liczniki callbacków pośrednika w trybie measure")
    s.add_argument("--reset", action="store_true", help="po odczycie wyzeruj liczniki")
    s.add_argument("--all", action="store_true", help="także funkcje bez wywołań")
    s.add_argument("--save", action="store_true", help="zapisz surowe dane w work/results/")
    s = sub.add_parser("hal-events", help="zdarzenie CALL przy każdym wywołaniu callbacku")
    s.add_argument("state", choices=["on", "off"])
    s = sub.add_parser("stream", help="włącz albo wyłącz wysyłanie zdarzeń")
    s.add_argument("state", choices=["on", "off"])
    s = sub.add_parser("reboot")
    s.add_argument("--no-wait", action="store_true")
    s = sub.add_parser("setup-orig", help="raz: zabezpiecz oryginalny HAL (TRI9910O.DLL i kopia)")
    s.add_argument("--force", action="store_true", help="także gdy różni się od pliku z pakietu")
    s = sub.add_parser("deploy-hal", help="wgraj nowy trid9910.dll i zrestartuj")
    s.add_argument("dll")
    s.add_argument("--no-reboot", action="store_true")
    s = sub.add_parser("update-agent", help="podmień agenta na Tecrze i zrestartuj")
    s.add_argument("--exe", default=AGENT_EXE)
    s.add_argument("--no-reboot", action="store_true")
    s = sub.add_parser("restore-orig", help="przywróć oryginalny TRID9910.DLL i zrestartuj")
    s.add_argument("--no-reboot", action="store_true")
    s = sub.add_parser("calls", help="zdarzenia CALL z zapisu watch, po znacznikach testów")
    s.add_argument("file", help="work/results/udp-*.bin")
    s.add_argument("--mhz", type=int, default=847, help="zegar procesora (domyślnie 847, Tecra)")
    s = sub.add_parser("trace", help="zdarzenia po kolei od znacznika testu w zapisie watch")
    s.add_argument("file", help="work/results/udp-*.bin")
    s.add_argument("--mark", type=int, required=True, help="numer testu (znacznik MARK)")
    s.add_argument("--skip", type=int, default=0, help="pomiń tyle pierwszych zdarzeń")
    s.add_argument("--limit", type=int, default=60, help="pokaż najwyżej tyle zdarzeń")
    s.add_argument("--mhz", type=int, default=847)
    s = sub.add_parser("watch", help="nasłuch pulsu i zdarzeń po UDP")
    s.add_argument("--seconds", type=int, default=0)
    s.add_argument("-v", "--verbose", action="store_true")

    args = p.parse_args(argv)
    if args.cmd == "init":
        return cmd_init(args)
    conf = load_conf(args)
    if args.cmd == "run" and args.cmdline[:1] == ["--"]:
        args.cmdline = args.cmdline[1:]
    if args.cmd == "run" and not args.cmdline:
        p.error("run: brak wiersza polecenia")
    handlers = {
        "serve-agent": cmd_serve_agent, "wait": cmd_wait, "ping": cmd_ping, "info": cmd_info,
        "ls": cmd_ls, "put": cmd_put, "putdir": cmd_putdir, "get": cmd_get,
        "rm": cmd_rm, "mkdir": simple("MKDIR", "remote"),
        "cp": simple("COPY", "src", "dst"), "replace": simple("REPLACE", "dst", "src"),
        "run": cmd_run, "stats": cmd_stats, "hal-events": cmd_hal_events, "hal-mode": simple("HALMODE", "mode"), "hal-new": cmd_hal_new, "log": cmd_log, "mark": simple("MARK", "state"),
        "stream": cmd_stream, "reboot": cmd_reboot, "setup-orig": cmd_setup_orig,
        "deploy-hal": cmd_deploy_hal, "update-agent": cmd_update_agent, "restore-orig": cmd_restore_orig, "watch": cmd_watch,
        "calls": cmd_calls, "trace": cmd_trace,
    }
    try:
        return handlers[args.cmd](conf, args)
    except AgentError as e:
        say("BŁĄD: %s" % e)
        return 1
    except KeyboardInterrupt:
        say("przerwane")
        return 130


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
