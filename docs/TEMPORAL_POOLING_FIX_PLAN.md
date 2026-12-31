# Temporal pooling: investigation and fix plan

Baseline: chat_htm `dcbd2eb`, htm_flow `b1f8e4f`, branch
`experiment/short-sentence-capacity`.

## Retaining a predicted pair through unrelated wins, 31 December 2026

**Soup and corn remained distinct at every tested checkpoint up to 120
passes. Forecasts on the six 60-pass orders improved from 100/120 to
120/120. Forecasts still degrade between 60 and 120 passes even when
the layer recognises every ending.**

The comparison starts at chat_htm `ffb6abb` and htm_flow `ef0b97e`.
The previous trace identified the four “finds” connections that fell
below 0.300 in shuffle 31. The next question was which evidence was
available *before* they disconnected.

### What the cells retained

The direct test defines a suffix pool by columns that win at least
twice. The same column can contain several context cells. I compared
each learning cell on “finds” with the cell on the ending, then checked
whether the model had predicted it at the preceding place word.

| Baseline case | Repeated learning cells for soup | Repeated learning cells for corn |
|---|---|---|
| Shuffle 5, pass 20 | 72/2, 73/2, 74/3, 76/0 | 72/1, 73/1, 74/3, 76/0 |
| Shuffle 31, pass 60 | 73/2, 74/2, 76/1 | 73/2, 74/2, 76/1 |

Each entry is a zero-based column/cell pair. In shuffle 5, scoring by
column discards two differences. The model predicted both distinctive
soup cells in 5/5 trials and both distinctive corn cells in only 1/5.
The same counts held after 60 passes. A change to cell scoring alone
would still leave missing forecasts. In shuffle 31 even the cells of
the two pools were identical after extended training.

The collision diagnostic now prints predicted and repeated learning
cell masks when two nonempty frozen references match. For instance,
`72=4/4` means the cue predicted cell 2 and the suffix repeated it.
`72=0/2` means no cell fired predictively at the cue and the suffix
repeated cell 1. Only the existing column scores determine the result.

### Why requiring two correct predictions fails

At step 978 column 72 predicted its cell for “finds”. The cell won
at 979, then continued on “soup” at 980 without another prediction.
A trial requiring a fresh prediction for each win left shuffle 31 at
10/20 after 60 passes. With maintenance alone, allowing a confirmed
continuation to preserve the earlier input recovered 20/20, with 76/80 later target
columns predicted and 238/240 immediate winners covered. The burst
fraction remained 0.0025.

