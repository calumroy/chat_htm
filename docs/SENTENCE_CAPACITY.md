# What the sentence tests measure

See [layer 2 forecast scores](POOL_SCORES.md) for the paired experiment.

Read the [cell and segment trace](CONTEXT_TRACE.md) for the two training orders.

Before the local pooling experiment the chat build used [htm_flow at 0a611a4](https://github.com/calumroy/htm_flow/commit/0a611a424b033ebe0bb4e55a04879eec5985a82d).
Both layers use Taskflow, spatial learning and inhibition. Only the upper layer uses temporal pooling.
The earlier results at `bf87bab` used different learning rules and settings.

## Local pooling results

The [two-layer profile](LAYER_SIZING.md) uses the
[local rule](https://github.com/calumroy/htm_flow/blob/e9283dd88d8ee541d14a198a9e0d3d93a8044b9a/docs/LOCAL_POOLING.md).
Check recognition before interpreting the forecast. A pool is recognised
only when its repeated winners match the correct frozen reference with
a unique highest score. An empty pool or a tie counts as a miss.

| 120 passes | Previous | Local |
|---|---:|---:|
| Empty ending pools | 35/40 | 0/40 |
| Correct ending recognition | 5/40 | 34/40 |
| Correct early forecasts | 0/40 | 19/40 |
| Next winner hits | 458/480 | 400/480 |
| Extra predictions at the next step | 22 | 75 |

Order 5 recognised 20/20 endings and forecast 13. Order 31 recognised
14/20 and forecast six. The latter burst on 29.5% of winning columns.
The aggregate score hides an ending that never received a correct
forecast in order 31. Both tests still fail the original requirements.

At 20 passes the longer endings had 20/40 correct recognitions and no
correct early forecasts. The generated binary streams also lost recognition.
Keep the sizing cleanup separate from any decision to adopt the learning
rule. No universal size or training duration follows from these tests.

## Earlier full network results

Train for 120 passes with seed 123 and orders 5 and 31. Combine the
counts from 20 trials per order. The last column measures whether the
network predicted the ending before receiving its first word.

| Engine | Next input precision | Next input recall | Correct endings |
|---|---:|---:|---:|
| Execution fixes, 0a611a4 | 458/480 | 458/480 | 0/40 |
| Skip allocation without prior learning cells, e137ede | 389/428 | 389/480 | 0/40 |
| Same change with shuffled potential ranks | 426/493 | 426/480 | 2/40 |

The first two builds each passed 39 of 51 enabled chat tests. The
allocation change prevented empty segments from displacing context,
but recall fell in both orders. Keep the earlier engine pinned until
we understand why. Shuffling helped on one order only. Leave it off.

The [generated input tests](https://github.com/calumroy/htm_flow/blob/experiment/short-sentence-capacity/docs/FULL_STREAMS.md)
measure predicted columns throughout the stream. The table above scores
next-input predictions only at the split before “and”.
A high score on that shared word can hide failure at a branch.

Read the [previous results and failure traces](TEMPORAL_POOLING_INVESTIGATION.md)
and the [remaining work and constitution review](TEMPORAL_POOLING_FIX_PLAN.md).
The tests measure recall of familiar alternatives. They do not establish
general language prediction or a maximum number of sentences the network can learn.

## What the network receives

The [short fixture](../tests/test_data/sentence_capacity_short_suffix.txt)
contains four sentences.

```text
small cat eats fresh food near home and finds milk
small dog eats fresh food near town and finds soup
small cat hides fresh food near camp and finds meat
small dog hides fresh food near farm and finds corn
```

The [test harness](../tests/integration/test_text_htm.cpp) shuffles the lines
each pass and joins them with spaces. The network learns one word at a time.
No labels, boundaries, blank inputs or resets mark a sentence. Layer 0 gets
a [word SDR](../src/encoders/word_row_encoder.hpp). Layer 1 gets Layer 0's
active cells. Both learn sequences. The [text profile](../configs/word_rows_2layer_text.yaml)
enables temporal pooling on Layer 1 from the start.

The original suffix adds “then” after “and”. The longer version adds
“then soon”. The mixed fixture combines both lengths. The shared-place
fixture replaces all four places with “home”, forcing the layer to use earlier
history to distinguish the endings. A unique place alone can identify an
ending in the other fixtures.

## Scoring

Each run starts from a new network. Default layer seeds are 123 and 124.
Each training shuffle has its own seed. Only the scoring order generator
restarts at seed 43. Five further passes give 20 trials with learning still on.

| Measurement | What counts |
|---|---|
| Reference pool | Columns winning at least twice within a phrase on the last training pass. Freeze separate references for each prefix and suffix. |
| Recognition | After the phrase, match its repeated winners to the frozen references. |
| Forecast | Immediately after word seven, before “and”, match Layer 1 predictive columns to the suffix references. |
| Next-input recall | Fraction of the actual winners for “and” predicted at the split. |
| Next-input precision | Fraction of the predictions at the split that win on “and”. Even a correct later prediction can be early. |
| Burst fraction | Average fraction of winning columns bursting per word over the whole scoring stream. Count new and continuing bursts separately. |

The match score is twice the intersection size divided by the sum of the
two set sizes. Empty sets, zero scores and ties fail. Even perfect ranking
can conceal missed targets and extra predictions. Check the raw counts.
The test reconstructs segment support from connections saved before the
cue step. A segment previously touched by pooling counts as sequence memory
once sequence memory claims it.

The strict short tests require full recognition, at least 4/5 forecasts for
**each** ending, at least 16/20 from pooling alone, an advantage over copying
current columns and over sequence-only predictions, at least 90% next-input
recall and at most 10% bursting. They also check for repeated winners across
the final two words and a difference from a fixed spatial control.
There is no precision threshold. Some diagnostics only report forecast scores.

## Controls and other tests

- Run the same inputs with pooling disabled and enabled. The fixed spatial control has zero proximal learning and sees
  the same lower-layer outputs. It answers a different question about
  incidental overlap from inhibition.
- The three-animal tests check shorter sequences and transitions in both
  layers. Their scores use different cues and denominators.
- The CLI decodes Layer 0 predictions from previously observed tokens.
  The separate [forecast diagnostic](../htm_flow/tools/diagnostics/pool_forecaster.hpp)
  learns a mapping with a caller-supplied horizon. Neither result is
  evidence of native Layer 1 pooling. The direct tests use neither readout
  for scoring.

## Reproduction

From the repository root with the submodules initialised and CMake configured,
run the enabled suite, then the optional controls. Inspect each printed score.

```bash
cmake --build build --target chat_htm_tests
./build/chat_htm_tests
./build/chat_htm_tests --gtest_also_run_disabled_tests \
  --gtest_filter='*DisjointSuffixControls:*DirectSharedPlaceDiagnosis:*MixedSuffixDiagnosis'
./build/chat_htm_tests --gtest_also_run_disabled_tests \
  --gtest_filter='*DisjointGeneralisationDiagnosis:*ShortSuffixCollisionDiagnosis:*ShortSuffixSupportDiagnosis'
```

The enabled `RetainsShortSuffixCuesAfter120Passes` runs order 5.
The following diagnostic retains the same strict assertions for order 31
and failed on the earlier engine. Both runs compare cue masks on passes 60 and 120.
Ending IDs 0 to 3 correspond to milk, soup, meat and corn in file order.

```bash
./build/chat_htm_tests --gtest_also_run_disabled_tests \
  --gtest_filter='*RetainsShortSuffixCuesAfter120Passes:*ExtendedShortSuffixCueDiagnosis'
```

For the engine, see the [pooling rules](../htm_flow/docs/TEMPORAL_POOLER.md),
[burst guide](../htm_flow/docs/TEMPORAL_POOLING_BURSTING.md) and
[continuous replay tests](../htm_flow/test/integration/test_temporal_pooling_replay.cpp).
