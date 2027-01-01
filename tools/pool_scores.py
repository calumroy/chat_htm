"""Measure the next pool using the existing two-layer sentence trace."""

import argparse
from collections import Counter, defaultdict
from fractions import Fraction


def closest(refs, columns):
    if not columns:
        return None
    scores = {label: Fraction(2 * len(columns & ref), len(columns) + len(ref))
              for label, ref in refs.items()}
    best = max(scores.values())
    labels = [label for label, score in scores.items() if score == best]
    return labels[0] if best and len(labels) == 1 else None


def pool(frames):
    counts = Counter(col for frame in frames for col in frame)
    return {col for col, count in counts.items() if count >= 2}


def score(lines, reference, split, single):
    groups = defaultdict(list)
    for line in lines:
        fields = line.split()
        order, epoch, label, word, layer, step = map(int, fields[:6])
        if layer != 1 or epoch < reference:
            continue
        active, predicted, cells = set(), set(), set()
        for field in fields[9:]:
            if not field.startswith("c"):
                break
            col, mask, _, pred = map(int, field[1:].split(","))
            if mask and (not single or mask.bit_count() == 1):
                active.add(col)
                cells.update((col, j) for j in range(mask.bit_length()) if mask & (1 << j))
            if pred:
                predicted.add(col)
        groups[order, epoch, label].append((word, step, active, predicted, cells))

    labels = defaultdict(set)
    for order, epoch, label in groups:
        labels[order, epoch].add(label)
    for (order, epoch), seen in list(labels.items()):
        if seen != labels[order, reference]:
            raise ValueError("Incomplete set of sequence labels")
    refs = defaultdict(dict)
    results = defaultdict(Counter)
    previous = {}
    for (order, epoch, label), rows in groups.items():
        if (len(rows) < split + 2 or len(rows) != len(groups[order, reference, label])
                or any(word != j+1 or step != rows[0][1]+j
                                    for j, (word, step, _, _, _) in enumerate(rows))):
            raise ValueError("Expected one complete presentation per pass and label")
        sets = [row[2] for row in rows]
        prefix, suffix = pool(sets[:split]), pool(sets[split:])
        cell_suffix = pool([row[4] for row in rows[split:]])
        cell_prefix = pool([row[4] for row in rows[:split]])
        if epoch == reference:
            refs[order, 3][label] = cell_prefix
            refs[order, 2][label] = cell_suffix
            refs[order, 0][label] = prefix
            refs[order, 1][label] = suffix
            continue
        first, second = refs[order, 0], refs[order, 1]
        if label not in second:
            raise ValueError("Missing frozen reference")
        guess = closest(second, rows[split-1][3])
        correct = closest(second, suffix) == label
        source = closest(first, prefix) == label
        # Decode only the last active cells before the split. Score the
        # observed suffix separately, keeping the references fixed.
        active_guess = closest(refs[order, 2], rows[split-1][4])
        active_match = closest(refs[order, 2], cell_suffix) == label
        stats = results[order]
        prefix_guess = closest(refs[order, 3], rows[split-1][4])
        stats.update(active_prefix=prefix_guess == label,
                     prefix_joint=prefix_guess == label and active_match)
        stats.update(active_forecast=active_guess == label, active_recognised=active_match,
                     active_joint=active_match and active_guess == label)
        stats.update(trials=1, nonempty=bool(suffix), recognised=correct, guesses=guess is not None,
                     forecast=guess == label, joint=correct and guess == label, source=source,
                     both=source and correct, chain=source and correct and guess == label,
                     repeated=len(suffix), distinct=len(set.union(*sets[split:])))
        for j in range(1, len(sets)):
            name = "split" if j == split else "internal"
            stats[name] += len(sets[j])
            stats[name + "_kept"] += len(sets[j] & sets[j-1])
        if order in previous:
            step, last = previous[order]
            if step + 1 != rows[0][1]:
                raise ValueError("Non-contiguous scoring stream")
            stats["boundary"] += len(sets[0])
            stats["boundary_kept"] += len(last & sets[0])
        previous[order] = rows[-1][1], sets[-1]
    if not results:
        raise ValueError("No scoring passes")
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace")
    parser.add_argument("--reference", type=int, required=True)
    parser.add_argument("--split", type=int, required=True)
    parser.add_argument("--single", action="store_true", help="Only count winners with one active cell")
    args = parser.parse_args()
    if args.split < 2:
        parser.error("Need at least two inputs per prefix")
    with open(args.trace, encoding="utf-8") as stream:
        rows = score(stream, args.reference, args.split, args.single)
    for order, counts in rows.items():
        print(order, dict(counts))
    print("total", dict(sum(rows.values(), Counter())))
