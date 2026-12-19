"""Porównaj pokrycie demo001 z czasami tych samych scen w innych przebiegach."""

import argparse
from math import sqrt
from pathlib import Path
from statistics import mean
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from frametimes import read_times  # noqa: E402
from glcoverage import load  # noqa: E402

N = 1345  # odstępy pomiędzy 1346 klatkami dema
LAYERS = ("0–1 tekstur", "2 tekstury", "dst=ONE", "dst inne")


def correlation(x, y):
    a, b = mean(x), mean(y)
    norm = sqrt(sum((v-a)**2 for v in x) * sum((v-b)**2 for v in y))
    return sum((u-a)*(v-b) for u, v in zip(x, y)) / norm if norm else float("nan")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("coverage", type=Path, help="demo001 z coverage=1 lub 2")
    parser.add_argument("logs", nargs="+", type=Path, help="frametimes=1, odniesienie jako pierwsze")
    parser.add_argument("--lag", type=int, choices=range(5), default=0,
                        help="porównaj pole i z czasem i+lag we wszystkich logach")
    args = parser.parse_args()
    try:
        data = load(args.coverage)[-N:]
        runs = [read_times(p)[-N:] for p in args.logs]
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    if len(data) != N or any(len(run) != N for run in runs):
        parser.error("zbyt krótki profil demo001")
    ref = runs[0]
    areas = [[int(row[k]) for _, row in data] for k in range(5, 9)]
    print("Korelacja pola z czasem odniesienia, przesunięcie 0–4 odstępów")
    for title, area in zip(LAYERS, areas):
        print(f"{title:14}", *(f"{correlation(area[:-4], ref[d:N-4+d]):6.3f}" for d in range(5)))

    order = sorted(range(N), key=ref.__getitem__)
    slow = order[-68:]
    print("Skrócenie potrzebne do 35 fps w profilu [s]", round(sum(ref)/1e6 - N/35, 3))
    print("Zysk po skróceniu 68 najwolniejszych do najwyżej 28,57 ms [s]",
          round(sum(max(ref[i]/1e6 - 1/35, 0) for i in slow), 3))
    print("Grupy wg czasów odniesienia. Pole [tys. px] w kolejności powyżej, potem czas [ms]")
    print(" " * 47, *(p.stem for p in args.logs))
    # Ciężkie sceny (docs/14 §1): pole mieszania z dst innym niż ONE od 2 Mpix.
    heavy = [i for i in range(args.lag, N) if areas[3][i - args.lag] >= 2_000_000]
    for label, indices in (("całość", range(N)), ("szybkie", order[:673]),
                           ("środek", order[673:-68]), ("wolne", slow),
                           ("937–942", range(937 + args.lag, 943 + args.lag)),
                           ("≥2 Mpix", heavy)):
        valid = [i for i in indices if i >= args.lag]
        print(f"{label:8} {len(valid):4}",
              *(f"{mean(area[i-args.lag] for i in valid)/1000:7.1f}" for area in areas),
              *(f"{mean(t[i] for i in valid)/1000:10.2f}" for t in runs))


if __name__ == "__main__":
    main()
