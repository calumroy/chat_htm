#!/usr/bin/env python3
"""Score engines on new sentences, then decide whether a change helps in general.

  sweep.py run     --engine BINARY --config BASE.yaml --log NAME.tsv [--set gate|final|fixtures]
                   [--screen] [--seeds 123,7,2026] [--jobs 4]
  sweep.py report  A.tsv [B.tsv ...]
  sweep.py compare BEFORE.tsv AFTER.tsv [--screen]

`run` skips runs that are already in the log, so it can be resumed. Each run
is pinned to one core. One worker then does all the work and results repeat.

The gate, fixed before any score was seen:
  1. Pair the runs of both engines by file, network, seed and shuffle.
  2. Every combination of data group, network and training length counts equally.
  3. A file is one independent sample. The error comes from the spread between
     files of the same group.
  4. KEEP needs a gain in forecast, next word, burst or precision whose 95%
     interval excludes zero, and no overall loss whose 95% interval does.
  5. KEEP also needs no loss on any one shape, size, length, network or training
     length. Here a loss is over 2 points with a 99% interval that excludes zero.

The screen is a fixed part of the gate. It decides on one change at a time.
  KEEP       one of the four scores is better and none is worse (95% interval).
  TOO CLOSE  one is better, and one is worse at 95% but not at 99%. Run the gate.
  REJECT     everything else.
The full gate checks all kept changes together. It reuses the screen runs.
"""
import argparse
import collections
import concurrent.futures
import csv
import hashlib
import math
import os
import queue
import re
import subprocess
import sys
import tempfile
from pathlib import Path

import yaml

import make_heldout

ROOT = Path(__file__).resolve().parents[2]
KEY = ("file", "network", "passes", "seed", "order")
ORDERS = (42, 91, 7)

# name -> (log field, sign of an improvement)
GATE = {"forecast": ("forecast", 1), "next word": ("word", 1),
        "burst": ("top_burst", -1), "precision": ("top_precision", 1)}
OTHER = {"context word": ("context", 1), "recognise": ("recognise", 1), "recall": ("top_recall", 1),
         "wins later": ("top_later", 1), "L0 burst": ("L0_burst", -1), "L0 precision": ("L0_precision", 1)}


def parts(name):
    shape, n, length, draw = re.fullmatch(r"([a-z]+)_n(\d+)_len(\d+)_d(\d+)", name).groups()
    return shape, int(n), int(length), int(draw)


def grid(names, seeds):
    """Yield (file, network, passes, seed, order).

    Small base-network groups use every seed with every file. Costly groups
    use one seed per file. Shuffles rotate so that no seed keeps one shuffle.
    """
    for name in names:
        shape, n, length, d = parts(name)
        pick = lambda s: (seeds[s], ORDERS[(d + s) % len(ORDERS)])
        every = range(len(seeds))
        one = every if shape == "framed" else [d % len(seeds)]
        for s in one if n == 32 or length == 30 else every:
            yield name, "base", 20, *pick(s)
        if (n, length) in ((8, 10), (8, 12)):
            for s in one:
                yield name, "base", 80, *pick(s)
        if (n, length) in ((8, 10), (16, 10), (8, 20), (8, 12)):
            for network in ("wide", "cells", "three", "tall"):
                for s in one:
                    yield name, network, 20, *pick(s)


def screened(file, network, passes, seed_index):
    """One seed per file, on 8 short, 8 long and 16 short sentences, plus two larger networks."""
    shape, n, length, d = parts(file)
    if shape == "framed" or passes != 20 or seed_index != d % 3:
        return False
    short = length <= 12
    return (network == "base" and ((n == 8 and length <= 28) or (n == 16 and short))
            or network in ("wide", "cells") and n == 8 and short)


def cue(name):
    """A crossed sentence is cued up to and including its own place word."""
    if not name.startswith("crossed"):
        return 0
    return 3 + (parts(name)[2] - 4) // 2 + 1


def digest(*blobs):
    return hashlib.sha256(b"\0".join(blobs)).hexdigest()[:12]


