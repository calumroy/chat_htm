# Can the HTM predict the next phrase?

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

The network recognises two familiar phrases more reliably than it
predicts the second from the first. In the four-sentence test, Layer 1
identified each phrase on **40/40** trials after reading it. Before the
second phrase started, it identified that phrase on **5/40** trials.
All five successes came from one sentence in one training order.
**Sequence memory made those predictions. No temporal pooling segment
predicted a column in the next pool.**

See [findings and next investigations](TEMPORAL_POOLING_INVESTIGATION.md)
for the open questions and how to test a change.

## What the network sees

The [test input](../tests/test_data/sentence_capacity_complex.txt) is:

```text
small cat eats fresh food near home and then finds milk
small dog eats fresh food near town and then finds soup
small cat hides fresh food near camp and then finds meat
small dog hides fresh food near farm and then finds corn
```

The test shuffles the lines and joins them with spaces. The network
receives one word per timestep. It gets no line breaks, pauses, resets
or sentence labels. Only the test knows where to score a prediction.

The [word encoder](../src/encoders/word_row_encoder.hpp) uses one row
of bits per letter position. In the [two-layer configuration](../configs/word_rows_2layer_text.yaml),
Layer 0 receives the encoded word. Layer 1 receives Layer 0's active
cells. Both layers learn sequences. Only Layer 1 uses
[temporal pooling](../htm_flow/docs/TEMPORAL_POOLER.md).

## How the test distinguishes prediction from recognition

Consider “small cat eats fresh food near home” followed by “and then
finds milk”. The other three sentences also continue with “and then
finds”. Predicting “and” alone cannot distinguish the four endings.

A **pool** here means the columns that won at least twice within one
phrase. For example, a column active for “then” and “milk” counts even
if it was inactive for “finds”. This is a measurement made by the test.
The layer does not receive the pool or either phrase length.

1. Train on all four sentences for 20 passes. On the last pass, record
   the two pools for each sentence. Keep these reference sets fixed.
2. After the place name, record every Layer 1 column with a predictive
   cell. Compare those columns with the four reference pools for the
   second phrase. This is the **prediction**. No word of the second
   phrase has arrived.
3. After reading each phrase, compare its actual pool with the four
   references for that part of the sentence. This is **recognition**.
4. Repeat for five shuffled passes. The layers keep learning. Two
   training orders give 4 sentences × 5 passes × 2 orders = 40 trials.
   Layer seeds are 123 and 124, training order seeds 42 and 91, and
   scoring order seed 43.

Both comparisons use F1: twice the number of shared columns divided by
the sum of the two set sizes. Extra columns and missing columns both
reduce the score. Only a unique best match above zero counts. A tie
or an empty set is a miss. The test ranks four familiar alternatives;
it does not generate words or test unseen sentences.

## What the distal segments predicted

With pooling on, Layer 1 identified “and then finds corn” five times in
order 42. It never identified the other three continuations. In order 91
it missed all four. Copying the current active columns also scored 5/40,
but in the other order. With pooling off, the layer scored 2/40 and
still recognised both phrases on every trial.

None of the columns in the second pool won for “and”. Across 40 trials,
those pools contained 225 column occurrences. Only 20 of the 225 were
predictive after the place name. This is why a good prediction of the
immediate next word need not identify the next pool.

### Which segments fired?

The test saves the connections before the place name arrives. It checks
each segment against the cells selected for learning at the place name,
before any word of the next phrase arrives. It counts a segment as a
pooling segment if temporal pooling wrote to it and sequence memory has
not claimed it. This matters because sequence memory can reuse a slot.

Of the 225 column occurrences in the next pool:

- 60 had no pooling segment with a connected synapse.
- 18 had a pooling segment with eight active connected synapses, one
  short of the nine required to fire.
- 147 had a pooling segment, but none had more than seven active
  connected synapses.

Sequence segments accounted for all 20 correct column predictions.
Pooling can still affect which columns win and which sequence segments
form. Turning it off changed the result from 5/40 to 2/40. That does
not mean a pooling segment made the extra predictions.

### Did the repeated cells make the prediction?

This configuration uses **learning cells** as context for distal
prediction. These are the cells selected for learning, not every cell
activated by a burst. A column can repeat with a different cell. A cell
can also have repeated earlier but be inactive at the place name.

The test first verifies that using all current learning cells reproduces
the layer's predicted columns exactly. It then checks two subsets without
changing the network:

- Cells that were also learning at least once earlier in the first
  phrase identified the same five continuations as the full set.
- The remaining current learning cells identified none.

