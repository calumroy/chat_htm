"""Replay lower-layer forecasts. Compare evidence available before the next input."""

import argparse
import csv
import subprocess
import sys
from collections import Counter, deque
from itertools import zip_longest
from pathlib import Path

VALIDATION = {
    "r": (128, 128, 8, 13, 4, 8, 31013),
    "s": (128, 256, 8, 13, 4, 8, 31013),
    "t": (128, 256, 16, 13, 4, 8, 31013),
    "u": (144, 144, 9, 12, 6, 7, 62207),
    "v": (144, 288, 9, 12, 6, 7, 62207),
    "w": (144, 288, 18, 12, 6, 7, 62207),
}
LAGS = range(1, 9)
MODES = ("segments", "masks", *(f"lag{n}" for n in LAGS), "any", "consistent")


class Evidence:
    """Compare each subgroup with all other cases of the same current entries."""

    def __init__(self, window, margin):
        self.recent = deque(maxlen=window)
        self.margin = margin
        self.balance = Counter()
        self.hits = Counter()

    def suspect(self, entries, details, target):
        total = self.balance[entries, target]
        result = set()
        for name, key in details.items():
            group = entries, target, name, key
            part = self.balance[group]
            if part <= -self.margin and total - part >= self.margin:
                result.add(name)
                if name.startswith("lag"):
                    result.add("any")
                    if not self.hits[group]:
                        result.add("consistent")
        return result

    def learn(self, entries, details, outcomes):
        # Expire whole observations, so a subgroup cannot outlive its parent.
        if len(self.recent) == self.recent.maxlen:
            self._update(*self.recent.popleft(), -1)
        self.recent.append((entries, details, outcomes))
        self._update(entries, details, outcomes, 1)

    def _update(self, entries, details, outcomes, sign):
        for target, outcome in outcomes.items():
            self._add(self.balance, (entries, target), sign * outcome)
            for mode, value in details.items():
                key = entries, target, mode, value
                self._add(self.balance, key, sign * outcome)
                if outcome > 0:
                    self._add(self.hits, key, sign)

    @staticmethod
    def _add(counter, key, change):
        counter[key] += change
        if not counter[key]:
            del counter[key]


def resolve(predicted, active, previous, bursts, width):
    """Ignore continued activity and bursts. Count an absent cell as false."""
    return {c: 1 if c in active else -1 for c in predicted
            if c not in active or (c // width not in previous and c // width not in bursts)}


def replay(path, cfg, margin=2):
    from segment_audit import SLOTS, WIDTH, activity, decode

    _, columns, winners, length, count, shared, _ = cfg
    evidence = Evidence(columns * WIDTH * SLOTS, margin)
    history = deque(maxlen=max(LAGS))
    totals = Counter()
    versions = Counter()
    prior, pending, previous = {}, {}, set()
    entries, details = frozenset(), {}
    step = 0
    with path.open() as raw, path.with_suffix(".seg").open() as masks:
        lower = (row for row in map(str.split, raw) if row[4] == "1")
        for step, (row, line) in enumerate(zip_longest(lower, masks), 1):
            if not row or not line:
                raise ValueError("Truncated trace")
            epoch, _, position = map(int, row[:3])
            if epoch != 1 + (step - 1) // (length * count) or position != (step - 1) % length:
                raise ValueError("Unexpected presentation")
            active, predicted, bursts = activity(row)
            fired, edits = decode(line, step, predicted, columns, winners)
            outcomes = resolve(pending, active, previous, bursts, WIDTH)
            if epoch > 200:
                group = ("start" if position == 0 else
                         "fork" if shared and position == shared + 1 else "other")
                for target, outcome in outcomes.items():
                    totals[group, "native", outcome] += 1
                    for mode in pending[target]:
                        totals[group, mode, outcome] += 1
            evidence.learn(entries, details, outcomes)

            # Only confirmed new entries can describe how this state was reached.
            entries = frozenset(c for c, value in outcomes.items() if value > 0)
            details = {}
            if entries:
                incoming = tuple(sorted((slot, version, mask)
                                        for slot, (version, mask) in prior.items()
                                        if slot // SLOTS in entries))
                details["segments"] = tuple(pair[:2] for pair in incoming)
                details["masks"] = incoming
                for lag in LAGS:
                    if len(history) >= lag and history[-lag]:
                        details[f"lag{lag}"] = history[-lag]
            history.append(entries)
            pending = {c: evidence.suspect(entries, details, c) for c in predicted}
            previous = {c // WIDTH for c in active}
            # Record the version that fired before growth at this step.
            prior = {s: (versions[s], mask) for s, mask in fired.items()}
            versions.update(edits)
    if step != count * length * 220:
        raise ValueError("Incomplete training or scoring window")
    return totals


def generate(exe, folder, streams):
    from boundary_suite import schedule

    folder.mkdir(parents=True, exist_ok=False)
    for tag, cfg in streams.items():
        order = "mixed-trace" if tag in VALIDATION else schedule(tag)
        path = folder / tag
        with path.open("w") as raw, path.with_suffix(".seg").open("w") as masks:
            subprocess.run([exe, *map(str, cfg), "2", "1", "-1", "--" + order, "--segments"],
                           stdout=raw, stderr=masks, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--generate", metavar="EXE", help="Generate traces in a new folder")
    parser.add_argument("--validation", action="store_true")
    parser.add_argument("--margin", type=int, default=2)
    args = parser.parse_args()
    if args.margin < 2:
        parser.error("Require more than one observation")
    diagnostics = Path(__file__).resolve().parents[1] / "htm_flow/tools/diagnostics"
    if not (diagnostics / "segment_audit.py").is_file():
        parser.error("Use an engine with segment_audit.py, such as 54a1725")
    sys.path.insert(0, str(diagnostics))
    from segment_audit import STREAMS

    streams = VALIDATION if args.validation else STREAMS
    if args.generate:
        generate(args.generate, args.folder, streams)
    writer = csv.writer(sys.stdout)
    writer.writerow(["stream", "seed", "group", "mode", "native_hits", "native_errors",
                     "hits_lost", "errors_removed"])
    for tag, cfg in streams.items():
        totals = replay(args.folder / tag, cfg, args.margin)
        for group in ("fork", "other", "start"):
            for mode in MODES:
                writer.writerow([tag, cfg[-1], group, mode, totals[group, "native", 1],
                                 totals[group, "native", -1], totals[group, mode, 1],
                                 totals[group, mode, -1]])


if __name__ == "__main__":
    main()