def run(a):
    seeds = [int(s) for s in a.seeds.split(",")]
    work = Path(tempfile.mkdtemp())
    if a.set == "fixtures":  # a regression check, never the gate
        files = {p.stem: p.read_text() for p in sorted((ROOT / "tests/test_data").glob("sentence_capacity_*.txt"))}
        jobs = [(f, "base", 20, s, o) for f in files for s in seeds for o in ORDERS]
        cues = dict.fromkeys(files, 7)
    else:
        files = {f: "".join(" ".join(s) + "\n" for s in lines)
                 for f, lines in make_heldout.sentence_files(a.set).items()}
        jobs = [j for j in grid(files, seeds) if not a.screen or screened(*j[:3], seeds.index(j[3]))]
        cues = {f: cue(f) for f in files}
    for f, text in files.items():
        (work / f"{f}.txt").write_text(text)
    configs = make_heldout.scaled_configs(yaml.safe_load(a.config.read_text()))
    for network, config in configs.items():
        (work / f"{network}.yaml").write_text(yaml.safe_dump(config, sort_keys=False))
    # A log may hold only one engine, config and data set.
    stamp = {"engine": digest(a.engine.read_bytes(), str(a.env).encode()), "config": digest(yaml.safe_dump(configs).encode()),
             "data": digest(*(t.encode() for t in files.values()))}

    done = set()
    if a.log.exists():
        for row in load(a.log).values():
            if any(row[k] != v for k, v in stamp.items()):
                sys.exit(f"{a.log} was written by another engine, config or data set")
            done.add(tuple(row[k] for k in KEY))
    jobs = [j for j in jobs if tuple(map(str, j)) not in done]
    cores = queue.Queue()
    for c in sorted(os.sched_getaffinity(0))[:a.jobs]:
        cores.put(c)

    def one(job):
        f, network, passes, seed, order = job
        core = cores.get()
        try:
            r = subprocess.run(["taskset", "-c", str(core), str(a.engine), "--file", str(work / f"{f}.txt"),
                                "--config", str(work / f"{network}.yaml"), "--passes", str(passes), "--seed", str(seed),
                                "--order", str(order), "--cue", str(cues[f])],
                               capture_output=True, text=True, env=os.environ | dict(e.split("=", 1) for e in a.env))
        finally:
            cores.put(core)
        if r.returncode:
            raise RuntimeError(f"{job}: {r.stderr}")
        fields = dict(re.findall(r"(\w+)=(\S+)", r.stdout))
        return dict(zip(KEY, job)) | {k: v for k, v in fields.items() if k not in KEY and k != "n"} | stamp

    new = not a.log.exists() or not a.log.stat().st_size
    a.log.parent.mkdir(parents=True, exist_ok=True)
    with a.log.open("a", newline="") as out, concurrent.futures.ThreadPoolExecutor(cores.qsize()) as pool:
        writer = None
        for i, row in enumerate(pool.map(one, jobs), 1):
            if writer is None:
                writer = csv.DictWriter(out, row, delimiter="\t", lineterminator="\n")
                if new:
                    writer.writeheader()
            writer.writerow(row)
            out.flush()
            print(f"\r{i}/{len(jobs)}", end="", file=sys.stderr, flush=True)
    print(file=sys.stderr)


def load(path):
    with open(path, newline="") as f:
        return {tuple(row[k] for k in KEY): row for row in csv.DictReader(f, delimiter="\t")}


def value(row, field):
    """A share from 0 to 1, or None if the file has no such case."""
    if "/" in row[field]:
        hit, total = map(int, row[field].split("/"))
        return hit / total if total else None
    return float(row[field])


def cells(rows, field, before=None):
    """{(shape, n, length, network, passes): {draw: [value or paired change]}}"""
    out = collections.defaultdict(lambda: collections.defaultdict(list))
    for key, row in rows.items():
        x = value(row, field)
        if x is None:
            continue
        if before is not None:
            x -= value(before[key], field)
        shape, n, length, draw = parts(row["file"])
        # The one framed file cannot show spread between files. Use its seeds.
        unit = row["seed"] if shape == "framed" else draw
        out[shape, n, length, row["network"], int(row["passes"])][unit].append(x)
    return out


