#!/usr/bin/env python3
"""Gdzie idzie czas w grze DOS-owej: czas i liczba wywołań każdej funkcji Glide, czytane w trakcie gry.

  prof.py gen glide2x.def stubs.S ovl.def      (make prof) eksporty przez nakładki z licznikiem czasu
  prof.py [N] [SEKUND]                         N pomiarów po tyle sekund z działającej gry na Tecrze;
                                               gra musi mieć w katalogu build/prof/GLIDE2X.OVL
Uruchamiać przez python3 -I.
"""
import os
import re
import struct
import sys
import time
HERE = os.path.dirname(os.path.abspath(__file__))
B = os.path.join(HERE, "build", "prof")

COMMON = r"""
/* Zrobione przez prof.py: nakładki eksportów z licznikiem czasu. Bok stosu: powrót, numer, ebx, czas wejścia. */
        .text
common: popl    %ecx
        movl    _prof_sp, %edx
        popl    (%edx)
        movl    %ecx, 4(%edx)
        movl    %ebx, 8(%edx)
        movl    %edx, %ebx
        addl    $24, _prof_sp
        rdtsc
        movl    %eax, 12(%ebx)
        movl    %edx, 16(%ebx)
        movl    8(%ebx), %ebx
        pushl   $back
        jmp     *table(,%ecx,4)
back:   subl    $4, %esp
        pushal
        rdtsc
        subl    $24, _prof_sp
        movl    _prof_sp, %ebx
        subl    12(%ebx), %eax
        sbbl    16(%ebx), %edx
        movl    4(%ebx), %ecx
        shll    $4, %ecx
        addl    %eax, _prof_res(%ecx)
        adcl    %edx, _prof_res+4(%ecx)
        incl    _prof_res+8(%ecx)
        cmpl    %eax, _prof_res+12(%ecx)
        jae     1f
        movl    %eax, _prof_res+12(%ecx)
1:      movl    (%ebx), %eax
        movl    %eax, 32(%esp)
        popal
        ret
        .data
        .p2align 4
        .globl  _prof_sp, _prof_res
_prof_sp: .long side
side:   .fill   24*16, 1, 0
"""


def names(path):
    return re.findall(r'^\s*"_(\w+@\d+)"\s*=\s*"(\w+@\d+)"', open(path, encoding="utf-8").read(), re.M)


def gen(src, asm, dfn):
    n = names(src)
    with open(asm, "w", encoding="utf-8") as f:
        f.write(COMMON + "_prof_res: .fill %d, 1, 0\ntable:\n" % (16 * len(n)))
        for a, b in n:
            f.write('        .long "_%s"\n' % b.replace("grGlideInit@0", "dosGlideInit@0"))
        f.write("        .text\n")
        for i, (a, b) in enumerate(n):
            f.write('        .globl "_P_%s"\n"_P_%s": pushl $%d\n        jmp common\n' % (a, a, i))
    with open(dfn, "w", encoding="utf-8") as f:
        f.write("LIBRARY glide2x.dll\nEXPORTS\n" + "".join('    "_%s" = "P_%s"\n' % (a, a) for a, b in n))


def look(count, sec):
    import argparse
    import hashlib
    sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "tecra"))
    import dos
    import tecractl as T
    c = T.load_conf(argparse.Namespace(agent_timeout=60, port=None, conf=None))
    d = dos.Dos(c["agent_ip"], dos.PORT, hashlib.sha256(c["token"].encode()).digest()[:8])
    m = open(os.path.join(B, "ovl.map")).read()
    pe = open(os.path.join(B, "ovl.dll"), "rb").read()

    def sym(s):
        return int(re.search(r"0x([0-9a-f]{8})\s+_?%s$" % s, m, re.M).group(1), 16) - 0x401000

    def rd(a, n):
        return b"".join(d.peek(a + i, min(1024, n - i), 4) for i in range(0, n, 1024))
    sig = b"Glide Version 2.61"                 # napis bez relokacji: po nim szukamy biblioteki w pamięci
    rva = 0
    for i in range(struct.unpack_from("<H", pe, struct.unpack_from("<I", pe, 60)[0] + 6)[0]):
        o = struct.unpack_from("<I", pe, 60)[0] + 24 + struct.unpack_from("<H", pe, struct.unpack_from("<I", pe, 60)[0] + 20)[0] + 40 * i
        va, raw, off = struct.unpack_from("<III", pe, o + 12)
        if off <= pe.index(sig) < off + raw:
            rva = pe.index(sig) - off + va - 0x1000
    try:
        cand = [int(open(os.path.join(B, "base.txt")).read(), 16)]
    except (OSError, ValueError):
        cand = []
    for base in cand + list(range(0x700000, 0x900000, 0x1000)) + list(range(0x100000, 0x700000, 0x1000)):
        if d.peek(base + rva, 18, 1) == sig:
            break
    else:
        sys.exit("biblioteki z prof nie ma w pamięci")
    open(os.path.join(B, "base.txt"), "w").write("%x" % base)
    n = [a for a, b in names(os.path.join(HERE, "..", "glide2x.def"))]
    res, mhz = base + sym("prof_res"), d.status()["mhz"]

    def snap():
        r = rd(res, 16 * len(n))
        return time.monotonic(), [struct.unpack_from("<QI", r, 16 * i) for i in range(len(n))]
    p = snap()
    swap = n.index("grBufferSwap@4")
    for i in range(count):
        time.sleep(sec)
        q = snap()
        fr = q[1][swap][1] - p[1][swap][1]
        ms = (q[0] - p[0]) * 1000
        rows = [((b[0] - a[0]) / mhz / 1000, b[1] - a[1], s) for a, b, s in zip(p[1], q[1], n) if b[1] != a[1]]
        inlib = sum(r[0] for r in rows)
        k = max(1, fr)
        print("%d klatek w %.0f ms (%.1f fps); na klatkę: Glide %.2f ms, gra i reszta %.2f ms" % (fr, ms, fr * 1000 / ms, inlib / k, (ms - inlib) / k))
        for t, c, s in sorted(rows, reverse=True)[:14]:
            print("  %9.3f ms  %8.1f razy  %7.2f us  %s" % (t / k, c / k, t * 1000 / c, s))
        p = q


if len(sys.argv) == 5 and sys.argv[1] == "gen":
    gen(*sys.argv[2:])
elif "-h" in sys.argv or "--help" in sys.argv:
    print(__doc__)
else:
    look(int(sys.argv[1]) if len(sys.argv) > 1 else 1, float(sys.argv[2]) if len(sys.argv) > 2 else 3)
