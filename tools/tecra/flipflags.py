#!/usr/bin/env python3
"""Flagi wywołań Flip w zapisie polecenia watch (zdarzenia CALL trybu measure albo new).

python3 -I tools/tecra/flipflags.py work/results/udp-....bin
Wypisuje liczbę Flipów z każdym zestawem dwFlags (DDFLIP_*) i wyniki (ddRVal)."""
import collections
import os
import runpy
import sys

ctl = runpy.run_path(os.path.join(os.path.dirname(os.path.abspath(__file__)), "tecractl.py"),
                     run_name="tecractl_lib")
FLIP_ID = (2 << 8) | 3          # TRIDEV_ID(TRIDEV_TAB_SURF, Flip: trzecie pole po dwSize, dwFlags)
NAMES = {0x1: "WAIT", 0x2: "EVEN", 0x4: "ODD", 0x8: "NOVSYNC", 0x10: "STEREO", 0x20: "DONOTWAIT"}


def names(f):
    out = [n for b, n in sorted(NAMES.items()) if f & b]
    if f >> 24 & 0xF:
        out.append("INTERVAL%d" % (f >> 24 & 0xF))
    rest = f & ~sum(NAMES) & ~0x0F000000
    if rest:
        out.append("0x%x" % rest)
    return "|".join(out) or "0"


evs, lost = ctl["read_udp_events"](sys.argv[1])
cnt = collections.Counter()
ids = collections.Counter()
for seq, typ, tsc, a, b, c, d in evs:
    if typ != 6:
        continue
    ids[a & 0xFFFF] += 1
    if (a & 0xFFFF) == FLIP_ID:
        cnt[(c, d)] += 1
print("zdarzeń %d, zgubionych %d, wywołań wg id: %s" % (
    len(evs), lost, ", ".join("%x:%d" % kv for kv in ids.most_common(8))))
for (c, d), n in cnt.most_common():
    print("Flip dwFlags %08x (%s), ddRVal %08x: %d" % (c, names(c), d, n))
