"""Porównanie TCAP i migawek 6046 z serii V19 (docs/26). Tylko analiza lokalna."""
import argparse
from collections import Counter
from pathlib import Path
import re
import runpy

here = Path(__file__).resolve().parent
cap = runpy.run_path(str(here / "capdec.py"))
trace = runpy.run_path(str(here / "vbtrace.py"))
top, require = trace["top"], trace["require"]
marks = dict(zip((45, 46, 40, 41, 42, 43, 44),
                 "cpu cpu-idx dynamic static rotate indexed idx-dyn".split()))


def read_log(path):
    states, captures, parts = {}, [], []
    for line in path.read_text(encoding="latin1").splitlines():
        if line.startswith("state "):
            name = line.split()[1]
            gpu, cpu = (int(x, 16) for x in line.split("GART=")[1].split()[0].split("/"))
        elif line.startswith(" 234c="):
            states[name] = {int(k, 16): int(v, 16) for k, v in re.findall(r"(\w+)=(\w+)", line)}
        elif " base=" in line and " from=" in line:
            a, b = (int(x, 16) for x in re.search(r"from=(\w+) stop=(\w+)", line).groups())
            if b > a:
                parts.append((gpu + a - cpu, b - a))
        elif line.startswith(" capture="):
            require(parts and sum(n for _, n in parts) == int(line.split("=")[1].split()[0]),
                    "rozmiar zapisu")
            captures.append(parts)
            parts = []
    return states, captures


def last_triangle(words, before):
    # Wystarczą dwa warianty komend zaobserwowane w tej serii.
    slots, command, descriptors = None, None, []
    state = {}
    for kind, h, data, _ in cap["packets"](words, state):
        require(kind != "?", "nierozpoznany pakiet")
        if kind == "fmt":
            require(h == 0xffc3e020, "oczekiwano F5")
        elif kind == "tri3":
            require(h == 0xffe88081 and len(data) == 15, "zły pełny trójkąt")
            slots = [data[i:i+5] for i in (0, 5, 10)]
            command = h & 0xfffff
        elif kind == "tri1":
            require(h == 0xffe84681 and len(data) == 5 and slots, "zła wymiana")
            slots = [slots[1], data, slots[2]]
            command = h & 0xfffff
        elif kind == "vbtri":
            require(len(data) == 14, "oczekiwano 15 słów")
            descriptors.append((h, *data))
    if descriptors:
        require(slots is None and not state and len(descriptors) == 4, "inny układ 7FDx")
        require(before[0x2818] == 0x3e020 and before[0x281c] == 0x84681, "inny stan początkowy")
        # Hipoteza bezpośrednia. Wszystkie cztery grupy muszą wskazać ten sam rekord.
        candidates = [top([d[i:i+5] for i in (0, 5, 10)]) for d in descriptors]
        require(len(set(candidates)) == 1, "różne prognozy XYZ")
        return "7FDx", before[0x281c], candidates[0]
    require(slots and state.get("fmt") == 0x43e020, "brak trójkąta F5")
    return "F5", command, top(slots)


def signature(s):
    return s[0x281c], tuple(s[a] for a in (0x2a00, 0x2a04, 0x2a08, 0x2a1c, 0x2a20))


def series(folder):
    counts, previous = Counter(), None
    for letter in "ABCDGHIJ":
        path = folder / ("V19" + letter)
        states, captures = read_log(path.with_suffix(".TXT"))
        header, records = cap["records"](path.with_suffix(".BIN").read_bytes())
        expected = [n for m in marks for n in (m, m-10)]
        if letter == "J":
            expected = expected[:2]
        require([r["mark"] for r in records] == expected and not header["dropped"] and
                len(records) == header["records"] == len(captures), "niepełna seria")
        before = states["before-draw"]
        for stage in ("before-device", "after-device"):
            require(all(states[stage][a] == before[a] for a in before if 0x2818 <= a <= 0x2a24),
                    "zmiana stanu wierzchołków podczas inicjalizacji")
        if letter in "BCDHIJ":
            require(signature(before) == previous and before[0x2818] == 0x3e020,
                    "inny stan po poprzednim procesie")
        for r, parts in zip(records, captures):
            words, m = r["words"], r["mark"]
            require(len(words)*4 == sum(n for _, n in parts), "TCAP a długości odcinków")
            if m not in marks:
                continue
            post = states[marks[m]]
            kind, cmd, vertex = last_triangle(words, before)
            require((cmd, vertex) == signature(post) and post[0x2818] == 0x3e020,
                    f"{letter}{m} niezgodność pól F5 lub komendy")
            addr, size = parts[-1]
            require(post[0x2350] == addr and post[0x234c] == ((size >> 3)-1) << 13,
                    f"{letter}{m} stan DMA nie odpowiada ostatniemu odcinkowi")
            counts[kind] += 1
            if m == 45:
                print(path.name, kind, "+".join(str(n) for _, n in parts), "B",
                      f"2350={addr:08x} 281c={before[0x281c]:08x}->{cmd:08x}")
        _, cmd, vertex = last_triangle(records[-1]["words"], before)
        previous = cmd, vertex
    print("Zgodne migawki", dict(counts))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    series(parser.parse_args().folder)
