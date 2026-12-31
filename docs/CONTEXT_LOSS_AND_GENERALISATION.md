# Context loss, false predictions and generalisation

Measured on chat_htm `22a4db9` with htm_flow `bf87bab`. `main` means
chat_htm `a2167be` with htm_flow `c90a49e` and the config from that commit.
No engine code, config or existing test was changed.

## Answer

1. **The branch does not generalise.** On new sentences it forecasts
   198 of 3200 endings. `main` forecasts 523 of 3200. With 8 or 16
   sentences the branch gets 2 of 2400 and Layer 1 bursts on 99.7% of wins.
2. **The seven-of-nine matches are lost in Layer 1, in two steps.** Pooling
   swaps a winning column on a shared word, which changes later cells. A
   replacement guard then stops the affected cells learning the new context.
3. **Most false next-word predictions come from pooling segments** that fire
   one or more words early.
4. **About 56% of the new engine code is tuned or special-cased**
   (219 of 393 lines, an estimate).

## How the scores work

- **Forecast:** after the cue, the predicted columns match the correct
  ending better than any other ending. Chance is about 1 in N sentences.
- **Next word:** Layer 0 predicts the correct word, counted only where the
  sentence so far determines it.
- **L1 burst:** share of Layer 1 wins that no cell predicted.
- **Held-out data:** `tools/diagnostics/make_heldout.py` draws new words.
  "Crossed" files copy the shape of the fixtures. "Unrelated" files do not.
  Five draws, two shuffles, 20 passes. Word lists, shapes and network sizes
  were fixed before any score was read.
- **Not measured:** other layer seeds. All runs use seed 123.

## Held-out results

| Data | Forecast, main | Forecast, branch | Next word, main | Next word, branch | L1 burst, main | L1 burst, branch |
|---|---:|---:|---:|---:|---:|---:|
| Crossed, 4 sentences, 10 words | 47/200 | 43/200 | 814/1400 | 1170/1400 | 0.27 | 0.04 |
| Unrelated, 4 sentences, 10 words | 118/200 | 113/200 | 1323/1740 | 1513/1740 | 0.31 | 0.22 |
| Crossed, 4 sentences, 20 words | 56/200 | 38/200 | 2641/3400 | 2807/3400 | 0.21 | 0.43 |
| Unrelated, 4 sentences, 20 words | 82/200 | 2/200 | 1938/3800 | 1606/3800 | 0.35 | 1.00 |
| Crossed, 8 sentences | 52/400 | 0/400 | 1593/2800 | 1475/2800 | 0.29 | 1.00 |
| Unrelated, 8 sentences | 76/400 | 1/400 | 2025/3540 | 1296/3540 | 0.37 | 1.00 |
| Crossed, 16 sentences | 27/800 | 1/800 | 2946/5600 | 2782/5600 | 0.29 | 0.99 |
| Unrelated, 16 sentences | 65/800 | 0/800 | 1731/6970 | 1038/6970 | 0.30 | 1.00 |

The branch never beats `main` on the forecast. It is better at next-word
prediction on three of the four 4-sentence sets, and worse on every set of
8 or 16 sentences.

More training does not fix it. At 80 passes, crossed 8-sentence files still
score 0 of 120 with L1 burst 0.99.

A larger network does not fix it (three draws, one shuffle, 8 sentences):

| Network | Forecast, main | Forecast, branch | L1 burst, main | L1 burst, branch |
|---|---:|---:|---:|---:|
| 800 Layer 1 columns | 34/240 | 3/240 | 0.34 | 0.97 |
| 8 cells per column | 26/240 | 0/240 | 0.33 | 0.99 |
| Third layer | 23/240 | 4/240 | 0.16 | 0.75 |
| 10 letter rows | 23/240 | 0/240 | 0.24 | 1.00 |

On `natural_n8.txt` (words of 1 to 10 letters) `main` scores 19 of 80 and
the branch 0 of 80.

### Cause of the collapse

It needs two changes together. Each was reverted alone on the same 9 files
(8 sentences, and 4 unrelated sentences of 20 words):

| Reverted | Crossed 8 burst | Unrelated 8 burst | Unrelated 20 words burst |
|---|---:|---:|---:|
| Nothing | 1.00 | 1.00 | 1.00 |
| `use_learning_context` | 0.33 | 0.63 | 0.63 |
| Layer 1 segment values | 0.56 | 0.67 | 0.65 |
| Pooling | 1.00 | 1.00 | 1.00 |

`use_learning_context` hides all but one cell of a bursting column. Older
segments that point at the hidden cells cannot match, so the next column
also bursts and picks another cell. The 9-of-10 match rule leaves one miss of
slack, so the chain does not recover.

## Seven-of-nine matches

