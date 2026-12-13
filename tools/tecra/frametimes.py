"""Porównanie ostatnich profili SwapBuffers z TRIDGL.LOG (docs/07, G5)."""

import argparse
from pathlib import Path
import re
from statistics import mean


def read_times(path):
    samples = []
    count = None
    with path.open(encoding="latin-1") as src:
        for line in src:
            if " start: tridgl " in line:
                samples = []
                count = None
            match = re.match(r"^\d+ prof: klatek (\d+),", line)
            if match:
                count = int(match[1])
                samples = []
            if " times " in line:
                offset, *values = map(int, line.split(" times ", 1)[1].split())
                if offset != len(samples):
                    raise ValueError(f"{path}: luka w zapisie przy {offset}")
                samples.extend(values)
    if not samples or len(samples) != count:
        raise ValueError(f"{path}: zapisano {len(samples)} z {count} odstępów, "
                         "sprawdź log=1, frametimes=1 i limit 2048")
    return samples


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--last", type=int, help="ile ostatnich odstępów uwzględnić")
    parser.add_argument("logs", nargs="+", type=Path, help="najpierw przebieg odniesienia")
    args = parser.parse_args()
    slow = None
    print("plik  n  suma[s]  p50[ms]  p95[ms]  p99[ms]  max[ms]  >=40ms  5% odn.[ms]")
    for path in args.logs:
        try:
            values = read_times(path)
        except (ValueError, OSError) as exc:
            parser.error(str(exc))
        if args.last is not None:
            if not 0 < args.last <= len(values):
                parser.error(f"{path}: --last poza zakresem 1..{len(values)}")
            values = values[-args.last:]
        n = len(values)
        if slow is None:
            ref_n = n
            slow = sorted(range(n), key=values.__getitem__, reverse=True)[:(n + 19) // 20]
        elif n != ref_n:
            parser.error("różne długości przebiegów, wybierz wspólny fragment przez --last")
        ordered = sorted(values)
        times = [ordered[(n - 1) * q // 100] for q in (50, 95, 99, 100)]
        print(path.name, n, f"{sum(values)/1e6:.2f}", *(f"{t/1000:.1f}" for t in times),
              sum(t >= 40000 for t in values), f"{mean(values[i] for i in slow)/1000:.2f}")


if __name__ == "__main__":
    main()
