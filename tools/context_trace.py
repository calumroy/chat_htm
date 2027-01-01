"""Check live predictions and count states shared by different sequence IDs."""

import argparse
from collections import defaultdict


def decode(line):
    fields = line.split()
    order, epoch, label, word, layer, step, width, threshold, slots = map(int, fields[:9])
    active, learning, predicted = set(), set(), set()
    segments = {}
    for token in fields[9:]:
        index, *values = map(int, token[1:].split(","))
        if token[0] == "c":
            for cells, mask in zip((active, learning, predicted), values):
                cells.update(index * width + i for i in range(width) if mask & (1 << i))
        elif token[0] in ("p", "s"):
            segments[index] = (token[0], frozenset(values))
        else:
            raise ValueError(f"Unknown record at step {step}")

    fired = {j for j, (_, targets) in segments.items() if len(targets & learning) > threshold}
    if {j // slots for j in fired} != predicted:
        raise ValueError(f"Prediction mismatch at order {order}, step {step}, layer {layer}")
    columns = {cell // width for cell in active}
    states = tuple(map(frozenset, (columns, active, learning, predicted, fired)))
    return order, epoch, label, word, layer, step, states, segments


def shared(samples):
    """Count observations whose exact state also occurred with another label."""
    labels = defaultdict(set)
    for label, value in samples:
        labels[value].add(label)
    return sum(len(labels[value]) > 1 for _, value in samples)


def summarise(lines, first_pass):
    groups = defaultdict(list)
    previous = {}
    changes = defaultdict(int)
    for line in lines:
        order, epoch, label, word, layer, step, states, segments = decode(line)
        key = order, layer
        if key in previous:
            last_step, old = previous[key]
            if step <= last_step:
                raise ValueError("Use a fresh file with one trial per order")
            if step == last_step + 1 and epoch >= first_pass:
                # Both snapshots precede the step. Differences arose on the prior step.
                changes[order, layer, word] += sum(
                    old.get(j) != segments.get(j) for j in old.keys() | segments.keys()
                )
        previous[key] = step, segments
        if epoch >= first_pass:
            groups[order, layer, word].append((label, states))

    if not groups:
        raise ValueError("No matching observations")
    print("order layer position samples shared_columns shared_active shared_learning "
          "shared_predictions shared_segments changed_before")
    for key, rows in sorted(groups.items()):
        counts = [shared([(label, states[i]) for label, states in rows])
                  for i in range(len(rows[0][1]))]
        print(*key, len(rows), *counts, changes[key])


def compare(lines, order, layer, first, second):
    """Replay each saved network using only the two contexts' shared cells."""
    observations = {}
    for line in lines:
        fields = line.split(None, 6)
        step = int(fields[5])
        if int(fields[0]) == order and int(fields[4]) == layer and step in (first, second):
            if step in observations:
                raise ValueError("Duplicate observation")
            *_, states, segments = decode(line)
            observations[step] = states, segments, int(fields[6].split(None, 2)[1])
    if len(observations) != 2:
        raise ValueError("Choose two distinct recorded steps for this order and layer")
    common = observations[first][0][2] & observations[second][0][2]
    print("shared learning cells", *sorted(common))
    print("step slot source connected full_hits shared_hits required")
    for step in (first, second):
        states, segments, threshold = observations[step]
        for slot in sorted(states[4]):
            kind, targets = segments[slot]
            print(step, slot, kind, len(targets), len(targets & states[2]),
                  len(targets & common), threshold + 1)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace")
    parser.add_argument("--first-pass", type=int, default=1)
    parser.add_argument("--compare", type=int, nargs=4,
                        metavar=("ORDER", "LAYER", "STEP_A", "STEP_B"))
    args = parser.parse_args()
    with open(args.trace, encoding="utf-8") as stream:
        if args.compare:
            compare(stream, *args.compare)
        else:
            summarise(stream, args.first_pass)
