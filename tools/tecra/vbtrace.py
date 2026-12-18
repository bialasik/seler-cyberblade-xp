"""Analiza zakończonych zapisów VBTRACE v2. Tylko lokalne pliki, bez dostępu do karty."""
import argparse
from collections import Counter
from itertools import permutations
from pathlib import Path
import struct


def require(condition, what):
    if not condition:
        raise ValueError(what)


def samples(lines):
    rows = []
    for line in lines:
        if " cycles=" in line:
            name, *fields = line.split()
            rows.append(dict(name=name, **dict(t.split("=") for t in fields)))
        elif line.startswith(("pre ", "post ", "vb ", "list ")):
            key, *data = line.split()
            rows[-1][key] = [int(x, 16) for x in data]
        elif line.startswith("rle "):
            image = []
            for run in line.split()[1:]:
                count, value = run.split("*")
                require(0 < int(count) <= 4096 - len(image), "błędna długość RLE")
                image.extend([int(value, 16)] * int(count))
            require(len(image) == 4096, "niepełny obraz")
            rows[-1]["image"] = image
    return rows


def mask(x, y, side=40, scale=1, color=0x07e0):
    return [color if i >= x and j >= y and (i-x) + scale*(j-y) < scale*side else 0x1234
            for j in range(64) for i in range(64)]


def diff(a, b):
    require(len(a) == len(b), "różne długości")
    return [i for i in range(len(a)) if a[i] != b[i]]


def xyz(words):
    return " ".join(f"{i:08x}" for i in words[4:7])


def top(vertices):
    """Model dla zebranych śladów. Surowe słowa, także dla Y w rodzaju FFE88081."""
    def signed(w):
        return (w ^ 0x80000000) - 0x80000000
    return min(vertices, key=lambda v: (signed(v[1]), signed(v[0])))


