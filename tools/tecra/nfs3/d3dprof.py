#!/usr/bin/env python3
"""d3dprof.py: gdzie idzie czas klatki w działającej grze D3D (docs-pl/33). Gra działa dalej, nic w niej nie zmienia.

  python3 -I tools/tecra/nfs3/d3dprof.py NAZWA [sekundy=8]
  python3 -I tools/tecra/nfs3/d3dprof.py -f work/results/nfs3/NAZWA.udp     tylko analiza zapisu

W jednym połączeniu z agentem: zeruje liczniki HAL-a, włącza zdarzenia CALL, uruchamia GPUBUSY.EXE (próbki stanu
układu co 1 ms, tylko odczyt), zbiera zdarzenia po UDP, wyłącza zdarzenia i pobiera liczniki. Klatka = od Flipa do
Flipa, który się udał. Czas klatki dzieli na callbacki HAL-a i resztę (gra, runtime D3D, dźwięk, Windows).
"""
import argparse
import os
import socket
import struct
import sys
import threading
import time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import tecractl as T

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
OUT = os.path.join(ROOT, "work", "results", "nfs3")
MHZ = 847
FLIP, BLT, DP2 = 2 << 8 | 3, 2 << 8 | 7, 7 << 8 | 5


class Listen(threading.Thread):
    def __init__(self, conf, path):
        super().__init__(daemon=True)
        self.ip, self.path, self.stop = conf["agent_ip"], path, False
        self.u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.u.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4 << 20)
        self.u.bind(("", conf["udp"]))
        self.u.settimeout(0.3)

    def run(self):
        with open(self.path, "wb") as f:
            while not self.stop:
                try:
                    d, a = self.u.recvfrom(65536)
                except socket.timeout:
                    continue
                if a[0] == self.ip:
                    f.write(struct.pack("<dI", time.time(), len(d)) + d)


def pct(v, p):
    v = sorted(v)
    return v[min(len(v) - 1, int(len(v) * p))]


def empties(ev):
    """Opcja dropempty ze zdarzeń po każdym Flipie: skrócone wywołania, sprawdzone i puste trójkąty (narastająco), drzemki << 1 | śpi."""
    calls, seen, tris = (y - x for x, y in zip(ev[0][:3], ev[-1][:3]))
    awake = sum(1 for x, y in zip(ev, ev[1:]) if y[1] != x[1])
    return "śpi przez %.0f%% klatek, drzemek %d; w klatce, gdy nie śpi: trójkątów %.0f, pustych %.0f (%.0f%%)" % (
        100 - 100 * awake / (len(ev) - 1), (ev[-1][3] >> 1) - (ev[0][3] >> 1), seen / max(1, awake), tris / max(1, awake), 100 * tris / max(1, seen))


def longs(ms, detail, first):
    """Ścinki: klatki ponad 1,7 raza dłuższe od mediany sąsiednich 41 i co w nich trwało najdłużej."""
    out = []
    for i, m in enumerate(ms):
        near = pct(ms[max(0, i - 20):i + 21], .5)
        if m > 1.7 * near and m > near + 15:
            out.append((i, m, near))
    span = (detail[-1][1] - first) / MHZ / 1e6
    print("ścinki: %d w %.0f s, razem %.0f ms ponad zwykły czas" % (len(out), span, sum(m - n for _, m, n in out)))
    for i, m, near in out[:40]:
        t0, end, calls = detail[i]
        best, prev, pid = (0, ""), t0, "Flip"
        for a, b, cid in calls:
            best = max(best, (a - prev, "poza HAL-em, po %s przed %s" % (pid, T.cb_name(cid))), (b - a, "w " + T.cb_name(cid)))
            prev, pid = b, T.cb_name(cid)
        n = {}
        for _, _, cid in calls:
            n[cid] = n.get(cid, 0) + 1
        flip = sum(b - a for a, b, c in calls if c == FLIP) / MHZ / 1000
        other = ", ".join("%s %d" % (T.cb_name(c), k) for c, k in n.items() if c not in (FLIP, DP2))
        print("  %6.1f s  klatka %5.0f ms (zwykle %3.0f), Flip %4.0f ms; najdłużej %4.0f ms %s%s" % (
            (t0 - first) / MHZ / 1e6, m, near, flip, best[0] / MHZ / 1000, best[1], "; " + other if other else ""))


