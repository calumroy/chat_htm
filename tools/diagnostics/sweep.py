#!/usr/bin/env python3
"""Run stream_eval on many files, configs and shuffles. Print one summary row per group.

  sweep.py --held DIR --engine NAME=BINARY[:CONFIG_DIR] ... [--configs base,wide]
           [--shapes crossed,unrelated] [--sizes n4_len10,n4_len20] [--passes 20]
           [--orders 42,91] [--jobs 4] [--log FILE]

Each run is pinned to one core, so one Taskflow worker does the work and the
result repeats exactly.
"""
import argparse
import collections
import concurrent.futures
import os
import queue
import re
import subprocess
from pathlib import Path


def cue(name):
    """Words shown before the forecast. Read from the sentence shape, never tuned."""
    if name.startswith("crossed"):
        length = int(re.search(r"len(\d+)", name).group(1))
        return 3 + (length - 4) // 2 + 1  # up to and including the unique place
    return 0  # half the sentence


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--held", type=Path, required=True)
    p.add_argument("--engine", action="append", required=True)
    p.add_argument("--configs", default="base")
    p.add_argument("--shapes", default="crossed,unrelated")
    p.add_argument("--sizes", default="n4_len10,n8_len10,n16_len10,n4_len20")
    p.add_argument("--passes", default="20")
    p.add_argument("--orders", default="42,91")
    p.add_argument("--jobs", type=int, default=os.cpu_count())
    p.add_argument("--log", type=Path)
    a = p.parse_args()

    cores = queue.Queue()
    for c in range(a.jobs):
        cores.put(c)

    def run(job):
        engine, binary, config, group, path, passes, order = job
        core = cores.get()
        try:
            r = subprocess.run(
                ["taskset", "-c", str(core), binary, "--file", str(path), "--config", str(config),
                 "--passes", passes, "--order", order, "--cue", str(cue(path.name)), "--label", path.stem],
                capture_output=True, text=True)
        finally:
            cores.put(core)
        if r.returncode:
            raise RuntimeError(r.stderr)
        return job, r.stdout.strip()

    jobs = []
    for spec in a.engine:
        name, rest = spec.split("=", 1)
        binary, _, folder = rest.partition(":")
        for config in a.configs.split(","):
            for passes in a.passes.split(","):
                for shape in a.shapes.split(","):
                    sizes = a.sizes.split(",") if shape in ("crossed", "unrelated") else [""]
                    for size in sizes:
                        group = f"{shape}_{size}".rstrip("_")
                        for path in sorted(a.held.glob(group + "_*.txt")) or sorted(a.held.glob(group + "*.txt")):
                            for order in a.orders.split(","):
                                jobs.append((name, binary, Path(folder or a.held) / f"{config}.yaml",
                                             group, path, passes, order))

    totals = collections.defaultdict(lambda: collections.defaultdict(float))
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        for job, line in pool.map(run, jobs):
            engine, _, config, group, _, passes, _ = job
            if a.log:
                with a.log.open("a") as f:
                    f.write(f"{engine} {config.stem} {line}\n")
            t = totals[(group, passes, config.stem, engine)]
            t["runs"] += 1
            for key, value in re.findall(r"(\w+)=(\S+)", line):
                if "/" in value:
                    hit, total = value.split("/")
                    t[key] += int(hit)
                    t[key + "_n"] += int(total)
                elif key not in ("order", "seed", "passes", "n"):
                    t[key] += float(value)

    print("| data | passes | network | engine | runs | next word | forecast | recognise | "
          "L1 recall | L1 precision | L1 burst |\n|---|---:|---|---|---:|---:|---:|---:|---:|---:|---:|")
    for (group, passes, config, engine), t in sorted(totals.items()):
        pct = lambda k: f"{100 * t[k] / t[k + '_n']:.1f}%"
        mean = lambda k: f"{100 * t[k] / t['runs']:.1f}%"
        print(f"| {group} | {passes} | {config} | {engine} | {t['runs']:.0f} | {pct('word')} | {pct('forecast')} | "
              f"{pct('recognise')} | {mean('L1_recall')} | {mean('L1_precision')} | {mean('L1_burst')} |")


if __name__ == "__main__":
    main()