def estimate(groups):
    """Return the mean over groups, its standard error and its degrees of freedom.

    One file is used by several networks, so its groups are summed first.
    """
    mean = lambda v: sum(v) / len(v)
    total = mean([mean([mean(r) for r in units.values()]) for units in groups.values()])
    files = collections.defaultdict(lambda: collections.defaultdict(float))
    for (shape, n, length, *_), units in groups.items():
        for unit, runs in units.items():
            files[shape, n, length][unit] += mean(runs) / len(units) / len(groups)
    variance, terms = 0.0, []
    for units in files.values():
        k = len(units)
        if k < 2:
            continue
        m = mean(list(units.values()))
        v = k * sum((x - m) ** 2 for x in units.values()) / (k - 1)
        variance += v
        terms.append(v * v / (k - 1))
    freedom = variance ** 2 / sum(terms) if any(terms) else 1
    return total, math.sqrt(variance), freedom


def t_limit(confidence, freedom):
    """Two-sided Student t limit by bisection on a numeric integral."""
    c = math.exp(math.lgamma((freedom + 1) / 2) - math.lgamma(freedom / 2)) / math.sqrt(freedom * math.pi)
    density = lambda x: c * (1 + x * x / freedom) ** (-(freedom + 1) / 2)

    def inside(limit, steps=400):
        h = limit / steps
        odd = sum(density(h * i) for i in range(1, steps, 2))
        even = sum(density(h * i) for i in range(2, steps, 2))
        return 2 * h / 3 * (density(0) + density(limit) + 4 * odd + 2 * even)

    low, high = 0.0, 700.0
    for _ in range(60):
        middle = (low + high) / 2
        low, high = (middle, high) if inside(middle) < confidence else (low, middle)
    return high


def levels(keys):
    """Name the slices that must not lose. Size and length use the base network."""
    out = collections.OrderedDict()
    keys = sorted(keys)
    plain = [k for k in keys if k[3] == "base" and k[4] == 20]
    for shape in dict.fromkeys(k[0] for k in plain):
        out[shape] = [k for k in keys if k[0] == shape]
    for n in sorted({k[1] for k in plain}):
        out[f"{n} sentences"] = [k for k in plain if k[1] == n and k[2] <= 12]
    for name, low, high in (("10-14 words", 0, 14), ("20-28 words", 20, 28), ("30 words", 30, 99)):
        out[name] = [k for k in plain if low <= k[2] <= high]
    for network in ("base", "wide", "cells", "three", "tall"):
        out[f"{network} network"] = [k for k in keys if k[3] == network and k[4] == 20]
    out["80 passes"] = [k for k in keys if k[4] == 80]
    return {name: chosen for name, chosen in out.items() if chosen}


def report_fixtures(name, rows):
    print(f"\n{name}: {len(rows)} runs\n\n| Fixture | " + " | ".join(GATE) + " |\n|---|" + "---:|" * len(GATE))
    for file in sorted({row["file"] for row in rows.values()}):
        chosen = [row for row in rows.values() if row["file"] == file]
        means = [sum(value(row, field) for row in chosen) / len(chosen) for field, _ in GATE.values()]
        print(f"| {file} | " + " | ".join(f"{100 * m:.1f}" for m in means) + " |")


def report(a):
    logs = {Path(p).stem: load(p) for p in a.logs}
    fields = GATE | OTHER
    for name, rows in logs.items():
        if any(row["file"].startswith("sentence_capacity") for row in rows.values()):
            report_fixtures(name, rows)
            continue
        by = {metric: cells(rows, field) for metric, (field, _) in fields.items()}
        print(f"\n{name}: {len(rows)} runs\n\n| Data | " + " | ".join(fields) + " |\n|---|" + "---:|" * len(fields))
        for level, keys in [("all", list(by["burst"])), *levels(by["burst"]).items()]:
            row = []
            for metric in fields:
                chosen = {k: by[metric][k] for k in keys if k in by[metric]}
                row.append(f"{100 * estimate(chosen)[0]:.1f}" if chosen else "-")
            print(f"| {level} | " + " | ".join(row) + " |")


