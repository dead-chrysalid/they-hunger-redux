"""Compare benchmark runs produced by tools/Bench.ps1.

Usage: python tools/Compare-Bench.py <result dir A (baseline)> <result dir B> [more dirs...]
Prints a markdown table of GPU frame time per spot and the change relative to A.
"""
import csv
import json
import sys
from pathlib import Path


def load(run_dir: Path):
    rows = {}
    with open(run_dir / "results.csv", newline="") as f:
        for row in csv.DictReader(f):
            rows[row["label"]] = row
    meta = {}
    if (run_dir / "run.json").exists():
        meta = json.loads((run_dir / "run.json").read_text(encoding="utf-8-sig"))
    return rows, meta


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 1
    runs = [Path(a) for a in argv[1:]]
    data = [load(r) for r in runs]
    base_rows = data[0][0]

    for run, (_, meta) in zip(runs, data):
        print(f"- **{run.name}**: {meta.get('upscaler', '?')} ({meta.get('config', '?')})")
    print()

    header = "| spot | " + " | ".join(r.name for r in runs) + " |"
    print(header)
    print("|" + "---|" * (len(runs) + 1))
    totals = [0.0] * len(runs)
    for spot in base_rows:
        cells = []
        base = float(base_rows[spot]["gpu_avg_ms"])
        for i, (rows, _) in enumerate(data):
            if spot not in rows:
                cells.append("–")
                continue
            v = float(rows[spot]["gpu_avg_ms"])
            totals[i] += v
            p99 = float(rows[spot]["gpu_p99_ms"])
            up = float(rows[spot]["upscale_avg_ms"])
            delta = "" if i == 0 else f" ({(v / base - 1) * 100:+.0f}%)"
            cells.append(f"{v:.2f} ms{delta} · p99 {p99:.2f} · up {up:.2f}")
        print(f"| {spot} | " + " | ".join(cells) + " |")
    print("| **sum** | " + " | ".join(
        f"{t:.2f} ms" + ("" if i == 0 else f" ({(t / totals[0] - 1) * 100:+.0f}%)")
        for i, t in enumerate(totals)) + " |")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
