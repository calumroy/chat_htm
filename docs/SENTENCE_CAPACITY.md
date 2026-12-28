# How many sentence endings can the network learn?

Layer 0 learned three short sentences in a continuous stream. It missed all
20 endings when we added a fourth. This is a result for this dataset and
configuration, not a general limit of three sentences.

## Three-sentence results

The first three [sentences](../tests/test_data/sentence_capacity.txt) are:

- small cat likes warm milk
- small dog likes warm soup
- small fox likes warm meat

After 20 passes (network seed 123, shuffle seed 42), Layer 0 scored 15/15
after “warm”, up from 0/15 with the previous allocation rule. No two animals
shared a learning pattern at “likes” or “warm”. Two columns still burst at
“likes”. Layer 0 also scored 15/15 after 60 passes and in the second shuffle.

Layer 1 now keeps its two-word prediction after extended training:

- After 20 passes, pooling raised the score after “likes” from 5/15 to
  12/15 but reduced the score after “warm” from 10/15 to 8/15.
- After 60 passes with pooling, the scores were 13/15 and 9/15. The previous
  rule scored 0/15 and 3/15. Carrying the winners at “likes” forward instead
  of using the prediction scored 0/15.
- The pooled suffix is a different test. Immediately after the animal,
  Layer 1 identified the right suffix only 2/15 times after 20 passes,
  down from 8/15. After 60 passes it scored 1/15. Once the words arrived,
  their repeated winners identified the suffix 15/15 times in both runs.
  All three reference pools were nonempty.

The layer can distinguish these suffixes after seeing them. It cannot yet
predict the whole pool reliably. Ranking three known endings does not show
that the network can generate the next two words in order.

## Harder sentences

We compared the old and new allocators at the same size, with 20 passes
and two training orders (42 and 91). The evaluation order stayed fixed.

- [Five shared words](../tests/test_data/sentence_capacity_long.txt):
  “small cat likes soft food with warm milk”. Layer 0 improved from 1/30
  to 20/30. It scored 15/15 in one order and 5/15 in the other. In the
  weaker run the first shared learning pattern appeared at “food”.
  With the updated pooler, Layer 1 scored 13/15 and 12/15 just before the
  ending, but only 4/15 and 0/15 two words ahead.
- [Animal and verb pairs](../tests/test_data/sentence_capacity_pairs.txt):
  neither “cat” nor “eats” alone identifies the ending. Layer 0 improved
  from 0/40 to 20/40. It learned both “hides” endings in one order and
  both “eats” endings in the other. Layer 1 scored 8/20 and 12/20.
- Four short sentences (order 42): Layer 0 scored 0/20 with either rule.
  With the new rule, all 20 attempts tied despite no bursts at “likes”
  or “warm”. Layer 1 scored 6/20 and 25.8% of its winners burst on average.

## What changed

- The test shuffles lines and joins them with spaces. The network receives
  words only. The test uses sentence positions to measure predictions.
- After a burst, the allocator still prefers a matching segment or an unused
  cell. Otherwise it tries to learn a related history on a free segment of
  a cell that already recognises the preceding columns. This is the default.
- `sequence_memory.unique_sequence_targets` starts with empty distal segments
  and lets each target cell count only once per segment. Both sequence memory
  and temporal pooling use this rule. Layer 0 requires three distinct targets
  (`activation_threshold: 2`), not eight votes from repeated connections.
- `sequence_memory.use_learning_context` uses learning cells for prediction
  and segment matching. A burst still activates every cell, but only the
  selected learning cell supplies context.
- Layer 0 loses permanence more slowly on alternatives that did not occur.
  Layer 1 requires nine distinct targets and learns new proximal inputs more
  slowly. The number of columns, cells and segments has not increased.
- The [temporal pooler](../htm_flow/docs/TEMPORAL_POOLER.md) no longer
  changes segments claimed by sequence memory. A predicted column that loses
  learns at half rate unless it had a new predicted win on the preceding step.

## Run the experiments

Run from the project root. The Layer 0 regression and the stricter two-layer
test run by default. The latter still fails on bursts and Layer 1 predictions.

```bash
cmake --build build --target chat_htm_tests
./build/chat_htm_tests --gtest_filter=TextHTMIntegration.LayerZeroKeepsAnimalContextsSeparate
./build/chat_htm_tests --gtest_filter='*ExtendedPooling*:*DelayedProfilePools*'
./build/chat_htm_tests --gtest_filter=TextHTMIntegration.RemembersAnimalAcrossTwoSharedWords

# Compare the three sentences with the control.
./build/chat_htm_tests --gtest_also_run_disabled_tests \
  --gtest_filter='*ThreeSentenceDiagnosis:*LongerSentenceDiagnosis'

# Test more sentences and a second seed.
./build/chat_htm_tests --gtest_also_run_disabled_tests \
  --gtest_filter='TextHTMIntegration.DISABLED_ShortSentenceCapacity*'
```

Each trial starts a fresh [two-layer network](../configs/word_rows_2layer_text.yaml).
It trains on the first 2, 3, 4, 6 or 8 sentences in shuffled order for 20 passes.
The two smallest sets also run with 60 passes and, separately, a different shuffle.
The control uses 2, 3 and 4 sentences for 20 passes.

## Read the scores

The experiment records each ending's winning columns on the last training
pass. Before the final word, it ranks the endings by the fraction of their recorded
columns predicted. A tie for first place or no match counts as a miss.
Learning continues during the five scoring passes. The recorded sets stay fixed.

`pooled suffix after animal` scores predictions before the remaining words.
`observed suffix` uses columns that actually won at least twice in those
words. Both compare against the same reference pools from training.
`carried winners` ranks endings using current winners instead of predictions
two words before the end. `mean burst fraction` includes every scored word.

Read scores in file order. `4 5` means four correct predictions for “milk”
and five for “soup”. A layer scores `learned` only if **every** ending scores
at least 4 out of 5. GoogleTest reports whether the experiment ran.

For three sentences, `patterns` counts distinct winner sets across appearances.
`predicted` counts winning columns predicted one step earlier, divided by
all winning columns across those appearances. `bursts` counts recorded bursts.

## CLI accuracy

The CLI skips only the first input. It scores transitions across line
breaks and between passes.
It uses Layer 0 and ranks all previously seen
words or characters, not just the possible endings.

Before reading the next input, the CLI picks the unique best match using
the same fraction as the experiment. It compares that choice with the actual
input, then updates that input's recorded columns. Unseen inputs, ties and
empty predictions count as misses. The CLI and experiment therefore share
a scoring rule but answer different questions.