def order_reference(row):
    data, name = row["list"], row["name"]
    require(data[24:26] == [0xffc3e020, 0xffe88081], "oczekiwano F5 i trzech punktów")
    vertices = [data[i:i+5] for i in (26, 31, 36)]
    if name == "YQ":
        require(data[41] == 0xffe84681, "oczekiwano wymiany gniazd")
        vertices = [vertices[1], data[42:47], vertices[2]]
    expected = top(vertices)
    for base in (4, 20):
        actual = row["post"][base:base+3] + row["post"][base+7:base+9]
        require(actual == expected, f"{name} F5 {actual} zamiast {expected}")
    if name == "Y2":
        return mask(8, 8)
    if name == "YU":
        return [0x1234 if i//64 == 8 else c for i, c in enumerate(mask(8, 8))]
    if name == "YQ":
        return [0x7e0 if 8 <= x < 48 and 8 <= y < 48 else 0x1234
                for y in range(64) for x in range(64)]
    return [0x7e0 if 0 <= (x-8 if name == "Y3" else 47-x) < 40-2*abs(y-28) else 0x1234
            for y in range(64) for x in range(64)]


def analyze(path, export):
    lines = path.read_text(encoding="ascii").splitlines()
    require(lines[0].startswith("VBTRACE v2 ") and lines[-1] == "code=0", "przerwana próba lub inna wersja")
    mode = lines[0].split()[2]
    rows = samples(lines)
    require(rows, "brak danych")
    require(mode in {"K", "K8", "KY", "KM"} or mode.rstrip("br") in {"D1", "D7", "D8", "E8", "G"},
            "nieznany tryb")
    require(rows[0]["name"] == rows[-1]["name"] == "K0", "brak kontroli")
    if mode in ("KY", "KM"):
        groups = ("Y3", "Y2") if mode == "KY" else ("YM", "YU")
        names = [name for name in groups for _ in range(6)] + (["YQ"]*2 if mode == "KY" else [])
        require([r["name"] for r in rows[1:-1]] == names, "niepełna seria permutacji")
        for group in groups:
            orders = [tuple(tuple(r["list"][i:i+2]) for i in (26, 31, 36))
                      for r in rows if r["name"] == group]
            require(len(set(orders)) == 6 and set(orders) == set(permutations(orders[0])),
                    "brak permutacji " + group)
    trials = []
    for idx, row in enumerate(rows):
        name, image, data = row["name"], row["image"], row["list"]
        sync = int(row["sync"], 16)
        require(len(data) == int(row["n"]) and len(data) % 4 == 0, "długość listy")
        require(len(row["pre"]) == len(row["post"]) == 48, "stan MMIO")
        require((row["pre"][2] ^ sync) & 0x3ffff == 0, "stan synchronizacji")
        ref = mask(8, 8)
        if name in ("Y3", "Y2", "YQ", "YM", "YU"):
            ref = order_reference(row)
        elif name == "K1":
            ref = mask(16, 8, scale=2)
        elif name.startswith("K2"):
            x, y = struct.unpack("<ff", struct.pack("<II", *data[26:28]))
            ref = mask(x, y, 8, color={8: 0xf800, 24: 0x07e0, 40: 0x001f}[x])
            require(row["post"][4:7] == data[26:29], "K2 XYZ")
        elif name in ("A", "B"):
            trials.append(row)
            if name == "B":
                ref = mask(16, 12)
        else:
            require(name in ("K0", "K8"), "nieznany przypadek")
        changed = [i for i, pixel in enumerate(image) if pixel != 0x1234]
        bbox = None
        if changed:
            xs = [i % 64 for i in changed]
            bbox = min(xs), changed[0]//64, max(xs), changed[-1]//64
        errors = len(diff(image, ref))
        require(len(changed) == int(row["pixels"]), "liczba pikseli")
        if name.startswith(("K", "Y")):
            require(not errors, "błąd kontroli " + name)
        colors = " ".join(f"{k:04x}={v}" for k, v in Counter(image).items())
        report = f"{name} bbox={bbox} {colors} diff={errors} XYZ={xyz(row['post'])}"
        if export:
            folder = path.with_suffix("") / f"{idx:02d}-{name}"
            folder.mkdir(parents=True, exist_ok=True)
            for key, values in (("list", data), ("vb", row.get("vb", [])), ("sync", [sync]*32)):
                (folder / (key+".bin")).write_bytes(struct.pack(f"<{len(values)}I", *values))
            for key, values in (("reference", ref), ("image", image)):
                (folder / (key+".565")).write_bytes(struct.pack("<4096H", *values))
            for key in ("pre", "post"):
                regs = [0x2370, 0x2800, 0x2818, 0x281c, *range(0x2a00, 0x2ab0, 4)]
                (folder / (key+".txt")).write_text("".join(
                    f"{r:04x} {v:08x}\n" for r, v in zip(regs, row[key])))
            (folder / "verdict.txt").write_text(report+"\n")
    expected = 0 if mode.startswith("K") else 3 if mode.endswith("b") else 1
    require(len(trials) == expected, "liczba list badanych")
    print(path.stem, mode, "kontrole OK", len(rows)-len(trials))
    for i, t in enumerate(rows):
        if t["name"] not in ("A", "B"):
            continue
        data = t["list"][24:]
        stride = 2 + bin(t["pre"][2] & 0xff00).count("1")
        vertices = [data[j:j+stride] for j in (0, stride, 2*stride)]
        require(all(len(v) == stride for v in vertices), "niepełna trójka")
        predicted = top(vertices)
        match = predicted[:3] == t["post"][4:7] == t["post"][20:23]
        matches = [j for j in range(len(data)-2) if data[j:j+3] == t["post"][4:7]]
        print(t["name"], t["pixels"], xyz(t["pre"]), "->", xyz(t["post"]),
              "XYZ w liście od 7FD0", matches, "min(Y,X)", stride*vertices.index(predicted),
              "zgodne" if match else "NIEZGODNE", "RHW i kolor", predicted[3:5] == t["post"][11:13])
        # 2A24, 2A0C, 2A10 po dwóch kolejnych rysowaniach bez specular i UV.
        if t["sync"].lower() == "ffc3fc20" and i + 2 < len(rows):
            later = rows[i+2]["post"]
            print("  pola 5–7 po dwóch listach zgodne:",
                  [later[13], later[7], later[8]] == data[5:8])
    if mode.endswith("b"):
        require([t["name"] for t in trials] == ["A", "B", "A"], "brak A–B–A")
        a, b, last = trials
        stride = 8 if mode == "Gb" else 5
        require(len(a["vb"]) == 6*stride and a["sync"] == b["sync"] == last["sync"],
                "rozmiar VB lub synchronizacja")
        for t, dx, dy in ((a, 0, 0), (b, 8, 4)):
            for i, (x, y) in enumerate(((8, 8), (48, 8), (8, 48))):
                xy = t["vb"][i*stride:i*stride+2]
                require(struct.pack("<II", *xy) == struct.pack("<ff", x+dx, y+dy), "XY w VB")
        require(a["list"] == b["list"] == last["list"], "zmiana listy")
        require(a["vb"] == last["vb"] and diff(a["vb"], b["vb"]) ==
                [i*stride+j for i in range(3) for j in range(2)], "inna zmiana VB")
        for key in ("pre", "post", "image"):
            print(key, "A/B", diff(a[key], b[key])[:20], "A/A", diff(a[key], last[key])[:20])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--export", action="store_true", help="rozpakuj każdą próbę obok pliku wejściowego")
    parser.add_argument("logs", type=Path, nargs="+")
    args = parser.parse_args()
    for path in args.logs:
        analyze(path, args.export)