def analyse(path):
    ev, lost = T.read_udp_events(path)
    print("zdarzeń %d, zgubione %d" % (len(ev), lost))
    frames, cur, t0, last = [], {}, None, None
    calls, first = [], None                     # wywołania bieżącej klatki: (początek, koniec, id)
    detail, opaque, texup, gate, kick, texblt, why, zero, full, copies, fixed, edges, thin = [], [], [], [], [], [], [], [], [], [], [], [], []
    flips = any(e[1] == 6 and e[3] & 0xFFFF == FLIP and e[6] == 0 for e in ev)
    shown = False                               # gra bez Flipa (Half-Life): klatkę kończy Blt na ekran
    for seq, typ, tsc, a, b, c, d in ev:
        if last is not None and seq != last + 1:
            t0, cur = None, {}                  # dziura w zapisie: ta klatka się nie liczy
        last = seq
        if typ == 8:
            shown = bool(d & 0x200)             # DDSCAPS_PRIMARYSURFACE
        if typ == 10:
            opaque.append((a, b, c >> 16, c & 0xFFFF, d))
        if typ == 13:
            gate.append((a & 1, b, a >> 8 & 0xFF, a >> 16))
        if typ == 16:
            zero.append((a, b, c, d))
        if typ == 18:                           # maxq przy klatkach pokazywanych przez Blt
            copies.append((a, b, c, d / MHZ))
        if typ == 19:
            fixed.append((a, b, c, d))
        elif typ == 20:
            edges.append((a, b, c, d))
        elif typ == 21:
            thin.append((a, b, c, d))
        if typ == 17:
            full.append((a, b, c, d >> 16, d & 0xFFFF))
        if typ == 14:
            kick.append((a, b / MHZ))
        if typ == 15:                           # opcja texblt: zdarzenie po każdym wgraniu przez Blt
            why.append(a >> 5 & 7)
            if why[-1] in (0, 6):               # wcześniej oddane nie mają czasów
                texblt.append((a, b, c >> 16, c & 0xFFFF))
        if typ == 12:                           # opcja texup: zdarzenie po każdym wywołaniu z TEXBLT
            texup.append([a >> s & 0xFF for s in (0, 8, 16, 24)] + [b, c >> 16, c & 0xFFFF]
                         + [d >> s & 0xFF for s in (0, 8, 16, 24)])
        if typ != 6:
            continue
        first = first or tsc
        calls.append((tsc, tsc + b, a & 0xFFFF))
        cid = a & 0xFFFF
        n = cur.setdefault(cid, [0, 0, 0, 0])
        n[0] += 1
        n[1] += b
        if cid == DP2:
            n[2] += c & 0x7FFFFF
            n[3] += d
        if cid == FLIP and d == 0 or not flips and cid == BLT and shown:
            shown = False
            end = tsc + b
            if t0 is not None:
                frames.append((end - t0, cur))
                detail.append((t0, end, calls))
            t0, cur, calls = end, {}, []
    if not frames:
        print("brak pełnych klatek")
        return
    ms = [f[0] / MHZ / 1000 for f in frames]
    tot = sum(ms)
    print("klatek %d, średnio %.1f ms (%.1f fps), mediana %.1f, 95%% %.1f, najdłuższa %.1f ms" % (
        len(ms), tot / len(ms), 1000 * len(ms) / tot, pct(ms, .5), pct(ms, .95), max(ms)))
    longs(ms, detail, first)
    s = {}
    for _, f in frames:
        for cid, n in f.items():
            x = s.setdefault(cid, [0, 0, 0, 0])
            for i in range(4):
                x[i] += n[i]
    hal = 0
    print("  %-30s %9s %9s %7s" % ("na klatkę", "wywołań", "ms", "%"))
    for cid, n in sorted(s.items(), key=lambda kv: -kv[1][1]):
        m = n[1] / MHZ / 1000
        hal += m
        ex = "  %d B komend, %d wierzchołków" % (n[2] // len(ms), n[3] // len(ms)) if cid == DP2 else ""
        print("  %-30s %9.1f %9.2f %6.1f%%%s" % (T.cb_name(cid), n[0] / len(ms), m / len(ms), 100 * m / tot, ex))
    print("  %-30s %9s %9.2f %6.1f%%" % ("poza HAL-em (gra, runtime)", "", (tot - hal) / len(ms), 100 * (tot - hal) / tot))
    if len(opaque) > 1:                         # opcja opaque: liczniki narastające, zdarzenie po każdym Flipie
        n = [(y - x) / (len(opaque) - 1) for x, y in zip(opaque[0], opaque[-1])]
        print("  opaque na klatkę: DrawPrimitives2 %.1f, zmienione %.1f, bez zmian przez wejście %.1f, nieznane %.1f, "
              "trójkąty bez mieszania %.1f" % tuple(n))
    if len(gate) > 1:
        busy = [x[3] for x in gate if not x[0] and x[2] == 7]       # przed ostatnią klatką okna
        print("  opaque, alphazero i texopaque śpią przez %.0f%% Flipów, przerwy %d%s" % (
            100 * sum(x[0] for x in gate) / len(gate), gate[-1][1] - gate[0][1],
            ", układ jeszcze zajęty na końcu %.1f z 7 klatek" % (sum(busy) / len(busy)) if busy else ""))
    if len(zero) > 1:                           # opcja alphazero: liczniki jak w opaque
        n = [(y - x) / (len(zero) - 1) for x, y in zip(zero[0], zero[-1])]
        print("  alphazero na klatkę: DrawPrimitives2 %.1f, z testem alfa %.1f, poleceń rysowania %.1f, wstawek %.1f" % tuple(n))
    if len(fixed) > 1:                          # opcja blendfix
        n = [(y - x) / (len(fixed) - 1) for x, y in zip(fixed[0], fixed[-1])]
        print("  blendfix na klatkę: DrawPrimitives2 %.1f, poprawione %.1f, poleceń rysowania %.1f, nieudane %.1f" % tuple(n))
    if len(edges) > 1:                          # opcja edgefix
        n = [(y - x) / (len(edges) - 1) for x, y in zip(edges[0], edges[-1])]
        print("  edgefix na klatkę: DrawPrimitives2 %.1f, poprawione %.1f, wierzchołków %.1f, nieudane %.1f" % tuple(n))
    if len(thin) > 1:                           # opcja dropempty; liczniki rosną tylko, gdy nie śpi
        print("  dropempty: " + empties(thin))
    if len(full) > 1:                           # opcja texopaque
        print("  texopaque na klatkę: poleceń rysowania bez mieszania %.1f; tekstury od startu Windows: nieprzezroczyste %d, "
              "inne %d, niesprawdzone %d, przeczytane %d MB" % (((full[-1][0] - full[0][0]) / (len(full) - 1),) + full[-1][1:]))
    if copies:
        us = sorted(x[3] for x in copies)
        print("  maxq po Blt na ekran %d razy: zamkniętych list średnio %.1f -> %.1f, pokazane w trakcie następnej %.0f%%, czekanie średnio %.2f ms (95%% %.2f)" % (
            len(copies), sum(x[0] for x in copies) / len(copies), sum(x[1] for x in copies) / len(copies),
            100 * sum(x[2] != 0 for x in copies) / len(copies), sum(us) / len(us) / 1000, pct(us, .95) / 1000))
    if kick:                                    # opcja kick: starty układu w trakcie klatki
        us = sorted(x[1] for x in kick)
        print("  kick na klatkę: starty %.1f (w tym list zamkniętych wcześniej %.1f), mediana %d B, start %.1f µs (95%% %.1f)" % (
            len(kick) / len(ms), sum(x[0] == 1 for x in kick) / len(ms), pct(sorted(x[0] for x in kick), .5), pct(us, .5), pct(us, .95)))
    if any(why):
        print("  texblt: oddane oryginałowi: " + ", ".join("%s %d" % (n, why.count(k)) for k, n in enumerate(
              ("", "rodzaj Blt", "format", "stan", "listy", "wpis tekstury", "pamięć w użyciu")) if k and why.count(k)))
    if texblt:
        print("  texblt: wgrań przez Blt %d, nasze %d (przeniesione %d, po czekaniu %d, inna odesłana %d), %.0f KB, w puli do %d tekstur, "
              "czekanie %.1f ms (najdłużej %.1f), kopiowanie %.1f ms (najdłużej %.1f)" % (
                  (len(texblt),) + tuple(sum(x[0] >> s & 1 for x in texblt) for s in range(4))
                  + (sum(x[1] for x in texblt) / 1024, max(x[0] >> 16 for x in texblt), sum(x[2] for x in texblt) / 1000,
                     max(x[2] for x in texblt) / 1000, sum(x[3] for x in texblt) / 1000, max(x[3] for x in texblt) / 1000)))
    if texup:
        n = [sum(x) for x in zip(*texup)]
        print("  texup: %d wywołań z TEXBLT, kopii %d, nasze %d (po czekaniu %d, w trakcie rysowania %d), %.0f KB, "
              "czekanie %.1f ms (najdłużej %.1f), kopiowanie %.1f ms (najdłużej %.1f)" % (
                  (len(texup),) + tuple(n[:4]) + (n[4] / 1024, n[5] / 1000, max(x[5] for x in texup) / 1000,
                                                  n[6] / 1000, max(x[6] for x in texup) / 1000)))
        print("    oddane oryginałowi: cel w użyciu %d, rodzaj tekstury %d, za dużo albo paleta %d, koniec czasu %d" % tuple(n[7:]))


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("-f", "--file")
    a.add_argument("name", nargs="?")
    a.add_argument("secs", nargs="?", type=int, default=8)
    a = a.parse_args()
    if a.file:
        return analyse(a.file)
    os.makedirs(OUT, exist_ok=True)
    base = os.path.join(OUT, a.name)
    conf = T.load_conf(argparse.Namespace(agent_timeout=30, port=None, conf=None))
    s = T.wait_agent(conf, 30, quiet=True)
    li = Listen(conf, base + ".udp")
    li.start()
    try:
        s.call("STATS", 1)
        s.call("HALEVENTS", 1)
        try:
            s.call("RUN", (a.secs + 10) * 1000, 0, "C:\\TRIDTEST",
                   "C:\\TRIDTEST\\GPUBUSY.EXE C:\\TRIDTEST\\GPUBUSY.TXT %d" % a.secs, timeout=a.secs + 40)
        finally:
            s.call("HALEVENTS", 0)
        _, st = s.call("STATS", 0)
        _, gb = s.call("GET", "C:\\TRIDTEST\\GPUBUSY.TXT", timeout=30)
    finally:
        time.sleep(0.5)
        li.stop = True
        li.join()
        s.close()
    open(base + ".stats", "wb").write(st)
    open(base + ".gpu.txt", "wb").write(gb)
    print(gb.decode("utf-8", "replace"))
    T.print_stats(T.parse_stats(st), MHZ)
    analyse(base + ".udp")


if __name__ == "__main__":
    main()
