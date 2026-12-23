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
    # Log narasta między przebiegami. Weryfikujemy wyłącznie ostatni profil.
    rows, cuts, depth = [], [], []
    with path.open(encoding="latin-1") as src:
        for line in src:
            if " start: tridgl " in line or " corners 0 " in line or " overdraw 0 " in line:
                rows, cuts, depth = [], [], []
            if " overdraw " in line:
                depth.append(line.split(" overdraw ", 1)[1].split())
            if " corners " in line:
                cuts.append(line.split(" corners ", 1)[1].split())
            if " cover 0 " in line and rows:
                rows, cuts, depth = [], [], []
            if " cover " in line:
                rows.append(line.split(" cover ", 1)[1].split())
    if depth and (cuts or len(depth) != len(rows)):
        raise ValueError(f"{path}: niepełny lub mieszany profil Z")
    if cuts and len(cuts) != len(rows):
        raise ValueError(f"{path}: niepełny zapis narożników")
    for i, fields in enumerate(rows):
        if len(fields) != 25 or int(fields[0]) != i:
            raise ValueError(f"{path}: nieciągły lub uszkodzony profil")
        if int(fields[4]):
            raise ValueError(f"{path}: przepełnienie tablicy tekstur")
        if depth:
            if len(depth[i]) != 15 or int(depth[i][0]) != i:
                raise ValueError(f"{path}: błąd indeksu profilu Z")
            values = list(map(int, depth[i][1:]))
            if (min(values) < 0 or values[13] or sum(values[5:8]) > values[4]
                    or values[9] + values[10] > values[8] or values[11] > values[10]):
                raise ValueError(f"{path}: niespójny profil Z lub poza siatką")
            fields.extend(depth[i][1:])
        if cuts:
            if len(cuts[i]) != 5 or int(cuts[i][0]) != i:
                raise ValueError(f"{path}: błąd indeksu narożników")
            _, candidates, affected, eligible, cut = map(int, cuts[i])
            if not (0 <= affected <= candidates and 0 <= cut <= eligible):
                raise ValueError(f"{path}: niespójny pomiar narożników")
            fields.extend(cuts[i][1:])
    if len(rows) != len(times):
        raise ValueError(f"{path}: {len(rows)} wpisów cover i {len(times)} czasów")
    return list(zip(times, rows))


def load_strips(path, count):
    """Wpisy coverage=4 z ostatniego przebiegu: trójkąty, dodatkowe pasy, piksele i µs dla 1 i 2 tekstur."""
    rows = []
    with path.open(encoding="latin-1") as src:
        for line in src:
            if " start: tridgl " in line or " strips 0 " in line:
                rows = []
            if " strips " in line:
                rows.append(list(map(int, line.split(" strips ", 1)[1].split())))
    if rows and (len(rows) != count or any(len(r) != 9 or r[0] != i for i, r in enumerate(rows))):
        raise ValueError(f"{path}: niepełny licznik pasów")
    return [r[1:] for r in rows]


def report_strips(times, rows):
    """Przewidywany zysk z pasów (docs/41). Pole sprzed testu Z, więc to górna granica."""
    order = sorted(range(len(times)), key=lambda i: times[i])
    slow = order[len(order) - max(1, len(order) // 20):]
    print("\nPasy pionowe tekstur, średnio na klatkę (przewidywanie przed testem Z)")
    print("                 tekstury  trójkąty  dod. pasy    tys. px     zysk ms   % klatki")
    for name, idx in (("wszystkie", range(len(times))), ("najwolniejsze 5%", slow)):
        frame = mean(times[i] for i in idx)
        for two in (0, 1):
            avg = [mean(rows[i][4 * two + k] for i in idx) for k in range(4)]
            print(f"{name:<17}{two + 1:>8}  {avg[0]:8.1f}  {avg[1]:9.1f}  {avg[2]/1000:9.1f}"
                  f"  {avg[3]/1000:10.3f}  {100*avg[3]/frame:9.2f}")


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
    if len(data[0][1]) == 39:
        # Kolor i Z to pełne pola, trzecia oraz dalsze próbki pochodzą z siatki 16×16.
        avg = [mean(int(row[i]) for _, row in data) for i in range(25, 39)]
        def samples(indices):
            return " ".join(f"{avg[i]*256/1000:.1f}" for i in indices)
        print(f"Clear {avg[3]:.2f}/klatkę, tys. px kolor {avg[0]/1000:.1f}, "
              f"Z {avg[1]/1000:.1f}, Z ponownie bez użycia {samples([2])}")
        print("Szacunki w tys. px na klatkę, siatka co 16 px, Z16")
        print("  2 tekstury z zapisem Z / odrzucone / nadpisane bliższym / remisy:",
              samples(range(4, 8)))
        print("  mieszanie dst inne / odrzucone / zbadana alfa / puste:", samples(range(8, 12)))
        print("  zapis Z z testem alfa lub offsetem:", samples([12]))
    if len(data[0][1]) == 29:
        candidates, affected, eligible, cut = (
            sum(int(row[i]) for _, row in data) for i in range(25, 29))
        pct = 100 * cut / eligible if eligible else 0
        print(f"Narożniki w {affected}/{candidates} trójkątach, szacowane pole "
              f"{cut} z {eligible} px ({pct:.2f}%), średnio {cut/len(data):.0f} px/klatkę")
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
        strips = load_strips(args.log, len(data))
    except (ValueError, OSError) as exc:
        parser.error(str(exc))
    if args.last is not None:
        if not 0 < args.last <= len(data):
            parser.error("--last poza zakresem")
        strips = strips[-args.last:]
        data = data[-args.last:]
    report("Całość", data)
    report("Od 40 ms", [pair for pair in data if pair[0] >= 40000])
    if args.range:
        a, b = args.range
        if not 0 <= a <= b < len(data):
            parser.error("--range poza zakresem")
        report(f"Odstępy {a}–{b}", data[a:b+1])
    if strips:
        report_strips([t for t, _ in data], strips)


if __name__ == "__main__":
    main()
