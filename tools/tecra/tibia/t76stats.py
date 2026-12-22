#!/usr/bin/env python3
"""Liczniki HAL-a z kroku fps programu T76GO.EXE: różnica dwóch migawek.

python3 -I tools/tecra/tibia/t76stats.py PLIK.T76 [--all]

Plik: "T76S", wersja, częstotliwość QPC, sekundy, potem dwa razy {QPC (8 B), TSC (8 B),
licznik klatek klienta (4 B), migawka TRIDEV_STATS_BYTES}. Częstotliwość procesora liczymy
z TSC i QPC tej samej próbki. Wypisuje tabelę jak `tecractl.py stats` (callbacki według
łącznego czasu) oraz wywołania na sekundę.
"""
import argparse
import os
import runpy
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
T = runpy.run_path(os.path.join(HERE, "..", "tecractl.py"), run_name="tecractl")
STATS_BYTES = T["STATS_BYTES"]


def load(path):
    d = open(path, "rb").read()
    magic, ver, qpf, secs = struct.unpack_from("<4I", d, 0)
    if magic != 0x53363754 or ver != 1:
        sys.exit("%s: to nie jest plik T76S" % path)
    snaps, off = [], 16
    for _ in range(2):
        q, t, frames = struct.unpack_from("<QQI", d, off)
        off += 20
        snaps.append((q, t, frames, d[off:off + STATS_BYTES]))
        off += STATS_BYTES
    return qpf, secs, snaps


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("file")
    ap.add_argument("--all", action="store_true")
    a = ap.parse_args()
    qpf, secs, ((q0, t0, f0, s0), (q1, t1, f1, s1)) = load(a.file)
    dt = (q1 - q0) / qpf
    mhz = int(round((t1 - t0) / dt / 1e6)) if dt > 0 else 0
    st0, st1 = T["parse_stats"](s0), T["parse_stats"](s1)
    before = {x["slot"]: x for x in st0["slots"]}
    for x in st1["slots"]:
        b = before.get(x["slot"])
        if b and b["id"] == x["id"]:
            for k in ("calls", "errors", "busy", "cycles"):
                x[k] -= b[k]
    print("czas %.3f s, procesor %d MHz" % (dt, mhz))
    T["print_stats"](st1, mhz, a.all)
    rows = sorted((x for x in st1["slots"] if x["calls"]), key=lambda x: -x["cycles"])
    if rows and dt > 0:
        busy = sum(x["cycles"] for x in rows) / mhz / 1e6 / dt if mhz else 0
        print("  na sekundę: " + ", ".join("%s %.0f" % (x["name"], x["calls"] / dt) for x in rows[:8]))
        print("  czas w callbackach HAL-a: %.1f%% czasu pomiaru" % (busy * 100))


if __name__ == "__main__":
    main()
