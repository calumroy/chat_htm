#!/usr/bin/env python3
"""Explain missed segment matches in a file written by stream_trace.

  analyse_trace.py TRACE misses STEP COL [COL...]   compare a cue with the best pooling segments
  analyse_trace.py TRACE cells POSITION SENTENCE    learning cells at one position, pass by pass
  analyse_trace.py TRACE stability [FROM_PASS]      how often each word reuses its cells
  analyse_trace.py TRACE false [FROM_PASS]          who made the predictions that did not come true
  analyse_trace.py TRACE causes CUE LAST_TRAINING_PASS  why each pool column was not forecast
"""
import collections
import sys


class Step:
    __slots__ = ("t", "run", "sentence", "position", "word", "winners", "predicted", "fired", "changes")

    def __init__(self, t, run, sentence, position, word):
        self.t, self.run, self.sentence, self.position, self.word = t, run, sentence, position, word
        self.winners = [{}, {}]  # layer -> column -> (learning mask, active mask, burst)
        self.predicted = {}      # column -> mask
        self.fired = []          # (column, cell, segment, owner, hits)
        self.changes = {}        # (column, cell, segment) -> (owner, before, after)


def load(path):
    steps = []
    with open(path) as f:
        for line in f:
            kind, *rest = line.split()
            if kind == "S":
                t, run, sentence, position, word = rest
                steps.append(Step(int(t), int(run), int(sentence), int(position), word))
            elif kind == "W":
                for item in rest[1:]:
                    c, learn, active, burst = item.split(":")
                    steps[-1].winners[int(rest[0])][int(c)] = (int(learn, 16), int(active, 16), burst == "1")
            elif kind == "P":
                for item in rest:
                    c, mask = item.split(":")
                    steps[-1].predicted[int(c)] = int(mask, 16)
            elif kind == "F":
                for item in rest:
                    where, owner, hits = item.split(":")
                    steps[-1].fired.append((*map(int, where.split(".")), owner, int(hits)))
            elif kind == "D":
                bar = rest.index("|")
                parse = lambda items: {int(c): float(p) for c, p in (x.split(":") for x in items)}
                steps[-1].changes[tuple(map(int, rest[0].split(".")))] = (
                    rest[1], parse(rest[2:bar]), parse(rest[bar + 1:]))
    return steps


def bits(mask):
    return [i for i in range(64) if mask >> i & 1]


def cells_of(step, layer=1, cells=4):
    return {c * cells + b for c, (learn, _, _) in step.winners[layer].items() for b in bits(learn)}


def previous_sentence(steps, i):
    j = i - steps[i].position
    return steps[j].sentence if j >= 0 else None