Two things limit prediction. A segment needs **nine distinct cells**
because `activation_threshold` is 8 and the comparison is strictly
greater than. In 23/40 trials fewer than nine repeated cells were still
learning. In the other 17, at least one segment fired from the repeated
cells alone, but only five predictions identified the right pool.

In separate runs using all current learning cells, reducing the threshold
to 4 raised the score to 10/40.
That is the expected score for a uniform guess among four choices.
Keeping the original threshold and training for 60 passes gave 4/40.
Neither change made prediction reliable.

### What do new pooling segments connect to?

The [target selection rule](../htm_flow/docs/TEMPORAL_POOLER.md#which-cells-can-activate-a-new-segment)
mixes cells that just entered the learning state with older cells.
It excludes cells active on the immediately preceding step.

In a temporary build we counted every new or replaced Layer 1 pooling
segment during training, across both orders. These are **writes**, not
distinct segments. A slot can be replaced several times.

- The pooler wrote 3,755 segments with 75,100 synapses. Of those
  synapses, 35,056 targeted cells learning on the current step. None
  targeted a cell active on the preceding step.
- At creation, 2,628 segments had enough targets learning together
  two steps earlier to fire if that context returned unchanged.
  That does not say which sequence they predicted or whether the
  connections survived until replay.

We tested two alternatives without changing the number of cells,
synapses or training passes. We also checked the three short sentences
after 60 passes, where Layer 1 normally identifies the ending 13/15
times after “likes”.

1. **Use all learning cells from two steps earlier.** The next phrase
   score rose from 5/40 to 15/40. Pooling segments predicted 57/225
   column occurrences. Only the “milk” and “corn” endings scored any
   hits. The short-sentence result fell to 9/15.
2. **Use the most recent earlier group with nine eligible cells.**
   Starting two steps back, skip cells active on the previous step.
   The score was 10/40, all for “milk”. The short result was 9/15.

We also tested whether sequence memory was weakening predictions that
arrived too early. With the original targets, skipping the penalty for
inactive cells on unclaimed pooling segments left the phrase score at
5/40. It raised the short result to 14/15. Combining that change with
targets from two steps earlier scored 10/40 and 9/15. None of these
experiments changed the shipped learning rule.

The distinction matters for the next experiment. At the place name,
the layer is predicting “and”. None of the columns used to score the
next pool win for “and”. Check whether the same column can win for
“and” and a later word without also winning for unrelated sequences.
Otherwise a correct next-word prediction and a correct pool prediction
require different columns.

## Why the eight-word forecast scored 40/40

The [test diagnostic](../htm_flow/tools/diagnostics/pool_forecaster.hpp)
measures how much information the current sequence segments contain.
It is not part of the HTM or the CLI. The test asks for a prediction
after “small cat eats”, not after “home”. At that point **no
Layer 1 column had won twice** on any of the 40 trials. There was no
first pool by this test's definition.

The caller gives the diagnostic the number of steps to look ahead.
For each active sequence segment it stores the most recent completed
group's repeated Layer 1 columns and final winners. It uses every
overlapping group of eight inputs, including groups that cross between
sentences. During scoring, those associations stay fixed. A majority of
the active segments with associations must vote for each predicted column.

The forecaster identified the pool and final word on 40/40 trials using
either layer's sequence segments. It also scored 40/40 with pooling off.
This shows that the earlier context contains useful information. It does
not show that the layer learned to predict one pool from another.

The other forecast tests use the same two training orders and Layer 0
segments to predict Layer 1 columns. After 60 passes they scored 30/30
three words ahead and 30/30 six words ahead. After 20 passes the
four-word forecast scored 40/40. Each distance uses a separate memory.

## How many sentence endings can the layers predict?

This is a different test. Just before the last word, rank each possible
ending by the fraction of its recorded active columns that are predictive.
Ties and zero matches count as misses. A layer passes if it identifies
**each** ending at least four times in five attempts.

- [Three short sentences](../tests/test_data/sentence_capacity.txt):
  “small cat likes warm milk”, “small dog likes warm soup” and “small fox
  likes warm meat”. After 20 passes in order 42, Layer 0 scored 15/15
  after “warm”. Layer 1 scored 8/15. After 60 passes, Layer 1 scored
  13/15 after “likes” but only 9/15 after “warm”. The earlier score
  compares the same predictive cells with the possible endings one
  word sooner. The layer does not run a second step.
- **Add “small hen likes warm corn”**: after 20 passes in order 42,
  Layer 0 scored 0/20 with 15 ties. Layer 1 scored 9/20. This is a
  failure on this input, not a general limit of three sentences.
- [Five shared words](../tests/test_data/sentence_capacity_long.txt):
  the animal precedes “likes soft food with warm”. After 20 passes,
  Layer 0 scored 15/15 and 5/15 in orders 42 and 91. In the weaker run,
  two animals first shared a learning-cell pattern at “food”.
- [Animal and verb pairs](../tests/test_data/sentence_capacity_pairs.txt):
  the sentence ends at the place name. Neither the animal nor the verb
  alone gives the answer. Layer 0 scored 10/20 in each order. It learned
  both “hides” endings in one order and both “eats” endings in the other.

The CLI reports a different number. It scores Layer 0 before every input
except the first, including transitions across lines and passes. It ranks
**all** previously seen words or characters, not just sentence endings.
It updates the recorded columns for an input only after scoring it.

## Does pooling cause bursts?

When a newly active column has no predicted cell, it bursts. The
[bursting guide](../htm_flow/docs/TEMPORAL_POOLING_BURSTING.md) explains
why a column can keep bursting while it stays active. The following
numbers are mean fractions of Layer 1 winners that burst per word.

- **Switching pooling on.** The [delayed configuration](../configs/word_rows_2layer_delayed_temporal_pooling_text.yaml)
  applies an [override](../configs/overrides/word_rows_2layer_enable_temporal_pooling.yaml)
  after 1,000 words. On alternating cat and dog sentences, retention
  rose from 5.8% over words 901–1000 to 55% over words 1901–2000.
  Bursting averaged 1.25% in the first 100 words after the switch and
  2.58% in the last 100. The delayed configuration also changes sequence
  memory. Use the same configuration with pooling off for a control.
- **Extended training.** An earlier implementation let pooling overwrite
  sequence segments. On three short sentences we stopped one type of
  pooling update after 20 passes and continued to 60. Stopping only
  proximal updates left about 81% bursting. Stopping only distal writes
  reduced it to about 1%. With sequence segments protected and smaller
  proximal increases after some misses, both updates run and bursting
  averages 3.6% over the next 75 words in order 42.
- **Lower-layer context.** In the eleven-word test, order 91 gave 99.5%
  bursting with pooling on and 100% with it off. Changing Layer 0 from
  three distal segments of twelve synapses per cell to four of nine
  kept the same 36 synapses. Layer 1 bursting fell to 2.9% in order 91
  and measured 2.5% in order 42. This fixed sustained bursting in these
  runs, not prediction of the next phrase.

## Reproduce the results on the current working tree

Run from the `chat_htm` root with a configured build directory.
The [integration tests](../tests/integration/test_text_htm.cpp) print
the results for each training order.

```bash
cmake --build build --target chat_htm_tests

# Direct prediction with pooling on and off. No separate forecaster runs.
./build/chat_htm_tests --gtest_also_run_disabled_tests \
  --gtest_filter='*RecognisesBothPhrases*:*DirectPoolPredictionDiagnosis'

# Learned short pools, controls and the interleaved return.
./build/chat_htm_tests --gtest_also_run_disabled_tests \
  --gtest_filter='*LearnsDisjointSuffix*:*DisjointSuffixControls:*InterleavedSuffixDiagnosis'

# Distinct references and retention after extended training.
./build/chat_htm_tests --gtest_filter='*SeparatesShortSuffixPools*:*RetainsShortSuffixForecast*:*PredictsCarriedSuffix*'
./build/chat_htm_tests --gtest_also_run_disabled_tests \
  --gtest_filter='*ShortSuffixSupportDiagnosis'

# Known recognition failure on shuffle 73 at 20 passes.
./build/chat_htm_tests --gtest_also_run_disabled_tests \
  --gtest_filter='*DisjointGeneralisationDiagnosis'

# Bursting after enabling pooling and after longer training.
./build/chat_htm_tests --gtest_filter='*DelayedProfilePools*:*ExtendedPoolingKeeps*'

# Separate forecaster and pooling-off comparison.
./build/chat_htm_tests --gtest_also_run_disabled_tests --gtest_filter='*Forecasts*:*PoolForecastControls'

# Next-word checks for the three familiar sentences.
./build/chat_htm_tests --gtest_filter='*LayerZeroKeeps*:*ExtendedPoolingKeeps*:*RemembersAnimal*'

# More sentences, training lengths and orders.
./build/chat_htm_tests --gtest_also_run_disabled_tests \
  --gtest_filter='*ThreeSentenceDiagnosis:*LongerSentenceDiagnosis:*ShortSentenceCapacity*'
```

The enabled prediction tests check each ending, immediate winner
coverage, recognition and a 10% burst limit. The separate order 17
collision test requires full recognition and reports prediction accuracy. Several optional diagnostics only report accuracy. Check
the individual counts even when a diagnostic passes.
