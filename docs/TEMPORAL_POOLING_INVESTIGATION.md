# Temporal pooling investigation

Start with the [current problem and next tests](TEMPORAL_POOLING_CURRENT.md).
The results below describe an earlier version of the learner.

Updated 31 December 2026 on `experiment/short-sentence-capacity`.
[Scoring and commands](SENTENCE_CAPACITY.md) · [Constitution review and next work](TEMPORAL_POOLING_FIX_PLAN.md)

**The fix is partial.** After 120 passes, short-suffix forecasts rose from
15/40 to 30/40. The layer recognised all 40 suffixes after seeing them
in both versions. It still loses earlier predictions, especially after
“farm” and “camp” in shuffle 31. It also predicts more extra columns.

## Results on the same streams

The baseline is [chat f4a4306](https://github.com/calumroy/chat_htm/commit/f4a4306f730fee938f52924d43380bd921fce438)
with engine `9bc2b61`. The [new engine](https://github.com/calumroy/htm_flow/commit/bf87bab92a3c467a0a42eddd0bd9ef719ca27f13)
uses the same text configuration, synapse budget, activation thresholds
and scoring. Each run starts fresh. Five more passes score the familiar
sentences with learning still enabled.

| Training | Shuffles | Before | Now |
|---|---|---:|---:|
| 20 passes | 42, 91, 17, 73, 5, 31, 59, 83 | 160/160 | 160/160 |
| 60 passes | 42, 91, 17, 73, 5, 31 | 120/120 | 120/120 |
| 80 passes | 5, 31 | 36/40 | 35/40 |
| 100 passes | 5, 31 | 23/40 | 30/40 |
| 120 passes | 5 | 10/20 | 19/20 |
| 120 passes | 31 | 5/20 | 11/20 |

At 80 passes shuffle 5 slipped from 20 to 19 and shuffle 31 stayed at
16. At 100 passes the scores rose from 15 to 19 and from 8 to 11.
The improvement depends on when training stops.

The original four-word, longer and mixed suffixes each kept 40/40 at
20 passes in shuffles 42 and 91. Shared place improved from 33/40 to
34/40, with all five corn forecasts still missing in shuffle 91.
Shuffle 101 also scored 20/20 on the short suffix after 20 passes.

### Cost in extra predictions

A correct forecast identifies the best of four reference pools before
“and”. A next-input hit requires the predicted column to win on “and”
itself. Some extra predictions belong to a later pool. “Outside” counts
predictions belonging to neither the next word nor the observed later
pool. These targets were disjoint in the short runs below.

| Training | Later hits before → now | Next-input hits before → now | Outside before → now |
|---|---|---|---|
| 20 passes | 531/540 → 514/540 | 1881/1920 → 1890/1920 | 710 → 918 |
| 60 passes | 405/420 → 393/415 | 1417/1440 → 1411/1440 | 398 → 566 |
| 120 passes | 70/140 → 115/140 | 480/480 → 480/480 | 80 → 121 |

At 120 passes next-input precision fell from **480/630 (76.2%)** to
**480/716 (67.0%)**. There were 27 new bursts in shuffle 5 and seven
in shuffle 31, with no continued bursts across 4800 winning-column
occurrences. Excellent recall and few bursts can coexist with poor
precision and a wrong ending.

## What changed during training

### The cue kept its columns but lost its cells

On the baseline, shuffle 31 ended the “farm” cue with the same 12
columns on passes 60 and 120. Only four learning masks matched.
Column 74, cell 2, segment 9 and column 76, cell 1, segment 9 each
still had ten connected targets in the old cue and only three in the
new cue. Nine are needed to fire. This is a change in the input to a
surviving association.

The trace locates an earlier break. Compare passes where the previous
sentence ended in “milk”. In pass 94, “fresh” had one different winner
from pass 60 and “farm” kept all 12 learning masks. In pass 96, 135 and
176 replaced 133 and 150 on “fresh”. At step 3815, nine “food” columns
burst. All 12 food columns stayed the same and all 12 learning masks
changed. Only five of the original masks remained on “farm”, then four
at pass 99. The first changed winner is an observation. The reason
for its change still needs testing.

The previous sentence matters too. On pass 64, after “soup”, only one
farm mask agreed with pass 60. All 12 agreed again by pass 90 after
“milk”. A temporary switch can represent legitimate history. Passes
60 and 120 on “farm” both followed “milk”. On “camp” the preceding
endings differ, so that comparison alone cannot establish forgetting.

### Sequence memory treated a firing pool as unused

In shuffle 31 the baseline “town” cue kept 11 of 12 masks. At step 3803
sequence memory took column 72, cell 0, slot 9. It had fired at 3767,
but its sequence claim time was −1. The same cell had a sequence slot
last claimed at 75 that had never fired. At 4105 cell 1 lost slot 11,
which had fired at 4087. Slot 0 in that cell had last fired at 269.
By 4127 the best remaining pool in column 72 matched only two targets.

[Sequence allocation](../htm_flow/docs/TEMPORAL_POOLER.md#how-sequence-memory-competes-with-pooling)
now checks both kinds of use when a fired pool would be overwritten.
It also allows a previously fired sequence slot with a strict majority
of exact predecessor cells to guide cell selection once one cell has
no empty slots. A six-of-ten match can guide learning during a burst.
It still cannot fire a nine-hit prediction. Neither rule uses sentence
identity, position or pass count.

### Which changes helped

Using recency alone scored 10/20 on each 120-pass order, recovering
the five soup misses. Adding the restricted context rule raised this
to 19/20 and 11/20. A broader majority rule reached 40/40 but missed
all five corn forecasts on the longer suffix in shuffle 91 and failed
the three-animal test. Another variant scored 38/40 but missed the
existing original-suffix and immediate recall requirements. Both were
rejected. Allowing pooling to search other weak slots when the oldest
was protected also left shuffle 31 at 11/20.

## Remaining 120-pass failure

The new trace compares all 12 cue columns, recording the complete learning
mask of each column. In shuffle 5, 11 masks survived on each of “farm”
and “camp”. Its only miss was corn at step 4957. Columns 72 and 74 matched
seven and six targets respectively.

In shuffle 31 all 12 “town” masks survived and all five soup forecasts
returned. Both “farm” and “camp” improved from four to eight surviving
masks. That still leaves too little support on specific segments.

| Ending | Correct | What the direct diagnostic recorded |
|---|---:|---|
| Milk | 5/5 | Reference columns 60, 61, 62, 63 |
| Soup | 5/5 | Reference columns 72, 73, 74, 76 |
| Meat | 1/5 | On four misses, columns 48, 62, 63, 74 matched 3, 7, 10, 7 targets. Only 63 fired. Milk and meat tied. |
| Corn | 0/5 | Columns 74 and 76 matched 7 and 7 on four misses, 7 and 6 on the fifth. Neither fired. |

Start with **step 4817**. Check which target cells changed on 74 and
76, and whether the synapses needed for the new history ever formed.
The only successful meat cue at step 4907 followed corn. All four meat
misses followed milk. Test both transitions in more orders before assuming
the preceding sentence caused the difference. Use the [next experiments](TEMPORAL_POOLING_FIX_PLAN.md#what-to-investigate-next)
to check separation and precision before changing thresholds.

## Controls

With shuffles 42 and 91 at 20 passes, full pooling produced 40/40
short forecasts and 480/480 immediate hits from 874 predictions.
With pooling off, no repeated suffix pools formed. Immediate hits
were 474/480 from 480 predictions. Keeping pooling but disabling
backward input learning also produced no repeated pools. A separate
synthetic replay test with a fixed seed measured retention of 0% off and 33.3%
on, with no transition bursts in either condition. In the A/B/A
test, A returned with full recall and zero overlap with B. Those
synthetic results do not settle the harder text case.

## Verification

All 51 enabled chat tests and 46 selected engine tests passed in groups
using optimised C++17 builds with a single Taskflow worker. The engine
selection covers allocation, sequence learning, distinct targets, pooling,
replay and integration suite 5. Three additional chat diagnostics
ran for mixed lengths, shared places and the negative controls. Shared-place
accuracy is descriptive. The disabled shuffle 31 accuracy diagnostic was
run separately and failed as detailed above.
