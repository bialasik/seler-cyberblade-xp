"""Profil pokrycia ekranu w ostatnim przebiegu ICD, opis w docs/09."""

import argparse
from collections import Counter
from pathlib import Path
from statistics import mean
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from frametimes import read_times  # noqa: E402


def load(path):
    times = read_times(path)
    rows = []
    with path.open(encoding="latin-1") as src:
        for line in src:
            if " start: tridgl " in line or " cover 0 " in line:
                rows = []
            if " cover " not in line:
                continue
            fields = line.split(" cover ", 1)[1].split()
            if len(fields) != 25 or int(fields[0]) != len(rows):
                raise ValueError(f"{path}: nieciągły lub uszkodzony profil")
            if int(fields[4]):
                raise ValueError(f"{path}: przepełnienie tablicy tekstur")
            rows.append(fields)
    if len(rows) != len(times):
        raise ValueError(f"{path}: {len(rows)} wpisów cover i {len(times)} czasów")
    return list(zip(times, rows))


def report(title, data):
    if not data:
        return
    print(f"\n{title} ({len(data)} odstępów)")
    print("średnie ms   klatka    kick   finish     liczba finish")
    print(f"             {mean(t for t, _ in data)/1000:6.2f}",
          *(f"{mean(int(r[i]) for _, r in data)/1000:7.2f}" for i in (1, 2)),
          f"    {mean(int(r[3]) for _, r in data):7.2f}")
    print("pole w tys. px   bez mieszania 0–1 / 2 tekstury   z mieszaniem dst=ONE / inne")
    print("                 ", *(f"{mean(int(r[i]) for _, r in data)/1000:10.1f}" for i in range(5, 9)))
    area, tris, zero, hits = (Counter() for _ in range(4))
    for _, row in data:
        for i in (9, 17):
            key = tuple(row[i:i+5])
            if int(row[i+6]):
                area[key] += int(row[i+6])
                tris[key] += int(row[i+5])
                zero[key] += int(row[i+7])
                hits[key] += 1
    print("Dwie największe warstwy z mieszaniem na klatkę, suma wg stanu")
    print("tekstura  src/dst    rozmiar   2C04      razy    trójkąty    Mpix   alfa0%")
    for key, pixels in area.most_common(8):
        tex, blend, width, height, flags = key
        print(f"{tex:>8}  {blend} {width:>4}x{height:<4} {flags:>8} {hits[key]:7}"
              f" {tris[key]:10} {pixels/1e6:8.2f} {100*zero[key]/pixels:7.2f}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--last", type=int, help="liczba końcowych odstępów")
    parser.add_argument("--range", nargs=2, type=int, metavar=("START", "END"),
                        help="indeksy po --last, od zera, koniec włącznie")
    args = parser.parse_args()
    try:
        data = load(args.log)
    except (ValueError, OSError) as exc:
        parser.error(str(exc))
    if args.last is not None:
        if not 0 < args.last <= len(data):
            parser.error("--last poza zakresem")
        data = data[-args.last:]
    report("Całość", data)
    report("Od 40 ms", [pair for pair in data if pair[0] >= 40000])
    if args.range:
        a, b = args.range
        if not 0 <= a <= b < len(data):
            parser.error("--range poza zakresem")
        report(f"Odstępy {a}–{b}", data[a:b+1])


if __name__ == "__main__":
    main()
