#!/usr/bin/env python3
"""Generuje x86/matypes.h Mesy przy kompilacji krzyżowej (docs/07-opengl.md).

Mesa liczy offsety pól dla asemblera programem gen_matypes.c, który musi działać na celu
(Win32). Zamiast go uruchamiać, wyciągamy z niego wywołania OFFSET/SIZEOF/DEFINE, budujemy
plik C, w którym każda wartość trafia jako stała do wstawki asemblera, kompilujemy go
kompilatorem docelowym z -S i czytamy wartości z wyniku.

    python3 -I gl/gen_matypes.py MESA_DIR CC OUT [flagi kompilatora...]
"""
import os
import re
import subprocess
import sys
import tempfile


def main():
    mesa, cc, out = sys.argv[1], sys.argv[2], sys.argv[3]
    cflags = sys.argv[4:]
    src = open(os.path.join(mesa, "src/mesa/x86/gen_matypes.c"), encoding="latin-1").read()
    body = src[src.index("int main("):]
    items = []
    for m in re.finditer(r'\b(OFFSET|SIZEOF|DEFINE)\(\s*"([A-Z0-9_]+)\s*"\s*,\s*([^;]*?)\s*\);', body):
        kind, name, args = m.groups()
        if kind == "OFFSET":
            t, mem = [a.strip() for a in args.split(",", 1)]
            expr = "__builtin_offsetof(%s, %s)" % (t, mem)
        elif kind == "SIZEOF":
            expr = "sizeof(%s)" % args.strip()
        else:
            expr = "(%s)" % args.strip()
        items.append((name, expr, kind))
    if len(items) < 50:
        sys.exit("za mało pozycji w gen_matypes.c: %d" % len(items))
    lines = ['#include "main/glheader.h"', '#include "main/mtypes.h"', '#include "tnl/t_context.h"',
             "void gen(void) {"]
    for name, expr, _ in items:
        lines.append('  __asm__ volatile ("\\n# @@MATYPES@@ %s %%c0" :: "i" ((long)(%s)));' % (name, expr))
    lines.append("}")
    with tempfile.TemporaryDirectory() as d:
        c = os.path.join(d, "gen.c")
        s = os.path.join(d, "gen.s")
        open(c, "w").write("\n".join(lines) + "\n")
        subprocess.check_call([cc] + cflags + ["-S", "-o", s, c])
        asm = open(s).read()
    vals = dict(re.findall(r"# @@MATYPES@@ (\w+) (-?\d+)", asm))
    missing = [n for n, _, _ in items if n not in vals]
    if missing:
        sys.exit("brak wartości: " + ", ".join(missing))
    res = ["/* Wygenerowane przez gl/gen_matypes.py z src/mesa/x86/gen_matypes.c Mesy. */",
           "#ifndef __ASM_TYPES_H__", "#define __ASM_TYPES_H__", ""]
    for name, _, kind in items:
        v = int(vals[name])
        res.append("#define %s\t%s" % (name, ("0x%x" % v) if kind == "DEFINE" else str(v)))
    res += ["", "#endif /* __ASM_TYPES_H__ */", ""]
    open(out, "w").write("\n".join(res))


if __name__ == "__main__":
    main()
