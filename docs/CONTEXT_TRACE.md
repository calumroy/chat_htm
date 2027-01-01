# Where the network loses context

The upper layer still distinguished all four histories before “and”.
The 0/40 ending score hid two separate problems. In 35 trials the
ending had no repeated winner. In one training order, different histories
also led the network to predict the same cells after “and”.

## How to interpret the scores

The original tables report coverage of all winners. For sequence recognition,
count only newly active columns in recall. Correctly predicting a continuing
column earns no entry credit. All false forecasts reduce entry precision.
A continued burst still counts as a burst. Score complete next-word decoding
and [upper-layer active cell forecasts](POOL_SCORES.md) separately.

## Repeat the trace

Use the chat submodule at `0a611a4`. Both layers run through Taskflow
with spatial learning, inhibition and proximal and distal pooling enabled.
The test appends to the trace, so start with a fresh file. Both regression
tests currently fail. Keep the assertions enabled.

```sh
cmake --build build --target chat_htm_tests
trace=$(mktemp)
CHAT_HTM_CONTEXT_TRACE="$trace" ./build/chat_htm_tests \
  --gtest_also_run_disabled_tests \
  --gtest_filter='*RetainsShortSuffixCuesAfter120Passes:*ExtendedShortSuffixCueDiagnosis'
python3 tools/context_trace.py "$trace" --first-pass 121
python3 tools/context_trace.py "$trace" --compare 5 1 2378 2388
python3 tools/context_trace.py "$trace" --compare 5 1 4818 4838
```

Each training order starts with a new network. The trace covers passes
60 and 120 and five scoring passes with learning enabled. The test records
the connected distal targets before each step and the active, learning
and predictive cells afterwards. The analyser reconstructed the predicted
cells exactly on all 1,120 layer observations. Capturing pass 60 separately
left every later trace row unchanged.

A shared state means the exact same set appeared at the same position
for a different ending in that training order. Count observations, including
both sides of each match. Shared columns can still contain different cells.
The final output column counts changes to connected targets or segment
type since the previous snapshot. It skips gaps. Changes in permanence
that stay on the same side of the connection threshold are invisible.
The trace reads every segment and uses the snapshot's 64-cell mask limit.
Keep it off for speed measurements.

## What changed on the shared words

Each row covers 20 upper-layer observations. The place word distinguishes
each ending. The next two words are common to all four sentences.

| Order | Input | Shared winner sets | Shared learning cell sets | Shared predicted cell sets |
|---|---|---:|---:|---:|
| 5 | Place | 0 | 0 | 0 |
| 5 | and | 20 | 0 | 10 |
| 5 | finds | 20 | 10 | 4 |
| 31 | Place | 0 | 0 | 0 |
| 31 | and | 20 | 0 | 0 |
| 31 | finds | 20 | 0 | 0 |

At steps 4818 and 4838, the histories through “farm” and “camp” each
had 14 learning cells after “and”. They shared ten. All twelve firing
sequence segments received eight hits from those shared cells alone.
Seven were sufficient. Removing every distinguishing cell in an offline
replay left all twelve predictions intact. On the next step the same
twelve cells represented “finds” in both cases.

Segment 3390 illustrates how this happened. At pass 60 it had eleven
connected targets. Six matched the shared cells at steps 2378 and 2388.
At pass 121 it had the same eleven targets, but eight matched the shared
cells. The input to that segment had changed. The two samples had different
preceding sentences, so this comparison cannot isolate the effect of time.
Lowering the threshold would leave the collision intact.

In order 31 the upper layer kept different learning cells through “finds”.
Yet 15 of 20 endings had no repeated winners. In order 5 all 20 were
empty. The forecast test compares predicted columns with frozen sets of
repeated winners. It cannot award a match against an empty reference.
An empty pool is itself a failure of temporal pooling. A later collision
cannot explain a forecast that was already missing at the split.

## Two rejected experiments

Both experiments started independently from the pinned engine. All
thresholds and scoring rules stayed fixed. Neither rule used labels,
word positions or resets.

1. For a continuing winner, use the usual predicted cells when a segment
   fired on the previous step. Otherwise carry the old state forward.
2. Give a previously confirmed new winner some proximal credit for the
   next input when it loses inhibition and receives no existing credit.
   Multiply the spatial increment by the previous prediction scale and
   the fraction of current winners confirmed by prediction.

| Rule | Hits / predictions at split | Hits / actual winners | Empty ending pools | Correct forecasts |
|---|---:|---:|---:|---:|
| Pinned engine | 458/480 | 458/480 | 35/40 | 0/40 |
| Use new predictions | 476/508 | 476/480 | 40/40 | 0/40 |
| Give forward credit | 408/447 | 408/480 | 0/40 | 10/40 |

The pinned engine and the forward credit experiment each passed 39 of 51
enabled chat tests. The same 12 tests failed. The first experiment ran
only the two targeted chat cases and the generated streams.

Forward credit forecast 8/20 in order 5 and 2/20 in order 31. Two of the
four endings were never forecast correctly. Equal frequency makes 10/40
achievable by always choosing one ending.

The [generated streams](https://github.com/calumroy/htm_flow/blob/experiment/short-sentence-capacity/docs/FULL_STREAMS.md)
used three seeds, three network sizes and 28,775 steps per rule. The
baseline here is the pinned version before the empty-history change.

| Rule | Precision | Recall | Recognition |
|---|---:|---:|---:|
| Pinned engine | 71.32% | 47.37% | 97.19% |
| Use new predictions | 71.37% | 47.93% | 97.17% |
| Give forward credit | 70.76% | 47.60% | 96.65% |

A separate run used the same generator with seeds 16001 and 24001,
128 input bits, eight patterns and 20 training passes. Each network
started fresh. Each cell shows precision and recall.

| Columns | Winners | Pinned engine | Forward credit |
|---:|---:|---:|---:|
| 128 | 8 | 71.59% / 66.68% | 72.71% / 66.38% |
| 256 | 8 | 71.25% / 65.35% | 70.66% / 65.23% |
| 256 | 16 | 74.23% / 69.32% | 74.07% / 70.93% |

The gains depended on the winner count. Keep the current learner.
The next experiment should measure how often a segment predicts the wrong
continuation when only its shared targets match. Test whether that error
can guide allocation of a separate cell while retaining the existing
transition. Measure empty pools and false predictions independently.