Shuffle 31, 120 passes. The baseline reproduces: 11 of 20 forecasts.

1. **The input is stable.** Layer 0 cells do not change after pass 60.
2. **A Layer 1 column swaps.** On "near", column 46 replaces column 71 from
   step 3196. In 259 repeat visits after pass 60, 39 change. In 25 of those
   39 the first change is a swapped column.
3. **Pooling causes the swap.** `prev_predict_proximal_scale` strengthens
   the current input on columns that were predicted but lost. Set to 0, the
   swaps fall from 29 to 0. With `active_predict_proximal_scale` at 0
   instead, 20 remain.
4. **The cells of the next word change.** Cell 74.2 held two correct "farm"
   segments. At step 3237 one fell from 9 hits to 7. At step 3817 the other
   fell from 9 to 5. Their synapses were still strong. All 57 missing targets
   belong to columns that won with a different cell.
   The step 3237 change follows the column swap. The first cause of the
   step 3817 change, where six columns burst, is not traced.
5. **The guard blocks repair.** `update_distal` refuses to replace a slot
   that has fired and has more than eight reinforced synapses, however old it
   is. It blocked 6398 of 9016 attempts (71%) to learn a new context.

## False predictions

A prediction counts as true if the column wins on the next word. Counts
start at pass 60 for shuffle 31 and pass 15 for the held-out files.

| File | Pooling segments true | Sequence segments true |
|---|---:|---:|
| Shuffle 31 | 2775/28598 (10%) | 25362/30302 (84%) |
| Crossed draw 0 | 589/4586 (13%) | 3921/4473 (88%) |
| Crossed draw 1 | 261/5946 (4%) | 4455/5817 (77%) |
| Crossed draw 2 | 268/3959 (7%) | 3994/4841 (83%) |
| Unrelated draw 0 | 234/3366 (7%) | 3463/4439 (78%) |
| Unrelated draw 1 | 220/2913 (8%) | 3419/4195 (82%) |

On shuffle 31, 82% of the pooling predictions were for a column that won
later, not next. They are not noise. They answer a different question.

## Proposed fixes

None changes an activation threshold. The first two were tried in
`tools/diagnostics/prototype_engine.patch`. It is evidence, not a patch to merge.

**A. One replacement rule for every slot.** Replace the slot with the oldest
last use, where use is creation, sequence match or firing. Remove the permanent
guard. General because it has no constant and does not look at history shape.

**B. Match on every active cell of a burst, predict from the learning cell.**
This is standard temporal memory matching. It keeps the reason for
`use_learning_context`, which is to stop a burst predicting every context.

**C. Keep pooling expectation separate from next-word prediction.** Give
each its own output. Score and burst on sequence segments only. General
because segment ownership is already recorded. Reading sequence segments alone
raises precision from 48% to 84% on shuffle 31 and loses 10% of the true
predictions. Using it inside the layer is untested.

| Data | Main | Branch | A | B | A and B |
|---|---:|---:|---:|---:|---:|
| Shuffle 31, 120 passes | 7/20 | 11/20 | 20/20 | 20/20 | 20/20 |
| Crossed 4 | 47/200 | 43/200 | 41/200 | 55/200 | 53/200 |
| Unrelated 4 | 118/200 | 113/200 | 124/200 | 118/200 | 113/200 |
| Crossed 4, 20 words | 56/200 | 38/200 | 55/200 | 48/200 | 50/200 |
| Unrelated 4, 20 words | 82/200 | 2/200 | 2/200 | 80/200 | 122/200 |
| Crossed 8 | 52/400 | 0/400 | 28/400 | 52/400 | 52/400 |
| Unrelated 8 | 76/400 | 1/400 | 0/400 | 79/400 | 107/400 |
| Natural 8 | 19/80 | 0/80 | 28/80 | 23/80 | 28/80 |
| 800 columns, 8 sentences | 34/240 | 3/240 | 10/240 | 47/240 | 66/240 |
| 8 cells, 8 sentences | 26/240 | 0/240 | 9/240 | 39/240 | 53/240 |
| Third layer, 8 sentences | 23/240 | 4/240 | 12/240 | 4/240 | 7/240 |

Limits:

- A and B together bring the forecast back to about `main`, or somewhat above.
  8-sentence scores are still 13% to 35%, and 3% with a third layer.
- A alone does not stop the collapse on unrelated sentences.
- B lowers the shared-place fixture from 34 of 40 to 15 of 40 (with A), and
  next-word accuracy on crossed 4 from 84% to 74%. It fails 10 of 51 chat
  tests, including `LayerZeroKeepsAnimalContextsSeparate`.
- A fails `KeepsSimilarShortSuffixPoolsDistinct` and three engine unit tests.
  Two of those assert the guard and slot placement that A removes.