def compare(a):
    before, after = load(a.before), load(a.after)
    if a.screen:
        seeds = [123, 7, 2026]
        before, after = ({k: v for k, v in rows.items() if screened(k[0], k[1], int(k[2]), seeds.index(int(k[3])))}
                         for rows in (before, after))
    if before.keys() != after.keys():
        sys.exit(f"the logs hold different runs: {len(before.keys() ^ after.keys())} are in only one")
    if {r["data"] for r in before.values()} != {r["data"] for r in after.values()}:
        sys.exit("the logs use different sentences")
    if not before:
        sys.exit("no runs to compare")
    print("All values are in percentage points. A positive change is better for every score.\n")
    print("| Score | Before | After | Change | 95% interval | Result |\n|---|---:|---:|---:|---:|---|")
    gains, losses, clear = [], [], []
    for metric, (field, sign) in (GATE | OTHER).items():
        mean, error, freedom = estimate(cells(after, field, before))
        margin = t_limit(0.95, freedom) * error
        low, high = sorted((sign * mean - margin, sign * mean + margin))
        verdict = "better" if low > 0 else "worse" if high < 0 else "no clear change"
        if metric in GATE:
            gains += [metric] if low > 0 else []
            losses += [f"{metric} overall"] if high < 0 else []
            clear += [metric] if sign * mean + t_limit(0.99, freedom) * error < 0 else []
        print(f"| {metric}{'' if metric in GATE else ' (report only)'} | {100 * estimate(cells(before, field))[0]:.1f} | "
              f"{100 * estimate(cells(after, field))[0]:.1f} | {100 * sign * mean:+.1f} | "
              f"{100 * low:+.1f} to {100 * high:+.1f} | {verdict} |")
    if a.screen:
        result = "REJECT" if clear or not gains else "TOO CLOSE" if losses else "KEEP"
        print(f"\n{len(before)} runs. {result}. Gains: {', '.join(gains) or 'none'}. Losses: {', '.join(losses) or 'none'}.")
        return
    print("\n| Slice | " + " | ".join(GATE) + " |\n|---|" + "---:|" * len(GATE))
    changes = {m: cells(after, field, before) for m, (field, _) in GATE.items()}
    for level, keys in levels(changes["burst"]).items():
        row = []
        for metric, (_, sign) in GATE.items():
            mean, error, freedom = estimate({k: changes[metric][k] for k in keys})
            lost = sign * mean < -0.02 and sign * mean + t_limit(0.99, freedom) * error < 0
            losses += [f"{metric} on {level}"] if lost else []
            row.append(f"{100 * sign * mean:+.1f}{' LOSS' if lost else ''}")
        print(f"| {level} | " + " | ".join(row) + " |")
    print(f"\n{'KEEP' if gains and not losses else 'REJECT'}. Gains: {', '.join(gains) or 'none'}. "
          f"Losses: {', '.join(losses) or 'none'}.")


def main():
    p = argparse.ArgumentParser()
    sub = p.add_subparsers(required=True)
    r = sub.add_parser("run")
    r.add_argument("--engine", type=Path, required=True)
    r.add_argument("--config", type=Path, required=True)
    r.add_argument("--log", type=Path, required=True)
    r.add_argument("--set", choices=("gate", "final", "fixtures"), default="gate")
    r.add_argument("--screen", action="store_true", help="only the fast part of the gate")
    r.add_argument("--seeds", default="123,7,2026")
    r.add_argument("--jobs", type=int, default=os.cpu_count())
    r.add_argument("--env", action="append", default=[], help="NAME=VALUE for the engine")
    r.set_defaults(call=run)
    s = sub.add_parser("report")
    s.add_argument("logs", nargs="+")
    s.set_defaults(call=report)
    c = sub.add_parser("compare")
    c.add_argument("before")
    c.add_argument("after")
    c.add_argument("--screen", action="store_true", help="compare only the fast part of the gate")
    c.set_defaults(call=compare)
    a = p.parse_args()
    a.call(a)


if __name__ == "__main__":
    main()