The [maintenance rule](../htm_flow/docs/TEMPORAL_POOLER.md#maintaining-an-earlier-input-during-a-confirmed-continuation)
requires the same cell to continue learning after a new predicted
win, an independent predicted winner, no burst and a sufficiently
large cue. The group at t−2 must be disjoint from the
two more recent groups. In this column the previous input must be denser, with more
than half its active bits still connected. Only existing connections
to the previous input receive credit. This leaves spatial decay, the
firing threshold and normal growth on new inputs unchanged.

### Where the other collision begins

In shuffle 5 at step 240, columns 72, 73 and 76 already connected
to four of five bits on “finds”. The remaining bit (501) had
permanence 0.266, 0.286 and 0.286 respectively after spatial learning.
All three columns received 0.120 of backward credit on “corn”,
taking that bit above 0.300 in all three columns together. On the next
presentation the corn pool matched the soup pool.

Preventing backward growth of missing bits when a pool already had a
repeat fixed shuffle 5 but broke shuffle 73. Restricting that change
to several simultaneous partial matches, or allowing just the strongest
candidate to grow, had the same problem. Each of the three alternatives
scored 20/20 on shuffle 5 and 15/20 on shuffle 73 at both 20 and 60
passes. All five meat forecasts failed on shuffle 73. These trials
kept the original scoring requirements.

### Which change preserved both distinctions

The [engine change](https://github.com/calumroy/htm_flow/commit/9bc2b612d2d3ec7dfcf7b44b218c691dea49c9e8)
marks a column after it maintains a confirmed pair. A gap clears the mark.
When a pair already shares a column and at least two previously marked
columns are predicted new winners with a partial majority match, the
pooler restricts backward learning on well-connected marked columns to
existing connections. Other columns can still grow. See the
[exact conditions](../htm_flow/docs/TEMPORAL_POOLER.md#preventing-several-columns-from-learning-the-same-missing-bit).

At step 240 in shuffle 5, columns 73 and 76 qualified together. The
new rule kept the extra bit disconnected on those columns. At pass 20,
soup repeated {72, 73, 74, 76} and corn repeated {72, 74}. In shuffle
73 the early partial matches lacked the same history. Limiting growth
on *every* marked column without requiring two candidates cost all five
meat forecasts again. Neither condition worked on its own.

### Results with unchanged scoring

Each run starts from scratch. Reference pools are frozen at the end of
training and scoring covers five additional passes with learning enabled.
The suite still requires a unique winning reference, at least 4/5 correct
for each ending, pooling advantage, at least 90% next-word winner recall
and at most 10% bursts. The three versions below use identical streams
and network seeds 123/124.

| Short suffix, training shuffles | Previous engine | Maintain only | Maintain and limit growth |
|---|---:|---:|---:|
| 20 passes, 42, 91, 17, 73, 5, 31, 59, 83 | 150/160 | 150/160 | 160/160 |
| 60 passes, 42, 91, 17, 73, 5, 31 | 100/120 | 110/120 | 120/120 |

The additional 20-pass checks on shuffles 29 and 67, and shuffles
42 and 91 with seeds 124/125, totalled 80/80 both before and after.
The original, longer and mixed suffixes each kept 40/40. Shared place
remained at 33/40. These are repeated examples of four familiar
sentences, so the scores do not measure general language prediction.

Correct ending selection conceals changes in the pools themselves.
The following counts use the same eight and six training orders as
above. “Outside” counts predicted columns outside both the next
word and the actual later pool.

| Training | Later pool hits before → after | Next word hits before → after | Outside before → after |
|---|---|---|---|
| 20 passes | 551/575 → 531/540 | 1,891/1,920 → 1,881/1,920 | 676 → 710 |
| 60 passes | 419/445 → 405/420 | 1,420/1,440 → 1,417/1,440 | 381 → 398 |

### What breaks beyond 60 passes

| Training passes | Forecasts in shuffle 5 | Forecasts in shuffle 31 | Combined recognition |
|---|---:|---:|---:|
| 60 | 20/20 | 20/20 | 40/40 |
| 80 | 20/20 | 16/20 | 40/40 |
| 100 | 15/20 | 8/20 | 40/40 |
| 120 | 10/20 | 5/20 | 40/40 |

At 120 passes the previous engine scored 10/40 for prediction and
20/40 for recognition. The new version scored 15/40 and 40/40.
Both runs with the new version predicted every immediate winner but
only 35/70 later pool occurrences each. The suffixes remain distinct.
Two different failures now prevent the earlier place word from
predicting them.

1. **Different cue cells in the same columns.** In shuffle 31, “farm”
   selected the same 12 columns at passes 60 and 120. Only four learning
   cells stayed the same. The original pooling segments at column 74
   (cell 2, segment 9) and column 76 (cell 1, segment 9) still matched
   ten targets each when compared with the pass 60 cue. Each matched
   only three on the pass 120 cue. Nine are required. “Camp” also kept
   all 12 columns but only four learning cells. A similar change occurred
   on both words in shuffle 5.
2. **Sequence memory took both useful slots.** In shuffle 31, “town”
   retained 11 of 12 cue cells. Sequence learning claimed the segment
   at column 72, cell 0, segment 9 at step 3803. Cell 1, segment 11
   still matched ten targets at step 4087. Sequence learning then
   claimed that slot at 4105. By step 4127 the best remaining pooling
   match in column 72 had two targets. Cell and segment numbers start at zero.

### Next investigation

- For “farm” and “camp”, trace the first cell changes backwards through
  “near” and “food”. Compare the winning sequence segments and bursts
  on either side of the switch. Test whether the new cue can be stored
  on a separate segment while the old cue remains usable.
- For “town”, replay sequence allocation at 3803 and 4105. Count the
  eligible alternatives before changing replacement policy. Check
  sequence recall as well as pooling, since protecting every fired
  segment could starve new transitions.
- Measure how many columns retain a history flag over time and introduce
  new sentences after training. This tests whether the new restriction
  blocks useful learning. Track outside predictions alongside accuracy.

### Reproduction

The two new unit tests fail on `ef0b97e` and pass on the updated engine.
All 50 enabled chat tests and 43 selected engine tests passed in groups.
The mixed-length, shared-place and disabled-learning diagnostics passed
their own checks. The build used GCC Release flags, recompiled affected
sources and one Taskflow worker per test process.

The enabled integration tests include both difficult orders at 20
and 60 passes. The optional 120-pass test preserves the same accuracy
requirements and currently fails. The direct tests can be run with
the commands below after building both repositories.

```sh
./build/chat_htm_tests --gtest_filter='*OneDistinguishingColumn:*KeepsSimilarShortSuffixPoolsDistinct'
./build/chat_htm_tests --gtest_also_run_disabled_tests \
  --gtest_filter='*ExtendedShortSuffixCueDiagnosis'
./build-engine/htm_flow_tests \
  --gtest_filter='*ConfirmedContinuationMaintains*:*LimitGrowthOnly*'
```

## Forming a missing pool and tracing lost cues, 31 December 2026

Compared with chat_htm `a0b203f` and htm_flow `3a28353`, the short
fixture gained all five soup forecasts in shuffle 73 at 20 training
passes. The remaining misses have two different causes. A pool can
be identical to another ending's pool, or a distinct pool can lack a
prediction from the current cue.

### Why shuffle 73 had no soup pool

At step 280 (pass 7), all twelve soup winners had correct predictions.
Seven connected to every active input in their receptive fields.
Yet only 34 of 60 active “finds” inputs were connected on the previous
winners. The usual rule requires more than 48, the number of potential
soup inputs across those fields. No column repeated from “finds” to
“soup”, so the layer could not learn a forecast for that pool.

The [proximal rule](../htm_flow/docs/TEMPORAL_POOLER.md#learning-a-shared-winner-from-disjoint-groups)
now allows a first shared winner when there are no returns or carryovers,
the previous input is denser and more than half connected, every current
learning column was predicted and a majority connect to their entire
active input. The existing rule still applies once columns repeat.
The extra credit requires `learn_disjoint_inputs`. The firing threshold,
inhibition, training stream and scoring are unchanged.

Correct predictions alone were insufficient evidence. At steps 90,
100 and 110 in shuffle 17 the winners were predicted, but none had
all current inputs connected. The earlier relaxed comparison allowed
soup and corn to merge. The new check rejects those updates.

### What the additional shuffles reveal

- **Shuffle 5** shows an actual collapse. At pass 5 soup repeated
  {72, 73, 74, 76} and corn repeated {74}. On pass 6 soup lost 72.
  At pass 7 both repeated {72, 73, 74, 76}. The “finds” patterns
  share four of five inputs. Their fifth bits are 503 for soup and
  501 for corn. On pass 20 all four columns connect to the four
  common inputs. They win for both versions of “finds” and both
  final words, even though the complete final winner sets differ.
  The scorer saw 77/80 target columns but could distinguish only
  10/20 endings. Two identical references always tie.
- **Shuffle 31 at 20 passes on the previous version** preserves the distinction. Soup adds column 72 to
  corn's {73, 74, 76}. The first two soup forecasts missed 72 and
  favoured corn. The next three included 72 and were correct.

### Why shuffle 91 missed the first soup cue

Steps 487 and 807 had the same twelve learning cells after “town”.
At step 490 the layer stored ten of those cells on each of two
segments. The following writes replaced both before either fired.

| Column | Cell | Segment | Replacement step | Input | Other unused slots on that cell |
|---|---:|---:|---:|---|---:|
| 74 | 2 | 8 | 509 | “finds” before meat | 3 |
| 76 | 1 | 7 | 549 | “finds” before soup | 4 |

The allocator uses the oldest firing time. A new segment and a free
slot both have time −1. The first eligible slot with that time wins the tie.
The common
cue at step 787 still had ten matching targets on both columns.
At step 807 four cells changed within the same winning columns.
The best surviving matches had seven targets, below the nine needed.
The layer learned the variant again at 810. Both columns had ten
matching targets when it returned at 887.

Preferring free slots in every such tie recovered the missed forecast
in shuffle 91 but reduced shuffles 17 and 73 to 15/20 each and shared
place shuffle 42 to 15/20. Reserving a high empty slot just for the
first continuation without a fresh prediction left shuffle 91 at
19/20. Neither change was adopted.

Instead, when the column wins on consecutive inputs, an unmatched
write uses the last unused, unclaimed slot if available. This includes
a consecutive win with a fresh prediction. Ordinary writes still take
the first slot in a tie. No slots are permanently reserved. Matching
updates, sequence ownership and the policy at capacity are unchanged.
This applies only with disjoint learning enabled. At step 807 the two
surviving segments now match 10/10 targets each. Shuffle 31 also
recovers both missed forecasts at 20 passes.

### Paired results

All runs used network seeds 123/124, training order as shown and
evaluation shuffle 43. Each run starts from scratch. The four references
are frozen before five more passes with learning enabled. Each correct
ending must beat all three alternatives. The four additional orders
were first tested during this investigation and are now known cases.

| Training shuffle | 20 passes before | 20 passes after | 60 passes before | 60 passes after |
|---|---:|---:|---:|---:|
| 42 | 20 | 20 | 20 | 20 |
| 91 | 19 | 20 | 20 | 20 |
| 17 | 20 | 20 | 20 | 20 |
| 73 | 15 | 20 | 20 | 20 |
| Original four | 74/80 | 80/80 | 80/80 | 80/80 |
| 5 | 10 | 10 | 10 | 10 |
| 31 | 18 | 20 | 10 | 10 |
| 59 | 20 | 20 | — | — |
| 83 | 20 | 20 | — | — |

Across the eight 20-pass orders the score rose from 142/160 to 150/160.
The original four at 20 passes covered 267/275 later pool columns,
up from 250/260. Predictions outside the next word and the later pool
fell from 369 to 350. At 60 passes coverage fell from 295/300 to
280/290 and outside predictions rose from 271 to 278. For example,
shuffle 91 still chose corn correctly but missed column 74 on all
five corn cues. Shuffle 5 also lost individual hits at 20 passes
(77/80 to 68/80). The original, longer and mixed fixtures each kept
40/40 at 20 passes. Shared place remained at 33/40.

### Where extended training still fails

In shuffle 31 the pools were identical on pass 5, distinct on passes
6–25 and identical again from 26 through 60. Column 72 continued to
win on “soup” but stopped winning on “finds”. Both references became
{73, 74, 76}. The loss happens before the distal prediction is scored.

The four shared “finds” inputs are 119, 304, 610 and 706. From the
end of step 979 to the start of 1039, column 72 won 23 times with
those bits inactive. Each win cost 0.010. Four weaker updates on
“finds” restored 0.006 each. Net loss per bit was 0.206.

| Step | Event | Permanence range after update |
|---|---|---|
| 979 | Last successful “finds” before soup | 0.450–0.454 |
| 1025 | “food” in the milk sentence | 0.304–0.308 |
| 1026 | “near” disconnects all four inputs | 0.294–0.298 |
| 1038 | “and” before the next soup example | 0.244–0.248 |
| 1039 | “finds” loses inhibition despite a prediction | 0.250–0.254 |

### Slower decay helps briefly, then hurts forecasts

A separate run reduced both Layer 1 spatial decrements from 0.010
to 0.008. The short fixture in shuffles 5 and 31 rose to 40/40 at
20 passes. At 60 passes the same orders scored only 15/40, down from
20/40 with the normal settings. In shuffle 5 the two pools stayed
distinct, but the layer predicted only 29/80 target columns and
missed all ten meat and corn forecasts. In 31 the same two
pools still merged and only milk was predicted correctly.
Across all eight 20-pass shuffles the lower decrements scored 160/160,
but the original four at 60 passes fell from 80/80 to 67/80 and the
shared-place fixture at 20 passes fell from 33/40 to 30/40. The profile
retains both original decrements.

### Next investigation

Test whether correctly predicting both wins of a repeated column
can preserve the earlier input through intervening unrelated wins.
Check both the loss of 72 in shuffle 31 and its excessive reuse in shuffle 5. Retaining
every common connection risks making the latter collision worse.
Track separate cell identities as well as column overlap, and verify
that a gain persists on fresh training orders and network seeds.

### Reproduction and checks

The paired engine is [htm_flow ef0b97e](https://github.com/calumroy/htm_flow/commit/ef0b97e6262319160d6e4898e5ac16924422aa5c).
All 49 enabled chat tests and 41 selected engine tests passed in
groups. The two new engine tests fail against `3a28353`. Shared place,
mixed length and the disabled-learning controls passed their own
assertions. The separate collision diagnostic **fails** the normal
accuracy checks for order 5 at 20 and 60 passes and order 31
at 60 passes. It is excluded from the enabled test count. These runs
used GCC Release flags, rebuilt affected sources and one Taskflow worker
per process.

```sh
./build/chat_htm_tests --gtest_filter='*LearnsDisjointSuffix*:*OneDistinguishingColumn:*RetainsShortSuffix*:*PredictsCarriedSuffix*'
./build/chat_htm_tests --gtest_also_run_disabled_tests \
  --gtest_filter='*ShortSuffixCollisionDiagnosis'
./build-engine/htm_flow_tests \
  --gtest_filter='*FirstSharedWinnerRequires*:*ConsecutiveWinKeeps*'
```

## Carried cells and missing forecasts, 30 December 2026

**The layer can now learn the cue when a correctly predicted cell stays
active for a second input without a fresh prediction.** This fixes the
late soup misses in shuffle 73 and the milk ties in shuffle 17 in the
short-suffix test. A separate failure remains early in training.

### Why the old check blocked learning

Consider “town and finds soup”. The target cell was predicted at “and”,
won at “finds” and remained active at “soup”. Previously a distal write
at “soup” required a new prediction made at “finds”. Sequence memory
carried the active cell forward without making that prediction.
The pooler therefore had no opportunity to associate that cell with
“town”. In shuffle 73 this happened on all 26 passes from 35 through
60, even though most of the affected cells had ample space.

The change uses the prediction immediately before the first win as
evidence for a single distal update. The same cell must be active and
learning on both steps, without a burst. Its column must be absent two
steps back. A different, newly winning column must also have a correct
prediction for the second input. The earlier cue must have enough
distinct learning targets. The rule uses the existing slot allocation
and protection checks. It gives no proximal credit for the continuation
and does not mark the cell predictive. See the
[engine rule](../htm_flow/docs/TEMPORAL_POOLER.md#learning-across-the-first-continuation).

### Matched runs

“Before” uses chat_htm `7ff8a86` with htm_flow `e03b1e0`. Each trial
scores the actual prediction after the place word against the four
frozen reference pools. The five evaluation passes continue learning.
The order seeds below change training only. Network seeds remain 123/124
and the evaluation shuffle uses 43.

| Training shuffle | 20 passes before | 20 passes after | 60 passes before | 60 passes after |
|---|---:|---:|---:|---:|
| 42 | 20 | 20 | 20 | 20 |
| 91 | 19 | 19 | 20 | 20 |
| 17 | 18 | 20 | 17 | 20 |
| 73 | 15 | 15 | 15 | 20 |
| Correct out of 80 | 72 | 74 | 72 | 80 |

Shuffle 101 was checked separately at 20 passes. It rose from 15/20
to 20/20. This small set of familiar sentences measures recall of
learned phrases. It cannot establish accuracy on arbitrary text.

### What changed at the cue

The next table counts individual predicted columns across 20 trials
per run. The last column counts predictions outside both the immediate
winners and the actual later pool. This is a noise measure for this
task. It does not capture all possible uses of a prediction.

| Shuffle and passes | Pool hits before | Pool hits after | Outside both, before → after |
|---|---:|---:|---:|
| 101, 20 | 35/65 | 65/65 | 56 → 56 |
| 17, 20 | 33/50 | 48/50 | 83 → 87 |
| 17, 60 | 32/55 | 55/55 | 61 → 61 |
| 73, 60 | 50/95 | 90/95 | 73 → 73 |
| 91, 60 | 40/80 | 80/80 | 79 → 77 |

Requiring every carried winner to have a predicted onset, a majority
of other predicted winners and no fresh prediction among the carried
cells recovered soup in shuffle 73 but left shuffle 17 at 18/20 after
20 passes. Allowing carried cells to learn without any independent
confirmation recovered all 65 target occurrences in shuffle 101, but
added four predictions outside both sets. Requiring one independent
confirmation kept all 65 hits and avoided those four extra predictions.


### Regression checks and trade-offs

On the four short shuffles combined, predictions outside the next word
and the later pool changed from 365 to 369 at 20 passes, and from 278
to 271 at 60 passes. The 60-pass runs covered 295/300 later pool
occurrences, up from 182/300. Both runs covered 942/960 immediate winners.
Perfect ending selection therefore still includes missed and extra
column predictions.

The shared-place fixture slipped from 34/40 to 33/40. In shuffle 42
the layer lost one meat forecast. Requiring the entire group at t−2
to be disjoint from both more recent groups did not restore it. This
broader restriction was discarded. The original, “soon” and mixed
fixtures each retained 40/40 at 20 passes. With disjoint learning off,
all 40 short pools remained empty. With pooling off, all 40 were empty
again.

### Remaining limits and next investigation

- In shuffle 73 at 20 passes, soup still has no repeated winners.
  Recognition is 15/20. A distal learning rule cannot predict a
  reference that has yet to form. The first soup pool appears at
  pass 34 in the earlier trace.
- In shuffle 91 at 20 passes, one soup forecast still misses. The
  next check is to follow both carried cells on the training steps
  directly before that first scored cue. Compare their actual target
  cells with the active cue instead of lowering the firing threshold.
- At 60 passes the four shuffles still miss some individual pool columns
  and predict some columns outside both sets. Check new, unseen
  shuffles, equal-density inputs and changes of context midstream
  before drawing a conclusion about generalisation.

I tried allowing the backward proximal update when the preceding input
was denser and more than two thirds of its potential active bits were
connected. This restored soup in order 73 at 20 passes, but order 17
fell from 20 to 15. Corn and meat tied in all five corn trials. An even
looser half-density rule traded the five soup misses for five corn misses
in order 73. The number of target hits alone would hide this failure.
A third variant allowed a deficit of less than one connected
bit per preceding column, still requiring a denser preceding input.
It scored 20/20 in shuffles 42, 73, 91 and 101. In shuffle 17, soup
and corn both became {74, 76}. Even with 55/55 target hits, only
10/20 endings were distinguishable. The original comparison stays
in place. Next, track which extra proximal updates caused that collision
before considering another change to the input criterion.

### Reproduce this change

All 48 enabled application tests and 39 selected engine tests passed
in groups. The mixed-length, shared-place and disjoint-input control
diagnostics passed their assertions. The separate 20-pass shuffle 73
probe still failed the full-recognition check. These runs used GCC
Release builds and one Taskflow worker per process.

Build the engine and application together. The new unit test
`FirstContinuationLearnsOnlyFromConfirmedTransition` replays the cue
against actual learned segments. It checks the positive case and nine
controls, including a changed cell, a burst on either step, absence
of independent confirmation and sequence-owned slots. The positive
case fails on the previous engine. The integration regression requires
at least 4/5 for each ending in shuffles 101 (20 passes) and 73 (60).

```sh
./build/chat_htm_tests --gtest_filter='*PredictsCarriedSuffix*:*RetainsShortSuffixForecast*:*LearnsDisjointSuffix*'
./build/chat_htm_tests --gtest_also_run_disabled_tests \
  --gtest_filter='*ShortSuffixSupportDiagnosis:*DisjointGeneralisationDiagnosis'
```

The second command includes the known order 73 recognition failure.
Earlier results and planned experiments below are historical.


## Earlier collision and retention results, 30 December 2026

**The two failures have different causes.** In one shuffle the layer
failed to form distinct references. In another, both learning systems
overwrote segments supporting a correct prediction. The local changes
separate the first pair and restore the lost corn forecasts. They still
miss some milk and soup forecasts. This is an experimental result.

### Short suffix before and after

Each shuffle has 20 prediction trials. The test uses the actual Layer 1
prediction after the place word, before “and finds …”. It freezes the four reference pools on the
last training pass, then scores five further shuffled passes with
learning enabled. “Before” refers to the previous local disjoint-input
experiment. Layers 0 and 1 use seeds 123 and 124 respectively unless noted.

| Shuffle | 20 passes before | 20 passes after | 60 passes before | 60 passes after |
|---|---:|---:|---:|---:|
| 42 | 20 | 20 | 20 | 20 |
| 91 | 20 | 19 | 12 | 20 |
| 17 | 0 | 18 | 0 | 17 |
| 73 | 13 | 15 | 15 | 15 |
| Total | 53/80 | 72/80 | 47/80 | 72/80 |

The aggregate hides different misses. After 20 passes order 91 missed
one soup, order 17 missed two milk and order 73 missed every soup.
After 60 passes order 17 missed three milk and order 73 still missed
every soup. The target is at least four of five **per ending in each
order**. Orders 17 and 73 still fail that target.

### What changed in the engine

- **Proximal learning.** Keep the four disjointness checks around t−2
  and the original connected-input requirement. When t−1 overlaps t−3,
  count that overlap plus the overlap between t−1 and t. Allow at most
  two such pairs. Count columns once per comparison. A broader exception
  for one returning column regardless of carryover lost all five soup
  predictions in order 42 at 60 passes. The narrower check recovered them.
- **Sequence allocation.** With zero-initialised unique targets,
  prefer a slot with no live synapses or sequence claim in the chosen
  cell. A missing sequence timestamp alone cannot identify an empty slot.
  If there is no empty slot, the existing fallback can still evict a pool.
- **Pooling allocation.** In repeat-context mode, skip an unmatched
  replacement when the chosen segment has fired and more than the
  matching threshold of its synapses have grown above their starting
  permanence. Matched learning and prediction-error penalties continue.
  This can reject a new context even if another slot is weak.

Layer 1 still has twelve slots per cell, ten targets per segment
and a firing threshold of more than eight. No labels, sentence breaks,
forced winners or external forecast enter the network.

In the new order 17 trace, soup and corn had different repeated winners
by pass 6. They settled at {40, 74, 79} and {74, 76} from pass 19
through 60. In the new order 91 trace, column 64, cell 2, segment 9
matched at **all 36 corn cues from passes 25 to 60**. It had nine
active targets on 32 cues and ten on the other four. At step 2399 the pooler left
column 64 untouched. A single lost target could still
break most of those predictions.

### Why soup and corn used the same column

In the earlier run with shuffle 17, the two pools never started out
distinct. Soup first repeated column 74 on pass 5 and corn on pass 6.
Both references stayed at {74} through pass 60. At pass 20 the inputs
for “finds” differed at one position (501 versus 503), but the same 12
columns won. The final words had different winners. Only 74 repeated
within each suffix, so both references became identical. No scoring
rule that only sees these references can tell them apart.

The old proximal check rejected an entire transition if even one
“finds” column had also won two steps earlier on the place word.
That check blocked 16 of 20 soup presentations and 14 of 20 corn
presentations. In soup, column 74 itself blocked the extra learning.
One possible alternative, column 76, had four “finds” connections at
0.290 on pass 5, below the strict 0.300 cutoff. They fell to 0.006
by pass 20. Allowing one returning column in isolation produced soup
{40, 74, 79} and corn {73, 74, 76}. Recognition rose from 10 to 20
and prediction from 0 to 13 out of 20. This isolates the effect of
the overlap check before changing storage.

Shuffle 73 was different. No soup presentation in the first 20 passes
failed that overlap check. On pass 20 there were 43 connected inputs
across the preceding winners. Learning required more than 48 (four
current bits across twelve fields). The first soup repeats appeared
on pass 34. In a separate experiment, relaxing the input comparison
restored recognition at pass 20 but still gave 0/5 soup forecasts.
The connected-input comparison remains unchanged.

### Why continued learning erased a correct prediction

In the earlier shuffle 91 run, soup used {74, 76} and corn used
{64, 74, 76}. Predicting only the two shared columns favoured soup.
The trace recorded target cells, permanences, sequence ownership,
last pooling write and active cue cells at each change. Times start
at 1. Cell and segment indices start at 0.

| Training event | Observation at column 64 |
|---|---|
| Pass 25, step 967 | Cell 2, segment 8 had ten active connected targets at the corn cue. It was reinforced at step 970. |
| Pass 26, step 1005 | Sequence memory learned “food” in the soup sentence. It claimed the slot and replaced all ten targets at permanence 0.30. |
| Pass 26, step 1017 | All ten previous targets would still have matched the new cue. The changed cue cell was outside the old targets. Actual best support was five. Nine are required. |
| Pass 27 | Cell 2, segment 9 recovered nine matches. |
| Pass 60, step 2399 | During “finds” in the soup sentence, pooling replaced cell 2, segment 10. Its ten targets were still at 0.81. Sequence memory owned nine of twelve slots. Pooling chose the least recently fired of the three remaining slots. |

Two separate writers can therefore remove support. A protection rule
for pooling with the relaxed overlap check and the original sequence
allocator still gave 12/20 at 60 passes in order 91. Preferring
an empty sequence slot alone gave 18/20. Together, before altering the
overlap check, they gave 20/20. These reruns change the learning history.
They do not imply that the same physical segment must survive every run.

### Validation and remaining risks

On a fresh shuffle (101), 20-pass accuracy went from 10/20 to 15/20.
All four suffixes were recognised, but all five soup forecasts were
wrong. The soup pool was {40, 41, 76, 79}. The cue predicted none
of those four columns. With shuffle 91 and network seeds 124/125,
the result was 20/20 before and 19/20 after, the same as with seeds
123/124. Changing the seed is a weak control with zero initial targets.

| Other suffixes at 20 passes, shuffles 42 and 91 | Before /40 | After /40 |
|---|---:|---:|
| and then finds … | 40 | 40 |
| and then soon finds … | 40 | 40 |
| Original and “soon” mixed | 40 | 40 |
| and then now finds … | 35 | 35 |
| and then … | 33 | 35 |
| All places replaced by home | 32 | 34 |

The short 20-pass result in shuffle 91 is a regression. One soup
prediction was lost, immediate winner recall fell from 240/240 to
231/240 and mean bursts rose from 0.63% to 4.46%. The existing
thresholds are unchanged. At 60 passes in that shuffle pooling alone
classified 20/20, sequence alone 0/20 and copying the cue 5/20.
Only 40 of 80 pool-column occurrences were predicted. The layer issued
359 column predictions, of which 240 matched the next word and 40
matched the later pool. The remaining 79 matched neither.

Turning off only the disjoint-input update again produced 40 empty
short pools in the two development orders. Turning off pooling entirely
gave the same result. These controls exercise the same sequence allocator.

### Why some forecasts still fail

**Order 73 has a second failure after the pool forms.** Starting at
pass 34, columns 40, 41, 77, 78 and 79 repeat across “finds” and
“soup”. At each of the five scored place cues after pass 60, the best
pooling segments for these columns matched 3, 3, 3, 3 and 2 targets.
In order 101 after pass 20, the four soup columns matched 2, 3, 3 and
2 targets. Both are well below nine.

The training trace for order 73 identifies why the layer missed the
opportunity to learn. On passes 35–60, the same five columns carried
active cells forward from “finds” into “soup” without bursting.
For each carried cell, take its segments immediately before “finds”
and count connected targets in the winning **columns** of “finds”.
Even allowing every cell within those columns to match, the best counts
were 5, 1, 0, 5 and 5 respectively on all 26 passes. Those cells could
never have been predictive for the ending. They therefore failed
`check_cell_active_predict` and could not learn the place cue at “soup”.
There were **zero** segment changes at the ending across these five
columns in those passes. Four of the five cells still had at least
eight unused slots each. Protecting occupied slots cannot fix this case.

**Milk in order 17 is a tie.** At 60 passes milk uses {60, 61, 62} and
meat uses {48, 62, 74}. On all three milk misses the best pooling
support for the milk columns was 4, 4 and 10. Only 62 fired among the
two references. This gave both the same positive score. The two
correct milk forecasts also included 61. In the separate early order
91 soup miss with seeds 124/125, the two targets each had seven hits.

### Tests run

The 47 enabled application tests and 38 selected engine tests passed
in groups. Both new sentence regressions passed. The order 17 regression
checks recognition of distinct pools. The order 91 regression requires
at least four forecasts per ending after 60 passes. The animal test
retained 15/15 two-step predictions at both training lengths. The
original and “soon” suffixes also retained 40/40 after 60 passes.

Eight of nine optional text diagnostics passed their assertions. The
remaining failure was the order 73 recognition check at 20 passes
(15/20). A passing diagnostic can still report missed forecasts.
The engine runs covered allocation, sequence learning, distinct
targets, pooling, replay and the two-layer moving-line test. They
used the existing release libraries with affected sources rebuilt
and one Taskflow worker per test process.

### Next investigation

1. **Carried cells in order 73.** Test whether a correctly predicted
   onset at “finds” can safely supply evidence for learning one step
   later. Require a non-bursting onset and a consistent earlier context.
   Compare with an unrelated carryover and a burst as negative controls.
   Count actual segment writes at the ending, later cue firings and false
   positives. Keep the nine-target threshold. No carryover exemption
   has been added.
2. **Milk in order 17 and early soup in order 91.** Compare the earliest
   error against the preceding correct cue with the same frozen reference.
   Count rejected writes and check if a weaker alternative slot was
   available. Test choosing the least recently fired *unprotected* slot.
   Keep learning enabled in the main experiment and the total budget fixed.
3. **Check the cost of protection.** Alternate familiar and genuinely
   new contexts until all slots are occupied. Measure new-context
   acquisition as well as old-context retention. Test equal input
   density, additional shuffles and the four-of-five requirement per
   ending before adopting either heuristic more widely.

### Reproduce the collision and retention checks

Run from the project root after building both working trees as
[described below](#reproduce). The first two tests are enabled.
The support diagnostic prints each missed reference column and its
best active target count before the suffix starts. A value of −1
means no connected pooling segment. The generalisation diagnostic
still fails the recognition assertion for shuffle 73 at 20 passes.

```sh
./build/chat_htm_tests --gtest_filter='*SeparatesShortSuffixPools*:*RetainsShortSuffixForecast*'
./build/chat_htm_tests --gtest_also_run_disabled_tests \
  --gtest_filter='*ShortSuffixSupportDiagnosis:*DisjointGeneralisationDiagnosis'
```

## Previous disjoint-input experiment

The measurements below record the local state before the collision
and replacement changes above. They are retained for comparison.

**The short suffix now forms a learned pool.** After 20 training passes,
Layer 1 predicted “and finds …” before “and” on **40/40** trials in the
two development orders. Switching off just the new proximal update left
all 40 pools empty. **The change is experimental.** Two other orders
scored a combined 13/40 and training longer did not consistently help.

### Length investigation

Each run shuffles four sentences continuously. At the place word, the
test ranks the next phrase using the layer's actual predictive columns.
The network receives no phrase lengths, labels, resets or separators.
The two order columns give correct predictions out of 20 each. The
last column counts individual pool columns supported by firing temporal
pooling segments. A correct classification can use a subset of the pool.

| Suffix after word seven | Previous /40 | Order 42 | Order 91 | Recognition /40 | Pooling hits / targets |
|---|---:|---:|---:|---:|---:|
| and finds … | 0 | 20 | 20 | 40 | 100/140 |
| and then finds … | 40 | 20 | 20 | 40 | 199/225 |
| and then soon finds … | 40 | 20 | 20 | 40 | 330/430 |
| Original and “soon” mixed | 40 | 20 | 20 | 40 | 267/330 |
| and then now finds … | 5 | 20 | 15 | 40 | 205/340 |
| and then … | 33 | 14 | 19 | 40 | 118/215 |
| Original with every place set to home | 32 | 18 | 14 | 40 | 186/235 |

“Previous” means the earlier local repeat-context implementation. The
unmodified branch scored 5/40 on the original sentences. The earlier
change raised the original to 40/40 and the “soon” case from 9/40 to
40/40. That change reduced target coverage on “soon” from 341 to
330 and on mixed lengths from 276 to 267. Both still classified every
trial correctly. The mixed dataset adds “soon” only for milk and corn.

### How the short suffix acquired winners

Previously, all three pairs in “and finds …” had disjoint winners.
Removing “then” removed the only source of overlap in the original
suffix. Even after 60 training passes in order 42 there was no pool.
An isolated Layer 1 with zero initial proximal permanence, no spatial
increase and pooling off reproduced 480/480 scored winner sets across
the short, original and “soon” fixtures.

The text profile now enables `temporal_pooling.learn_disjoint_inputs`
on Layer 1. The engine defaults it to false. A correctly predicted,
non-bursting winner can strengthen connections to the preceding input
when neither preceding group had a recent repeat and the preceding
input had stronger connected evidence. A return from two steps ago
blocks the update. The [exact checks](../htm_flow/docs/TEMPORAL_POOLER.md#learning-a-shared-winner-from-disjoint-groups)
use the same receptive fields for both inputs. This costs one byte per
potential synapse, 168,000 bytes for this layer. It changes actual
permanences. No bonus is added to overlap, and no winner is forced.

In this dataset “finds” typically supplies five active bits and an
ending supplies four. A full receptive field with equally dense inputs
cannot pass the strict comparison. This is a limitation of the rule
and a reason to test fixed-density inputs next.

| Short suffix, 20 passes | Recognised /40 | Predicted /40 | Empty pools /40 | Same winners as spatial control |
|---|---:|---:|---:|---:|
| New rule on | 40 | 40 | 0 | 80/120 |
| Only new proximal rule off | 0 | 0 | 40 | 120/120 |
| All pooling off | 0 | 0 | 40 | 120/120 |

All 140 repeated-column occurrences link “finds” to the ending. Pooling
segments alone identified the correct pool 40/40 times, sequence segments
alone 0/40 and copying current winners 10/40. In both orders the layer
predicted 240/240 immediate winners and 0.625% of winning columns burst.
It predicted 722 column occurrences in total. Of these, 480 were first-word
winners and 100 were later pool members, with no overlap between these
two sets. The other 142 matched neither. This remains a noisy prediction.

### Where the new learning fails

| Short suffix order | Training passes | Milk, soup, meat, corn /5 | Recognised /20 | Predicted /20 | Mean bursts |
|---|---:|---|---:|---:|---:|
| 42 | 20 | 5, 5, 5, 5 | 20 | 20 | 0.63% |
| 91 | 20 | 5, 5, 5, 5 | 20 | 20 | 0.63% |
| 73 | 20 | 3, 0, 5, 5 | 15 | 13 | 0.88% |
| 17 | 20 | 0, 0, 0, 0 | 10 | 0 | 1.67% |
| 42 | 60 | 5, 5, 5, 5 | 20 | 20 | 0.33% |
| 91 | 60 | 5, 2, 5, 0 | 20 | 12 | 2.71% |
| 73 | 60 | 5, 0, 5, 5 | 20 | 15 | 1.58% |
| 17 | 60 | 0, 0, 0, 0 | 10 | 0 | 0.46% |

- **Missing pool.** In order 73, soup had no shared winners on all five
  scored presentations after 20 passes. At 60 passes the soup reference contained
  columns 40, 41, 77, 78 and 79. Recognition recovered but the layer
  still missed all five soup forecasts.
- **Identical pools.** In order 17 both soup and corn used column 74
  alone. Their reference sets are indistinguishable. The collision
  persisted at 60 passes. The original four-word task scored 20/20 in
  each of orders 17 and 73 after 20 passes.
- **Lost prediction despite recognition.** In order 91 the short corn
  pool was {64, 74, 76} and soup was {74, 76}. At 20 passes column 64
  had ten active targets on one segment. At 60 passes one scored example
  had only six, below the nine required. Predicting 74 and 76 alone
  favoured soup. A training trace showed the best support changing between
  slots. The ten-target match on pass 25 disappeared by pass 26.
  A different slot matched nine on pass 27. The trace establishes turnover
  in matching support. It does not isolate replacement from a change in
  the active context.

### Two kinds of longer return

On “and then soon finds …”, “then” and “soon” share seven of twelve
winners. When the two preceding groups at t−3 and t−2 share a majority,
a returning column uses the context two steps before the older group.
At 60 passes this scored 40/40 with 306/430 pooling hits. Pooling off
scored 0/40 at 20 passes.

On “and then now finds …”, the overlap is interleaved. “And” shares
three winners with “now”, and “then” shares winners with the ending.
The engine now checks for this second pattern before using the older
context. The [selection rules](../htm_flow/docs/TEMPORAL_POOLER.md#which-cells-can-activate-a-new-segment)
require evidence of both returns and exclude nearer matches. The same
six groups and segment budget suffice. The spatial control still
reproduced 200/200 winner sets on this fixture.

With pooling off, “now” scored 5/40. With pooling on it scored 35/40
after both 20 and 60 passes. All five misses were corn in order 91.
The prediction included the shared columns and missed 64 and 65. In
one trial soup scored 0.640 and corn 0.593. A separate reorder to
“and soon then finds …” still failed badly. It scored 18/20 in order
42 and 0/20 with 94.34% bursts in order 91. The previous result was
18/20 and 0/20 with 93.8% bursts in order 91.

### Rejected changes

Increasing the predicted-loser scale to 0.5 caused 60.8% bursts in
order 42. Broad backward credit at 0.10 cut original accuracy to
25/40. Selecting one predicted winner by joint permanence gave 15/20
on the short task in order 42 but only 5/20 in order 91. The original
fell to 33/40 and “soon” to 29/40. Requiring a separate early prediction
also missed one ending in the short task. These exploratory variants
are excluded from the profile.

In one more trial, the pooler protected a previously fired segment
against replacement on a nonrepeating input with no segment match.
In order 91 after 60 passes, short accuracy rose from 12/20 to 15/20
and three corn predictions recovered. Soup stayed at 2/5, the “now”
case stayed at 15/20 and neither extra order improved after 20 passes.
That version was discarded. The current guard checks reinforced synapses.

### How to interpret a hit

The four sentence endings are milk, soup, meat and corn, in that order.
The test ranks the layer's predictive columns against four reference sets
saved on the last training pass. A set contains columns that won at least
twice within the phrase. The highest positive F1 must be unique. References
stay fixed while the network continues learning on five shuffled passes.
The input has no boundaries or labels. The number of words before the split
is known only by the test. This measures selection among familiar pools.
It gives no estimate of open-ended text generation accuracy.

### Why the original layer failed

1. **Predicting the immediate input was insufficient.** Before the change
   the layer correctly predicted 420/480 first-word winners. All 225 later
   pool-column occurrences had zero connected input overlap on “and”.
   None lost to a stronger column after reaching the connected threshold.
   Moving the measurement one or two steps later gave only 10/40 and 12/40.
2. **Slots were scarce.** In a trace of the first 880 training steps,
   the original layer replaced 1,007 and 753 pooling segments before they
   first fired in orders 42 and 91. In 245 and 279 cases another slot was
   still available. Breaking age ties by last write removed these premature
   replacements with spare capacity, but accuracy stayed at 5/40. With a
   first attempt at changing the learning context, sequence memory owned
   all 24 slots across the four cells of each of columns 72 and 73 in one
   scored example. Both columns belonged to several suffix pools.
3. **The timing of targets mattered.** A segment can have enough connected
   synapses but still fail if its target cells never learn at the same
   time. The original candidate list mixed timestamps. Reusing a whole
   earlier group on repeated wins helped. Applying the same two-step delay
   to every other win predicted many columns common to competing endings.

### What changed

The new `temporal_pooling.use_repeat_context` setting defaults to false
in the engine. The two-layer word profile opts in on Layer 1 only. It uses
the current and five prior groups of learning cells. A correctly predicted
winner normally learns from two steps before a previous win at t−1 or
t−2. The majority and interleaved rules above cover longer returns.
If another column continues from the
previous step, new winners use the group from two steps ago. Otherwise
they use the ordinary entry history. See the
[engine selection table](../htm_flow/docs/TEMPORAL_POOLER.md#which-cells-can-activate-a-new-segment).
The new unit test replays three disjoint contexts plus an unrelated
control through the engine's segment predictor.

Layer 1 now uses **12 segments × 10 targets** per cell in place of 6 × 20.
Both allow 120 synapses. The extra segments cost additional bookkeeping.
Nine distinct connected targets still have to fire together. Sequence
ownership, burst gating, inhibition and the input stream are unchanged.

| Local experiment | Direct prediction /40 | Two steps after “likes” /15 at 60 passes |
|---|---:|---:|
| Original | 5 | 13 |
| Prefer less recently written slots on an age tie | 5 | 13 |
| Repeat within three steps, original fallback, 6 × 20 | 24 | 13 |
| Repeat within two steps, original fallback, 6 × 20 | 27 | 13 |
| Original learning, 12 × 10 | 0 | 5 |
| Repeat within two steps, original fallback, 12 × 10 | 40 | 5 |
| Same, use t−2 on every nonrepeat | 11 | 15 |
| Same, use t−2 only when another winner continues | **40** | **15** |

These are exploratory comparisons on the development set. In a further
screen, gaps of three and four with the final fallback raised the longer
suffix to 19/40 and 16/40 respectively. Both missed soup and corn in
both orders. This led to testing overlap between adjacent groups instead of extending every lookup.

### Verification

| Condition | Order | Correct by ending /5 | Total | TP target hits | Mean burst fraction |
|---|---:|---|---:|---:|---:|
| New profile | 42 | 5, 5, 5, 5 | 20/20 | 94/110 | 3.14% |
| New profile | 91 | 5, 5, 5, 5 | 20/20 | 105/115 | 1.40% |
| Pooling off, same layout | 42 | 0, 0, 0, 0 | 0/20 | 0/110 | 3.14% |
| Pooling off, same layout | 91 | 0, 0, 0, 0 | 0/20 | 0/115 | 0.91% |
| Shared “home” | 42 | 5, 5, 4, 4 | 18/20 | 81/110 | 3.41% |
| Shared “home” | 91 | 5, 4, 5, 0 | 14/20 | 105/125 | 3.11% |

On the original task, copying current winners got 5/40. Pooling segments
alone got 40/40, sequence segments alone got 0/40. Only 199 of the 225
target occurrences were predicted, all by pooling. The combined prediction
covered 474/480 next-word winners. Of 679 predicted column occurrences,
205 were outside the immediate winners and 480 were outside the later pool.
The first word and later pool had zero winners in common. Six predictions
were outside both. Three of the 199 target hits also had sequence support.
Looking only at previously repeated learning cells scored 3/40. The layer still
needs additional context beyond the repeated cells.

Order 73 with seeds 123/124, order 91 with 456/457 and the original two
orders at 60 training passes each scored 20/20. Those 80 trials reuse the
same four sentences. The layer seed change is a weak control because
`unique_sequence_targets` bypasses random distal initialisation here.
The training order really does change. Both short-sentence tests get 15/15 at “likes”
and 15/15 at “warm” after 20 and 60 passes. The original 20-pass “warm”
score was 8/15.

All 45 enabled chat tests passed in two groups, 21 integration and
decoder tests plus 24 encoder and chunker tests. The selected engine
unit, replay and hierarchy tests passed 23/23. These include synthetic checks of a
disjoint transition with and without a burst, missing prediction, input
gap, repeated group or equal evidence, and firing on an interleaved
return with two negative controls. The legacy replay and hierarchy tests exercise default settings. They do not
establish generalisation of this option to every non-text stream.

The enabled original, longer and short direct tests require at least
four of five predictions per ending in each order. They also check the
pooling contribution, next-word recall, recognition and bursts. Only the
explicit negative controls expect an empty pool. The optional
`DisjointGeneralisationDiagnosis` fails recognition in orders 73 and 17.
The test keeps the failures visible. Other diagnostics report accuracy
and can pass despite missed predictions.

A separate command-line check processed the 40-word short fixture in
file order for 20 epochs. The application reported 73.72% next-word
accuracy over 799 predictions and 10.64% Layer 1 bursts across all 800
steps, including initial learning. These metrics include training.
The direct phrase tests above score only the five subsequent shuffled
passes and rank four familiar pools.

### Questions from the previous experiment

1. **Separate missing pools from collisions.** In order 73 log first
   connection, decay and inhibition rank for each candidate soup winner.
   In order 17 compare the learned inputs to column 74 with the strongest
   rejected candidates for soup and corn. Test a local preference for
   specific inputs only if the trace confirms competition from shared
   winners. Require a distinct nonempty reference for every ending.
2. **Find the loss of support.** In order 91, capture column 64 before
   and after each update from passes 24 to 27. Track the identities of
   active context cells separately from synapse endpoints, ownership
   and permanence. Check whether sequence memory takes the slot or a
   different group replaces it. Compare a frozen replay with online
   learning using identical references. Keep the nine-target threshold.
3. **Test density and order independently.** Use equal-density synthetic
   patterns, reverse the density change and insert unrelated steps.
   Compare both new settings off, distal only and both on. Hold back new
   shuffles when selecting changes. Require at least 4/5 per ending
   in every order after both training lengths. Repeat the high-burst
   reorder before treating length as solved.
4. **Shared place.** Layer 0 had two distinct learning patterns at “home”.
  Layer 1 had five and none were shared between endings. In one order-91
  corn example, the reference was the six soup columns 71–76 plus column
  64. The layer predicted all six shared columns but had only four of nine
  required active targets on the best pooling segment for 64. Soup scored
  0.480 against corn's 0.462. Trace the creation, punishment and replacement
  of the distinguishing segment across all repeats. Simply changing
  Layer 0 to four cells with three segments each made one order burst on
  99.96% of winners and was discarded.

### Reproduce

Build both local working trees together. The original submodule revision
does not implement the new settings. Use the build commands in section 1,
adding `-DCMAKE_POLICY_VERSION_MINIMUM=3.5` if required by CMake 4.
The local verification used GCC Release flags and existing CMake libraries,
recompiling affected sources directly. Early comparisons limited worker
count. The previous experiment also ran with normal threading. The latest
validation limited Taskflow to one worker per process.

```sh
./build/chat_htm --input tests/test_data/sentence_capacity_short_suffix.txt \
  --config configs/word_rows_2layer_text.yaml --epochs 20
./build/chat_htm_tests
./build/chat_htm_tests --gtest_also_run_disabled_tests \
  --gtest_filter='*DirectPoolPredictionDiagnosis:*DirectSharedPlaceDiagnosis:*DirectGeneralisationDiagnosis'
./build/chat_htm_tests --gtest_also_run_disabled_tests \
  --gtest_filter='*LongSuffixControls:*MixedSuffixDiagnosis'
./build/chat_htm_tests --gtest_also_run_disabled_tests \
  --gtest_filter='*DisjointSuffixControls:*InterleavedSuffixDiagnosis'
# The extra training orders reproduce known recognition failures.
./build/chat_htm_tests --gtest_also_run_disabled_tests \
  --gtest_filter='*DirectSuffixLengthDiagnosis:*DisjointGeneralisationDiagnosis'
```

## Original proposal

The sections below describe the starting state and the planned tests at
`dcbd2eb`. The results above supersede their baseline descriptions.

### Objective and constraints

Learn to predict the next pooled representation from the current sequence
context, before the next sequence arrives. Predictions must originate from
active distal segments, not a separate forecast memory or a predefined
horizon. Input is a continuous stream: no separators, resets, labels or known
phrase lengths used by learning. Keep sparse and distinguishable representations,
accurate next-word predictions and low sustained bursting.

Read [investigation](TEMPORAL_POOLING_INVESTIGATION.md),
[sentence capacity](SENTENCE_CAPACITY.md), and the engine's
[constitution](../htm_flow/docs/HTM_FLOW_CONSTITUTION.md),
[pooler](../htm_flow/docs/TEMPORAL_POOLER.md),
[bursting](../htm_flow/docs/TEMPORAL_POOLING_BURSTING.md) and
[configuration](../htm_flow/docs/TEMPORAL_POOLING_CONFIG.md).

### 1. Establish the baseline

Build chat and engine test suites separately; the chat CMake project disables
the engine's test target. Preserve output, config and commit IDs.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target chat_htm_tests -j4
./build/chat_htm_tests --gtest_also_run_disabled_tests \
  --gtest_filter='*RecognisesBothPhrases*:*DirectPoolPredictionDiagnosis'
./build/chat_htm_tests \
  --gtest_filter='*DelayedProfilePools*:*ExtendedPoolingKeeps*:*LayerZeroKeeps*:*RemembersAnimal*'
cmake -S htm_flow -B build-engine -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTS=ON
cmake --build build-engine --target htm_flow_tests -j4
./build-engine/htm_flow_tests \
  --gtest_filter='TemporalPooler.*:TemporalPoolingReplay.*:TemporalPoolingIntegrationSuite5.*'
```

Documented baseline (not newly measured): 40/40 recognition, 5/40 direct
prediction (2/40 TP off, 5/40 copy-current control); zero of 225 next-pool
column occurrences directly predicted by TP segments; all 20 predicted by
sequence segments. None of those 225 won on the first word of the next phrase.
Record per-ending/per-order accuracy, precision, recall, F1, target counts,
false predictions, column and cell retention, new and continuing bursts.

The direct test currently asserts recognition and burst fraction, not correct
phrase prediction. Preserve it as a diagnostic; add an explicit acceptance
test targeting >=4/5 per ending in each training order (initially expected
to fail). Never change the task to improve a reported score.

### 2. Locate the actual context failure

Trace Layer 0 for four short sentences with TP off, then the eleven-word
dataset across orders 42 and 91. Record encoder SDR, winners, actual active
cells passed to Layer 1, learning cells, predicted cells and segment identity
after every word. Find the first shared history or missed prediction; inspect
matched segments, unused cells, free segments, replacement and permanence.

Distinguish a shared column from a shared cell and identical lower-layer
input from identical upper-layer state. The latter may still retain previous
context. If lower-layer allocation is failing, test the smallest upstream
change at fixed synapse budget (e.g. segment allocation or matching), then
retest both layers. Increase capacity only if a measured shortage remains.

### 3. Follow the first word of the next phrase

In the existing direct-prediction test, snapshot predictions and connected
distal synapses immediately before stepping, then record spatial overlap,
potential overlap, inhibition outcome, active/learning cells and burst state
on the first word. Trace each reference pool column, actual later pool
column and competing winner. Snapshot again before sequence learning and TP
can overwrite evidence; implement optional read-only hooks if needed.

Classify each missed reference column: no usable distal segment; segment
below firing threshold; fired but insufficient proximal overlap; overlap
sufficient but lost inhibition; later wins only. Log predicted losers'
proximal increments and normal spatial decay. Sweep scoring positions in
the same unmodified stream (before and one word after the split); report
each separately, not as substitutes for before-phrase prediction.

If target pool does not represent the first word, inspect whether a
correctly predicted column can gradually learn it using existing
prediction-gated proximal updates while retaining later specificity.
Only if distal predictions exist but lose competition, test changes to
prev_predict_proximal_scale / decay in isolation. No forced winners,
temporary prediction bonus or unrestricted proximal strengthening.

### 4. Segment lifecycle and causal target selection (primary hypothesis)

The current pooler builds candidates from learning-entry history, including
current entries, excluding cells active at t-1, and mixing times. It can
create fully connected segments whose targets never coactivate. The existing
unit test NewSegmentCanMixCellsFromDifferentSteps demonstrates the mechanism.
A segment requires strictly more than activation_threshold distinct connected
active cells (nine in the current Layer 1). More permanence cannot solve
incompatible target times.

For segment creation, reinforcement, firing, punishment, overwrite and
sequence-memory claim, record a stable (layer, column, cell, slot, generation)
identifier; track target cell IDs, learning-entry step, actual coactivity
snapshots, permanence, owner and threshold margin. Distinguish never
existed, never could fire, failed replay due to changed context, punished
while a predicted loser, and replaced or reclaimed. Record support from
currently repeated learning cells versus newly selected learning cells.

Test coherent historical context cohorts: choose candidates that actually
co-occurred at a single past timestep and had sufficient eligible targets.
Retain causal/non-burst gating; prefer a cohort that supports the learned
transition and does not trigger in unrelated histories. Avoid adding a fixed
phrase-length memory. The earlier fixed t-2 experiment improved phrase
prediction to 15/40 but harmed short prediction (13/15 to 9/15); repeat as an
ablation, not a default fix. Also test declining to write a segment when
no eligible cohort could fire instead of filling a useless slot. Bound
history storage and verify deterministic selection; document any new
config knob as experimental. Never simply reduce the threshold to hide
incompatible targets.

First use a small synthetic SDR unit/integration case: two disjoint
contexts that should not be merged, then a coherent repeated context that
should fire. Assert genuine distal firing at the intended earlier step and
no firing in unrelated context. Only then run the existing sentence tests.
If coherent targets survive and fire but predictions remain incorrect,
continue to Step 5 rather than claiming success.

### 5. Protect useful evidence through learning

With the same initial state, isolate proximal pooling (scale zero), and
distal writes (test-only suppression preserving the correct-win bookkeeping;
setting distal increment zero also disables bookkeeping). Independently
trace the cost of sequence-memory penalties to unclaimed TP segments and
whether slot scarcity blocks pooling. Compare unchanged, coherent-target,
and selective protection variants. Do not disable normal prediction-error
learning globally. If necessary, bound the protection of still-learning
predicted losers and require eventual correct input support, while penalising
unrelated false predictions. If slot contention is confirmed, compare
ownership-aware replacement or budget allocation at the same total synapses.

### 6. Validate beyond the original dataset

Compare fresh matched networks: TP on, TP off, copy-current, and each single
change. Use fixed seeds 123/124 and orders 42/91 first, then additional network
seeds and unseen orders; 20 and 60 passes. Keep scoring references frozen
and add a frozen-learning evaluation alongside the online evaluation if
supported (otherwise instrument a test-only freeze without changing forward
semantics). Compare all per-ending results and false predictions; don't
choose the best seed.

Add shared-place-name sentences, variable phrase lengths, and non-text SDR
sequences with shared suffixes and no boundary markers. Ensure phrase
prediction requires context, not a unique last word. Keep the eight-word
forecast diagnostic strictly separate. Repeat pool retention/separation/recall
tests and short-sentence prediction after extended training. Use identical
capacity and training budget for ablations. Include controls where no new
learning rule should help.

### Acceptance and decision rule

- Direct predictive cells identify each ending >=4/5 times in each
  original training order before the next phrase starts, not just after it.
- Beat pooling-off and copied-winner controls; report actual firing segments,
  correct pool coverage, false predictions, and repeated-cell-only evidence.
  Show a causal improvement from pooling over sequence memory.
- Preserve recognition, sequence separation and recall; <=10% mean bursts
  including continuing bursts; no regression on short/extended prediction
  tests relative to the baseline. Preserve existing engine regression limits.
- Verify across additional seeds, ambiguous cues, variable lengths and SDRs;
  publish all results, including failures. No external forecast, oracle or
  forced prediction; no new production learning rule accepted on a passing
  recognition test alone.

If these gates cannot be met, report which causal mechanism was confirmed
and which remains unresolved. Keep experimental changes separate from
proven fixes. Do not merge or push until reviewed.

## Baseline reproduction — 30 December 2026

Built the unmodified experimental branch in Release mode with GCC 14.2,
CMake 4.5.2, and `-DCMAKE_POLICY_VERSION_MINIMUM=3.5`. Ran the two direct
phrase tests with `--gtest_also_run_disabled_tests` and the filter above.
Both passed their existing assertions (43.575 seconds total), reproducing
all documented direct-prediction counts. These assertions do not establish
reliable prediction.

| Pooling | Order | First/second recognition | Next phrase | Copy current | Correct target columns | TP segment hits | Mean bursts |
|---|---:|---:|---:|---:|---:|---:|---:|
| On | 42 | 20/20 each | 5/20 | 0/20 | 20/110 | 0 | 2.462% |
| On | 91 | 20/20 each | 0/20 | 5/20 | 0/115 | 0 | 2.879% |
| Off | 42 | 20/20 each | 2/20 | 0/20 | 8/110 | 0 | 2.121% |
| Off | 91 | 20/20 each | 0/20 | 5/20 | 0/115 | 0 | 2.841% |

With pooling on, 60/225 target-column occurrences had no connected TP
segment, 18/225 were one connected active target short, and none won on
the first word of the second phrase. All five successful classifications
were the fourth ending in order 42. This confirms the diagnostic baseline,
not a new causal fix. Next: instrument the first-word overlap and segment
lifecycle paths before changing learning rules.