def misses(steps, t, columns):
    """Replay every write up to t, then compare the target cells with the cue."""
    segments, owner, written = {}, {}, collections.defaultdict(list)
    for i, s in enumerate(steps):
        if s.t == t:
            break
        for key, (who, before, after) in s.changes.items():
            segments[key], owner[key] = after, who
            if set(before) != set(after):
                written[key].append(i)
    cue = cells_of(steps[i])
    s = steps[i]
    print(f"step {t} pass {s.run} sentence {s.sentence} word {s.word} after sentence {previous_sentence(steps, i)}")
    for col in columns:
        ranked = sorted(((sum(c in cue and p > 0.2 for c, p in syn.items()), key)
                         for key, syn in segments.items() if key[0] == col and owner[key] == "p" and syn), reverse=True)
        for hits, key in ranked[:2]:
            syn = segments[key]
            w = steps[written[key][-1]] if written[key] else None
            print(f"  col {col} segment {key} hits {hits}/{len(syn)} last new synapse at "
                  f"{(w.t, w.run, w.word, 'sentence', w.sentence) if w else None}")
            for c, p in sorted(syn.items()):
                if c in cue and p > 0.2:
                    continue
                now = s.winners[1].get(c // 4)
                state = ("weak synapse" if c in cue else "column lost" if now is None
                         else f"column won with cell {bits(now[0])}")
                print(f"    target {c // 4}.{c % 4} perm {p:.2f}: {state}")


def cells(steps, position, sentence):
    """One row per pass. A cause says why each changed column holds its cell."""
    last = None
    for i, s in enumerate(steps):
        if s.position != position or s.sentence != sentence:
            continue
        now = {c: v[0] for c, v in s.winners[1].items()}
        kinds = collections.Counter()
        if last:
            for c, mask in now.items():
                if c not in last:
                    kinds["new column"] += 1
                elif last[c] != mask:
                    prev = steps[i - 1]
                    kinds["burst" if s.winners[1][c][2] else "carried" if c in prev.winners[1] else "predicted"] += 1
        print(f"pass {s.run:3d} t {s.t} after {previous_sentence(steps, i)} changed {dict(kinds)} "
              + " ".join(f"{c}.{''.join(map(str, bits(m)))}{'*' if s.winners[1][c][2] else ''}"
                         for c, m in sorted(now.items())))
        last = now


def stability(steps, start):
    """Group each word of each sentence by the sentence before it."""
    groups = collections.defaultdict(list)
    for i, s in enumerate(steps):
        if s.run >= start and i >= s.position:
            groups[s.sentence, s.position, s.word].append((previous_sentence(steps, i), s))
    print("sentence position word | same previous sentence: columns, cells kept | other previous sentence: columns, cells | bursts per visit")
    for (sentence, position, word), visits in sorted(groups.items()):
        table = {True: [], False: []}
        for a in range(len(visits)):
            for b in range(a + 1, min(a + 6, len(visits))):
                (pa, sa), (pb, sb) = visits[a], visits[b]
                wa, wb = sa.winners[1], sb.winners[1]
                table[pa == pb].append((len(wa.keys() & wb.keys()) / len(wa),
                                        sum(wa[c][0] == wb[c][0] for c in wa.keys() & wb.keys()) / len(wa)))
        mean = lambda rows, k: f"{sum(r[k] for r in rows) / len(rows):.2f}" if rows else "-"
        bursts = sum(v[2] for _, s in visits for v in s.winners[1].values()) / len(visits)
        print(f"{sentence} {position:2d} {word:6s} | {mean(table[True], 0)} {mean(table[True], 1)} | "
              f"{mean(table[False], 0)} {mean(table[False], 1)} | {bursts:.2f}")


def false(steps, start):
    """Split predictive columns by outcome and by the owner of the segment that fired."""
    total = collections.Counter()
    for i in range(len(steps) - 1):
        if steps[i].run < start:
            continue
        rest = steps[i + 1:i + 1 + 12]
        owners = collections.defaultdict(set)
        for col, _, _, owner, _ in steps[i].fired:
            owners[col].add(owner)
        for col, who in owners.items():
            source = "sequence" if who == {"s"} else "pooling" if who == {"p"} else "both"
            delay = next((k for k, s in enumerate(rest, 1) if col in s.winners[1]), None)
            outcome = ("true" if delay == 1 else "early by 1-3" if delay and delay <= 4
                       else "early by 4+" if delay else "never")
            total[source, outcome] += 1
            total["all", outcome] += 1
    for (source, outcome), count in sorted(total.items()):
        print(f"{source:9s} {outcome:13s} {count}")


def causes(steps, cue_position, last):
    """Classify every pool column at every scored cue by its best pooling segment."""
    segments, owner = {}, {}
    wins, pools = {}, {}
    result, missing = collections.Counter(), collections.Counter()
    for i, s in enumerate(steps):
        if s.run == last and s.position > cue_position:
            count = wins.setdefault(s.sentence, collections.Counter())
            count.update(s.winners[1].keys())
            pools[s.sentence] = sorted(c for c, k in count.items() if k >= 2)
        if s.run > last and s.position == cue_position:
            cue = cells_of(s)
            for col in pools[s.sentence]:
                if col in s.predicted:
                    result["predicted"] += 1
                    continue
                found = [(sum(c in cue and p > 0.2 for c, p in syn.items()), key)
                         for key, syn in segments.items() if key[0] == col and owner[key] == "p" and syn]
                hits, key = max(found, default=(0, None))
                # A few shared cells say nothing. Call it a learned cue only above half.
                if key is None or 2 * hits <= len(segments[key]):
                    result["no segment for this cue"] += 1
                    continue
                result[f"segment one or more short, best {hits}"] += 1
                for c, p in segments[key].items():
                    if c in cue and p > 0.2:
                        continue
                    missing["weak synapse" if c in cue else "column lost" if c // 4 not in s.winners[1]
                            else "column won with another cell"] += 1
        for key, (who, _, after) in s.changes.items():
            segments[key], owner[key] = after, who
    print(dict(result))
    print("missing targets of the short segments:", dict(missing))


def main():
    steps = load(sys.argv[1])
    mode, args = sys.argv[2], list(map(int, sys.argv[3:]))
    if mode == "misses":
        misses(steps, args[0], args[1:])
    elif mode == "cells":
        cells(steps, *args)
    elif mode == "stability":
        stability(steps, args[0] if args else 1)
    elif mode == "causes":
        causes(steps, *args)
    elif mode == "false":
        false(steps, args[0] if args else 1)
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main()
