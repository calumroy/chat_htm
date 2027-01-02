# When should two histories use different cells?

2 January 2027. Chat `d898524` with the checked-out
[engine `54a1725`](https://github.com/calumroy/htm_flow/commit/54a172505d3006a737e3dadaeb1998c15964d1a9).
The chat commit pins a different engine, `e037b97`. These results apply
to the checkout, not the pin.

**Keep the current rule for now.** Test a split when two distinguishable
histories repeatedly predict different continuations better than their
combined history. A different predecessor alone is not enough. In a
controlled test, forcing separation fixed competing predictions but lost
useful predictions on the first encounter with a similar input.

The [follow-up replay](CONTEXT_EVIDENCE.md) tests whether earlier activity
can identify wrong forecasts before the next input arrives. It also shows
why rare histories can make random outcomes look predictable.

The [live allocation tests](../htm_flow/docs/ALLOCATION_TRANSFER.md)
compare six local rules on text, binary events and moving signals. The
rule that helped most on text hurt prediction when different paths led
to the same outcome.

## Why cell 89 represented both histories

The [short text test](../tests/test_data/sentence_capacity_short_suffix.txt)
includes these two paths:

- `camp → and → finds → meat`
- `home → and → finds → milk`

The next two words are identical. The network needs the earlier distinction
when it reaches “finds”. A distal segment detects a set of previous cells.
Several segments can activate the same cell. The next layer sees the cell,
not which segment activated it.

In training order 31, lower-layer column 29 won on “and”. It had three
cells, 87, 88 and 89, with three segment slots each. A **claim** is the
last time sequence memory selected a slot for learning during a burst.
It is not the last time the segment predicted correctly.

1. **Pass 1.** After “home”, column 29 selected cell 88 at step 18.
   After “camp”, it selected 87 at step 38. Cell 89 first served “town”
   at step 28. The two histories started apart.
2. **Step 58.** “Home” first used cell 89. Cells 87 and 88 had two
   claims each. Cell 89 had one. It had room for another segment.
3. **Step 3288, pass 83.** “Camp” first used cell 89. Column 29 burst.
   All nine slots had claims. No segment matched more than one previous
   learning cell. Three were needed for a normal match. The weaker match
   rule had no unique winner. The oldest claims on cells 87, 88 and 89
   were at steps 2488, 2818 and 2248. The allocator replaced the last
   of these, slot 268 on cell 89. Choosing either other cell would also
   have required replacement.
4. **Step 3308.** “Home” matched two sources on cell 89. The partial
   match rule chose slot 269 there instead of the oldest claim on cell 87.
   This guided learning. It did not count as a prediction.
5. **Pass 99.** For the first time within the same pass, both paths used
   exactly `89, 335, 443` for “and” (steps 3928 and 3938). Sharing one
   cell at step 3288 had not erased the whole distinction.

The collision was intermittent. In the five scoring passes, the two paths
had identical learning cells on “and” only in pass 123. In four other
passes, “camp” used `87, 333, 442`. The preceding cells for “camp” also
varied. This is not evidence of permanent forgetting.

## What failed on pass 123

At step 4907, “camp” supplied `101, 255, 495, 521`. At step 4917,
“home” supplied `130, 179, 497, 616`. No learning cell was common to
both. Segment 268 detected “camp”. Segments 267 and 269 detected
“home”. All predicted cell 89. Each firing segment had at least three
hits on its own history and at most one on the other.

Both paths then used the same learning cells for “and” and the same five
for “finds”. The first loss of the distinction here was **different
segments predicting the same cells**, not a failure to connect to the
different predecessors. Identical learning cells do not imply identical
synapses. Learning continued between the two presentations.

This lower-layer collision cannot explain an earlier upper-layer forecast
by itself. The upper layer still distinguished the places before “and”.
Across orders 5 and 31, replacing predicted columns with the actual
winners for “and” fixed two ending forecasts and broke two others.
The total stayed at 19/40. Predicting the next word and predicting the
later pool are different tasks.

## Can later errors undo the merge?

Not directly. [Sequence learning](../htm_flow/src/sequence_pooler/sequence_learning/sequence_learning.cpp)
weakens the firing synapses that predicted a cell which did not activate.
Cell 89 correctly predicted “and”. A later error on “meat” does not tell
its incoming segments which earlier history to move. The
[allocator](../htm_flow/src/sequence_pooler/active_cells/active_cells.cpp)
chooses a learning cell on a burst. A valid prediction can keep both
histories on the same cell without another allocation decision.

The [controlled fork test](../htm_flow/tools/diagnostics/context_fork.cpp)
isolates this case. It bypasses spatial pooling and preloads connections
to stabilise the common prefix features. After 50 passes, a second cue
differs by one column. Both cues lead to the same intermediate input.
In one test they then have different endings. In the control they have
the same ending. Learning continues for 170 more passes, including the
last 20 scored passes.

With five winners and different endings, the current rule predicted all
100 expected columns for each path **and all 200 competing columns**.
It used identical intermediate learning cells in 20/20 pairs. The errors
did not separate the paths. With a common ending it predicted all 200
expected columns and no competing columns. Sharing was useful there.

### Does more separation help?

I tested four combinations of the prediction and burst matching thresholds.
The normal rule needs more than half the segment width. The strict test
needs the full width. Neither threshold changes how many cells are available.

- **Tighten either threshold alone.** Neither change removed the competing
  forecasts. A prediction can bypass allocation. A burst can still select
  the old cell through a partial match.
- **Tighten both.** With different endings, all 20 pairs stayed separate.
  Both paths kept all correct ending columns and predicted no competing
  columns. With the same ending, both paths eventually predicted it too.
  But on the first presentation of the changed cue the strict rule predicted
  none of the common ending. The normal rule predicted all of it.

These results held at widths 3, 5 and 9 for shuffle seeds 7283, 17881
and 90427. The totals above are for one width-5 run. The seeds change
column selection and order, not the task. This tests transfer to a
one-column change, not generalisation to arbitrary new sequences. It does
not justify a global threshold change.

### What if we ignore weak matches during allocation?

I disabled only the chance-based partial match override in both layers.
Normal matches remained valid. Otherwise the allocator used the fewest
claims, then the oldest claim. This removed the “camp”/“home” collision
in all five scoring passes of order 31, but performance fell elsewhere.

- Column 29 burst on 140 of 500 “and” inputs instead of 38.
- Upper-layer ending recognition fell from 14/20 to 7/20. Early forecasts
  fell from 6/20 to 1/20. Empty observed endings rose from zero to three.
- Next-word precision rose from 175/211 to 204/236. Recall rose from
  175/240 to 204/240. These count all winners at the split, not just
  newly active features.
- Across 2,400 scoring winners, new bursts rose from 518 to 836.
  Continuing bursts fell from 191 to 171.

Both runs failed the strict text test. This comparison changed allocation
throughout the network. It does not isolate the effect of cell 89.

## Options and decision

1. **Keep the current rule as the baseline.** It transfers a familiar
   continuation to a similar cue without new training. It can also predict
   incompatible endings indefinitely. Do not treat high recall as success.
2. **Prefer unused capacity or require exact matches.** These choices
   are simple and use local evidence. An empty slot on a used cell is
   not a new representation. The two tests above show the cost of ignoring
   similarity. Reject both changes as defaults.
3. **Test a split after repeated conflicting outcomes.** This could
   retain useful sharing and spend capacity only where a distinction
   improves prediction. The risk is assigning a later error to an
   unrelated earlier segment. A split also makes existing downstream
   connections less useful until they learn the new cell.

Start with a read-only test of option 3. Before the continuation arrives,
record which segment and which source synapses fired. Compare predictions
from that evidence with predictions from the destination cell alone.
Use only earlier observations to estimate outcomes. Score on later ones.
If the same segment and source mask serve both paths, a segment score
cannot distinguish them. Trace further back. If the available history
does not improve prediction, do not split.

## Conditions for a learning experiment

The [constitution](../htm_flow/docs/HTM_FLOW_CONSTITUTION.md) requires
more than fixing this example. Option 3 is a hypothesis, not a validated
learning rule.

- **Preserve context and surprise (1–6, 11, 16, 18).** Keep sparse
  competition and native prediction. Require repeated evidence, not one
  error. Only a correctly predicted new entry can confirm its own firing
  evidence. A burst or continued win earns no fresh credit. Do not punish
  a correct “and” because a later forecast failed. Reject a split if
  the earlier source of the conflict cannot be identified locally.
- **Protect memory (7–9, 15).** Do not send words, labels, positions,
  boundaries or scoring windows to the learner. Test the old path after
  teaching a new one. Include identical histories with randomly chosen
  endings. More cells cannot resolve those choices. Keep trial settings
  out of the default profile.
- **Bound cost (10, 12).** For a first diagnostic, allow one saved firing
  mask and a fixed number of counters per segment. With C cells, K slots
  per cell and W synapses per slot, this adds O(CKW) bits for masks and
  O(CK) counters. A full scan costs O(CKW) per step. Clear evidence on
  replacement. This cannot store arbitrary delays or all outcome sets.
  Specify and measure any extra history before implementing delayed credit.
  Test worker order and duplicate updates.
- **Test the whole sequence (13, 14, 17).** Compare pooling on and off
  with identical streams. Vary training order independently of scoring
  order. Hold out new patterns, gaps and branch lengths. Scale at fixed
  winner count and fixed sparsity. Report per-seed entry precision,
  recall, competing predictions, both burst types, retained versus
  reselected cells, time and memory. Freeze references. Score upper-layer
  active cells separately from predictive cells. Count empty pools, ties,
  abstentions, both recognitions and the joint result.

Reject the proposal if it reduces competing predictions only by going
silent, loses the old path, or worsens transfer on common endings.

## Reproduction notes

Use the engine revision above. Build `chat_htm_tests` and
`htm_context_fork` from the chat root. Follow the
[trace commands](CONTEXT_TRACE.md#repeat-the-trace) with this engine,
not the old revision in that guide. Use order 31, layer index 0 and
steps 4907 and 4917 for the segment comparison.

The standard trace skips most training passes. For the allocation audit,
temporary diagnostic builds logged column 29 at every burst in
`get_best_matching_cell`: previous claim times, live target hits, fallback
and selected slot. After cell selection, record the previous and current
learning cells on every “and”. Join to the test order offline. Use seeds
123 and 124, training shuffle 31 and scoring shuffle 43. Compare the two
paths within each pass. The ablation bypasses only the block that computes
the chance overlap bound.

For the fork comparison, vary `min_num_syn_threshold` and
`activation_threshold` independently between integer `w/2` and `w-1`.
Count both endings just after the shared input on the first changed cue
(`pass == 50`, zero based) and in the final 20 passes. These were temporary
builds, not new runtime options. No production learning rule changed.
