# Temporal pooling review and next work

Start with the [current problem and next tests](TEMPORAL_POOLING_CURRENT.md).
For the detailed trace, see [why cell 89 represented two histories](CONTEXT_ALLOCATION.md).
The review below covers an earlier engine and the first eight principles.

Read the [measurements and traces](TEMPORAL_POOLING_INVESTIGATION.md) and
[scoring guide](SENTENCE_CAPACITY.md) before comparing experiments.

## Does the branch follow the HTM Flow constitution?

**Partly demonstrated.** The native predictor still learns online from
distal segments. Several rules now use hand-selected conditions for short
patterns. They do not receive labels or boundaries, but the same small
sentence family drove their design and evaluation. High ranking accuracy
on that family cannot establish reliable next-step prediction or long-term
separation on new data.

The review covers the changes from main on both repositories. This branch
added [principle 8](../htm_flow/docs/HTM_FLOW_CONSTITUTION.md) to the
original seven. It makes continuous, unsignalled input explicit.

| Principle | Assessment |
|---|---|
| 1. Sparse winners | Layer 1 selects 12 of 200 columns on the short fixture. Related endings share some winners. Sparse activity alone cannot establish separation. |
| 2. Context cells | Learning cells represent context even in a burst. Related histories may now share a cell with different incoming segments. A downstream synapse sees the cell, so excessive reuse can erase a distinction. |
| 3. Predict before input | Native predictions require connected distal support before the next word. The direct test checks that next word separately. Ranking a later pool measures a longer horizon. Its extra predictions count against next-input precision. |
| 4. Visible surprises | A newly winning unpredicted column still bursts. The allocator chooses where to learn after a miss. It cannot count the miss as a hit. Carried bursts remain in the measurements. |
| 5. Pool with detail | Repeated winners form across “finds” and the ending. The controls test whether learning contributed. Some forecasts can come from the place alone, so necessity of the preceding pool remains open. |
| 6. Separation | Check distinct references, ties and per-ending results. Similar suffixes can differ by just one column. Shared-place performance and unseen combinations remain important tests. |
| 7. Recall after interference | Continuous A/B/A replay checks recovery of A after B. The sentence tests freeze references at the end of each training run. They cannot prove that the original representation survived from pass 60 to 120. |
| 8. Learn boundaries | The word stream has no inserted blanks, resets or sentence flags. Labels, cue positions and sentence lengths are confined to evaluation. The delayed-pooling experiment changes parameters at a scheduled step and is separate from the always-on results. |

## Major algorithm changes since main

- **Sequence memory.** The text profile starts with empty distal segments,
  samples distinct target cells and uses learning cells for matching and
  firing. This prevents duplicate votes and limits ambiguous context during
  bursts. Layer 0 divides 36 synapses into four segments of nine, Layer 1
  divides 120 into twelve of ten. Layer 0 now needs three connected
  hits and decays more slowly. Layer 1 needs nine connected hits and
  starts new synapses above the connection threshold.
- **Allocation during bursts.** Once a cell has no empty slots, a
  previously fired segment with a majority of exact target cells can
  help choose the learning cell. When a new sequence would evict a
  fired pool, both the claim and last firing inform replacement.
  This changes where the layer learns. Predictions still need the
  original number of connected hits.
- **Distal pooling.** Pooling skips sequence claims, protects reinforced
  associations, and can learn a cue from two to five steps back based on
  repeated winners and intervening activity. A confirmed first continuation
  can learn the earlier cue. These are bounded history rules, with no
  general mechanism for arbitrary delays.
- **Proximal pooling.** The pooler limits growth after unconfirmed
  predictions. Under specific overlap and prediction conditions it learns
  bits from the preceding input, maintains existing connections on a
  continuation and limits simultaneous growth on competing columns.
  These rules can change which columns win. They are the most dependent on
  assumptions about input density and short patterns. See the
  [actual conditions](../htm_flow/docs/TEMPORAL_POOLER.md).
- **Evaluation.** The CLI now scores a prediction made before the token
  arrives. The separate horizon-based forecaster lives under diagnostics.
  Neither readout supplies a learning signal to the network.

## What to investigate next

1. **Trace the nine misses in shuffle 31.** At step 4817, compare
   the seven active targets in each of columns 74 and 76 with the
   last correctly predicted farm cue. Separate changed cell identity,
   lost connections and replacement. Inspect the first differing
   distal update. Simply lowering the threshold risks merging histories.
2. **Separate stability from relearning.** Save the pass-60 cell sets,
   target synapses and frozen pool references. At later passes score
   both the old and fresh references. Group the same cue by preceding
   sentence during analysis. Compare the earliest winner changes on
   “fresh” to the overlap and permanence margins of the displaced columns
   and to the Layer 0 input. A different previous sentence can legitimately
   change context even when the current sentence looks identical.
3. **Measure useful memory under competition.** For each replacement,
   record last firing, last correct next-input prediction and claim time.
   Compare recency with confirmed use. Test learning new transitions
   after the original four, then revisit the old ones. A policy that
   keeps everything and cannot learn a new sequence also fails.
4. **Test earlier context and false positives.** Start with the shared
   place fixture. Compare full, repeated-only and fresh-only cue cells,
   and identify which extra predictions also fire for a competing ending.
   Report next-input precision and recall alongside later-pool ranking.
   Test new vocabulary, input densities and delays before adding more
   conditions to the pooling rule.

For each experiment hold layer seeds, stream, training time and scoring
positions fixed across variants. Include pooling off, sequence-only
predictions and the unchanged full model. Preserve per-ending, recognition
and burst checks. Reserve fresh orders and sentence families for validation.
Keep the layer blind to all test labels and scoring windows.
