# Can one learned sequence predict the next?

## Current experimental results

For “and finds …”, Layer 1 predicted the ending before “and” on
**74/80** trials after 20 training passes and **80/80** after 60.
The preceding local version scored 72/80 at both lengths. The test
uses four familiar sentences, four training shuffles and five scoring
passes per shuffle. It continues learning during scoring.

A correctly predicted cell that stays active for one more input can
now learn the earlier cue when another predicted winner confirms the
transition. This recovered the five late soup misses in shuffle 73
and the three late milk misses in shuffle 17. At 20 passes shuffle 73
still lacks a soup pool and shuffle 91 misses one soup forecast.
The shared-place fixture fell from 34/40 to 33/40. See the
[measurements, controls and next tests](TEMPORAL_POOLING_FIX_PLAN.md).
The sections below describe the original branch unless marked otherwise.

## Baseline at dcbd2eb

Layer 1 recognised each phrase in **40 of 40 trials** but predicted the
second phrase before it started in **5 of 40**. Copying the currently
active columns also scored 5/40. All five HTM successes came from one
ending in one training order.

## What the test measures

The network reads one word per step. Layer 0 receives the encoded word.
Layer 1 receives Layer 0's active cells. Temporal pooling in Layer 1
aims to keep some columns active as the words change. If those columns
distinguish one phrase from another, predicting them could identify a
whole phrase without generating every word.

For example, the test checks the prediction after “small cat eats fresh
food near home”, before “and then finds milk”. All four [sentences](../tests/test_data/sentence_capacity_complex.txt)
continue with “and then finds”. Predicting “and” alone cannot identify
the ending. Only the test knows where the phrases start and end.

The test calls a column part of a **pool** if it was active at least
twice in a phrase. After 20 training passes, the test saves a reference
pool for each phrase. Before the next phrase starts, it compares the
columns containing predictive cells with the four possible endings.
Afterwards it compares the observed pool with the same references.
Only a unique correct match counts. The network never receives the pools.

## What we know

- **The first word and the pool use different columns.** Across 40 trials,
  the second pool contained 225 column occurrences. None was active for
  “and”. So even a perfect prediction of the next word would miss the
  pool. Sequence memory predicted 20 of those 225 after the place name.
  No segment assigned to temporal pooling predicted any of them.
- **Repeated columns do not guarantee enough active cells.** In 23 trials,
  fewer than nine cells selected for learning earlier in the phrase were
  still learning at the place name. A distal segment needs nine distinct
  active targets in this configuration. In the other 17 trials, repeated
  cells activated segments, but only five predictions were correct.
- **Changing the targets helped one test and hurt another.** Using cells
  that were learning together two steps earlier raised the phrase score
  to 15/40. It reduced the short-sentence score two words ahead from
  13/15 to 9/15. We did not adopt that rule.
- **The separate forecast is not an HTM prediction.** A [diagnostic tool](../htm_flow/tools/diagnostics/pool_forecaster.hpp)
  with its own memory identified the continuation on 40/40 trials, even
  with pooling off. It started after the verb, not the place name. The
  caller told it to look eight words ahead.

## Next investigation on the working tree

Start with the loss of the distinguishing column in order 91 and the
identical pools in order 17. The [investigation plan](TEMPORAL_POOLING_FIX_PLAN.md#what-still-fails-and-what-to-investigate-next)
lists the segment trace, controls and equal-density experiment.

## Original investigation priorities

1. **Trace the first word.** For each column that repeats later, record
   its prediction after the place name, its connected input overlap at
   “and” and whether it won inhibition. Compare with the columns that
   actually won. Then move the scoring point by one word. Check whether
   the failure depends on where the test splits the sentence.
2. **Follow individual segments from creation to replay.** We counted
   targets when each segment was written, but did not follow the same
   segment through training. Check whether its targets become active
   together again, lose permanence or get replaced. Count cases where
   sequence memory has reserved every segment on a cell.
3. **Check where the animal's context disappears.** With four short
   sentences, Layer 0 missed all 20 endings, including 15 ties. Compare
   its learning cells after the animal, “likes” and “warm”. If two
   histories become identical there, changing Layer 1 alone cannot
   restore the missing distinction in its input.
4. **Test beyond familiar sentences.** The place name currently identifies
   the ending on its own. Repeat the test with a shared place name, vary
   phrase lengths and use more network seeds. Repeat on non-text inputs
   to check whether the same failure occurs.

## How to judge a change

Keep the input continuous. Do not add reset signals, pauses or phrase
lengths. Compare the same seeds and input orders with pooling on, with
pooling off and with the current active columns copied forward.

Aim for at least four correct predictions in five attempts **for each
ending in each order**. Check that short-sentence prediction, separation
of unrelated sequences and low bursting survive longer training. The
enabled direct tests enforce the per-ending criterion. Some optional
diagnostics only report the scores.

See [sentence experiments](SENTENCE_CAPACITY.md#reproduce-the-results)
for commands and [the pooling algorithm](../htm_flow/docs/TEMPORAL_POOLER.md)
for how the layer selects cells and changes synapses.
