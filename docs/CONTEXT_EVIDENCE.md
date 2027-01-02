# Can earlier activity identify a wrong prediction?

**Yes, on familiar branches. Do not use it to split cells yet.** In a
replay of 17 generated streams, earlier activity identified 4,583 of
6,630 false predictions where two paths diverged. It also flagged 55 of
7,712 correct predictions. On rare histories with random endings, it
flagged almost as many correct predictions as wrong ones.

These are lower-layer cell forecasts from engine `54a1725`, 2 January
2027. The [replay](../tools/context_evidence.py) reads recorded activity.
It never changes a prediction, moves a segment or trains a second network.
It measures what information was available, not what a modified network
would learn.

The [local learning study](../htm_flow/docs/LOCAL_HISTORY.md) tests
slower synapse updates and checks whether a single segment can verify
a distinction without reading the layer's history.

## Example

Suppose both “camp” and “home” lead to the same cells at “finds”.
The network predicts cells for both “meat” and “milk”. A correct forecast
of one ending does not excuse predicting the other.

Consider one cell predicting “milk”. Suppose it failed on three earlier
visits after “camp” and never succeeded there. After other histories it
succeeded four times and failed once. On the next visit after “camp”,
the replay flags that forecast **before** the ending arrives.

If “milk” had succeeded even once after “camp” in the retained observations,
the stricter check would leave it alone. This example illustrates the
rule. The measured results below come from binary streams, not these
words. See the [actual cell 89 trace](CONTEXT_ALLOCATION.md).

## What the replay compares

An entry is a cell that the network predicted and that became active in
a newly winning column without a burst. Continued activity and bursts
earn no fresh confirmation. A predicted cell that did not activate counts
as false. Score each destination once, even if several segments fired.

For each forecast, find previous forecasts of the same destination from
the same nonempty set of current entries. Divide those observations by:

- the incoming segments that predicted the entries, or
- those segments and the connected synapses that fired, or
- the set of entries one to eight steps earlier, testing each delay
  separately. An empty earlier set cannot trigger a flag.

Flag a forecast if its subgroup has at least two more failures than
successes **and** the remaining observations have at least two more
successes than failures. `any` accepts a flag at any tested delay.
`consistent` also requires zero successes in that subgroup for at least
one qualifying delay. Both count a forecast only once.

The replay records its decision before reading the outcome. It updates
the counts after scoring, including during evaluation. It retains one
step per lower-layer segment slot, between 2,304 and 6,912 steps across
these runs. Growth starts a new segment identity. Neither the history
limit nor the eight delays are proposed learning parameters.

## What each option costs

The [original streams](../htm_flow/docs/GENERATED_STREAMS.md) contain
200 training and 20 scoring presentations per pattern. A branch is the
first different input after shared inputs. Stream `f` has no such branch.
The learner and replay receive no branch markers. The scorer uses the
position only to group results.

| Evidence at the branch | False forecasts flagged | Correct forecasts flagged |
|---|---:|---:|
| Incoming segments | 383 | 104 |
| Segments and firing synapses | 619 | 261 |
| Entries one step earlier | 688 | 238 |
| Entries four steps earlier | 2,745 | 111 |
| Entries eight steps earlier | 2,179 | 420 |
| Any tested delay | 4,783 | 1,185 |
| Any delay with no prior success | 4,583 | 55 |

Requiring no prior success spared 1,130 correct forecasts at the cost
of missing 200 more errors. If flagged forecasts were omitted from this
fixed recording, branch precision would rise from 53.77% to 78.91%.
The replay would retain 99.29% of the original hits. This is not recall
against all actual entries. It cannot recover a missing prediction.

The benefit depended on where the forecast occurred. The stricter check
flagged 166 false and 19 correct forecasts at other internal steps.
At pattern starts it flagged 52 false and 32 correct forecasts. Precision
there fell from 34.30% to 34.28%. Do not use it to detect boundaries.

## Different patterns and network sizes

