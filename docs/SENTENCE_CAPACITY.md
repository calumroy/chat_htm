# What the sentence tests measure

The linked results describe the earlier engine at `bf87bab`. The replacement
uses observed persistence and a different text profile. The sentence scores
have not been remeasured.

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