- The third layer does not work on any variant.

**Rejected: set `prev_predict_proximal_scale` to 0.** It fixes shuffle 31
(20 of 20) but not new data: 36 of 200 on crossed 4, against 43 without it.
Almost any disturbance fixes shuffle 31, so that case alone proves nothing.

## Audit of changes from main

(a) general mechanism or bug fix, (b) tuned value, (c) rule shaped by the
current examples. "Fails" means it does not hold on new data, a larger network
or longer input.

| Change | Class | Lines | Holds on new data? |
|---|---|---:|---|
| Distinct synapse targets, empty start | a | 41 | Not isolated |
| Pooling cannot overwrite sequence segments | a | 30 | Not isolated |
| Empty slot first, last-use check | a | 21 | Partial. The last-use check covers one case only |
| Related cell for a new segment | a | 33 | **Fails.** No flag. Breaks an engine test |
| `use_learning_context` | a | 3 | **Fails** at 8 sentences and 20 words |
| Permanent guard on reinforced slots | a | 8 | **Fails.** Blocks 71% of new contexts |
| Wiring, accessors, config loading | a | 38 | Not applicable |
| Half credit (0.5) for unconfirmed predictions | b | 7 | Not isolated |
| Learn the previous input (`learn_disjoint_inputs`) | c | 119 | **Fails.** Adds 22 of 800 |
| First continuation | c | 26 | **Fails**, same flag |
| Repeat context, `joined`, `interleaved` | c | 50 | **Fails.** Adds 4 of 800 |
| Partial related cell when one cell is full | c | 9 | Not isolated |
| Slot placement for consecutive wins | c | 8 | Not isolated |
| Layer 0: 4 segments of 9, threshold 2, decay 0.005 | b | config | Comment ties it to three-letter words |
| Layer 1: 12 segments of 10, thresholds 8, new synapse 0.3 | b | config | **Fails** with learning context |
| `prev_predict_proximal_scale` 0.5 to 0.1 | b | config | Not isolated |
| Token decoder, score before the word arrives | a | chat | Yes. Evaluation only |

**Estimate.** (c) is 212 lines and (b) is 7, so 219 of 393 (56%). I counted
added lines of engine code, without comments, blanks or lone braces, and
classed each by the rule it serves. The class is a judgement. Counting the
guard and the related cell as (c) gives 66%.

**What the counts mean in practice.** Turning off the two pooling flags:

| Flags | Three fixtures | Held-out, 4 sentences |
|---|---:|---:|
| Both on | 114/120 | 196/800 |
| `learn_disjoint_inputs` off | 74/120 | 174/800 |
| Both off | 0/120 | 170/800 |
| `main` | 35/120 | 303/800 |

The flags carry the whole fixture score and add 26 of 800 on new data.

I found no fixture word, sentence or column number in the engine. The fit
is in the conditions: exact gaps of two to five steps, "more than two repeated
pairs", and "two candidates".

## Test status

- Chat tests: 51 of 51 enabled tests pass. `ExtendedShortSuffixCueDiagnosis`,
  which is disabled, fails as documented.
- Engine tests: 156 of 160 pass. The existing docs report 46 selected tests.
- Three failures also fail on `main` (128 of 132):
  `repeating_sequence_temporally_pools` and case 1 of Suites 1 and 2.
- One failure is new:
  `Suite3.test_temporalDiff_shared_element_produces_intermediate_similarity`
  scores 0 against 0.10. It starts at `ec8f567`. The related-cell choice causes
  it. It has no flag, so it also changes existing configs.
- `Suite4.test_tempDiffPooled_transition_can_become_pooled` passes because
  `e4a7ccc` changed its setup. It now sets `temp_prev_predict_proximal_scale`
  to 1.0. The version from `main` still fails on the branch engine (0.203 and
  0.286 against 0.30). The limits were kept and new checks were added, but the
  docs do not mention the change.

## Repeat the measurements

```bash
cmake -S . -B build -DCHAT_HTM_BUILD_TOOLS=ON && cmake --build build -j
python3 tools/diagnostics/make_heldout.py /tmp/held
python3 tools/diagnostics/sweep.py --held /tmp/held --engine branch=build/stream_eval
build/stream_trace --file tests/test_data/sentence_capacity_short_suffix.txt \
  --config configs/word_rows_2layer_text.yaml --out /tmp/o31.txt --passes 120 --order 31
python3 tools/diagnostics/analyse_trace.py /tmp/o31.txt false 60
```

For the prototypes, apply the patch to a copy of `htm_flow`. Set `X_LRU=1`
for A, `X_BURSTMATCH=1` for B, and `X_COUNT=1` to count blocked updates. With
no variable set, shuffle 31 scores match the unpatched engine.