The six additional runs used mixed presentation orders. Seed 31013 used
four patterns of length 13 with eight shared inputs. I examined these
runs during the fixed-delay comparison. Seed 62207 used six patterns of
length 12 with seven shared inputs. Both comparisons below use all eight
delays and the stricter check. The streams share a generator and are
not independent evidence about text.

| Seed | Columns / winners | False flagged / false | Correct flagged / correct |
|---|---:|---:|---:|
| 31013 | 128 / 8 | 20/58 | 0/447 |
| 31013 | 256 / 8 | 304/312 | 0/508 |
| 31013 | 256 / 16 | 70/271 | 2/985 |
| 62207 | 144 / 9 | 719/950 | 0/941 |
| 62207 | 288 / 9 | 887/932 | 15/993 |
| 62207 | 288 / 18 | 1,401/1,948 | 70/2,014 |

Increasing column count also lengthened the observation window. This
comparison cannot separate capacity from history length. At 256 columns,
doubling the winners reduced the fraction of errors detected from 97%
to 26%. A fixed delay or a larger layer is not a general solution.

## When a false association looks reliable

The [counter tests](../tools/test_context_evidence.py) isolate the
decision from network learning. They offer two forecasts with one
correct answer. Eight independent random cues describe earlier activity.
The correct answer is fixed, selected by the fifth cue, or chosen at
random. Each run keeps 256 observations and scores the next 3,840.

With two possible values per cue, the strict check caught every competing
forecast when the fifth cue determined the answer. It flagged nothing
when the answer was fixed or random. Seeds 31013 and 62207 agreed.

With **64 possible values per cue**, a value occurs only four times
on average in the window. Two failures can easily occur by chance.
For random answers the check flagged 957 errors and 915 hits with seed
31013, and 919 errors and 874 hits with seed 62207. There is no useful
information in those cues.

Raising the required margin from two to eight cut false alarms to one
and zero correct forecasts respectively. But when the fifth cue really
did determine the answer, the check then detected only 66 and 67 of
3,840 errors. Reject a larger fixed margin as a general fix.

## Engineering decision

Keep the evidence test outside the learner. It compares complete sets
of entries. It does not identify which earlier segment deserves credit.
The [constitution](../htm_flow/docs/HTM_FLOW_CONSTITUTION.md) requires
local credit, bounded cost and evidence that separation preserves useful
history. A filter on a recording cannot establish those properties.

Next, test whether a specific earlier firing segment predicts a conflict
again on **later, separate observations**. Choose the candidate delay on
one window and verify it on another. Compare with shuffled cues of the
same frequency. Reject the candidate if it also appears useful with
random endings. This tests whether the evidence repeats without using
the same observations to select and confirm a split.

Only then test a live change. Compare both old and new paths, first-time
transfer, bursts, next-entry precision and recall, and frozen upper-layer
pool forecasts with pooling on and off. None of those network effects
can be inferred from the replay.

## Reproduce

Use the engine checkout in [the allocation study](CONTEXT_ALLOCATION.md),
not the older chat pin. Use new output folders with `--generate`.
Omit that option to reuse saved traces. Each CSV reports every stream,
seed, position group and evidence type. The native totals repeat across
evidence types. Sum only one type at a time.

```sh
cmake --build build --target htm_feedback_trace
python3 -B tools/context_evidence.py build/entries \
  --generate build/htm_flow/htm_feedback_trace > build/entries.csv
python3 -B tools/context_evidence.py build/extra --validation \
  --generate build/htm_flow/htm_feedback_trace > build/extra.csv
python3 -B -m unittest discover -s tools
```

The 17-stream Python replay took 67 seconds and peaked at 144 MiB
on this machine, excluding trace generation. With a window of H steps,
P forecasts per step, D delays and K incoming segments per cell, the
replay stores up to O(HP(D + K)) records, including shared references
to entry sets and segment masks. It updates O(PD) counters per step
plus segment processing and key comparisons. These are diagnostic
costs, not an estimate of live network overhead.
