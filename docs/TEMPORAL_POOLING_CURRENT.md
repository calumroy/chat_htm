# Temporal pooling: why the network predicts the wrong ending

2 January 2027

**The network can predict the next step correctly and still lose the
clue it needs two steps later.** We have seen where that clue disappears
in one example. We do not yet know why some changes that help the first
layer make the next layer less accurate.

## What the network needs to remember

Consider two sequences from the [text test](../tests/test_data/sentence_capacity_short_suffix.txt):

- `camp → and → finds → meat`
- `home → and → finds → milk`

Stop after “finds”. Both sequences end in “and finds”. To predict
“meat” or “milk”, the network still needs to know which place it saw.
Predicting both covers the right answer but adds a wrong one every time.
Recognising “milk” after it arrives is easier than predicting it beforehand.

Temporal pooling means keeping some cells active across several inputs.
That gives the network a way to remember the place while it reads the
next words. The challenge is deciding which differences matter.

Imagine two machines that send different startup signals, then the same
three readings. If one heats up next and the other cools down, the startup
signal matters. If both follow the same cycle from then on, they can share
the same cells. Keeping every history separate would waste memory.

## Where the clue disappeared

In [one recorded run](CONTEXT_ALLOCATION.md#what-failed-on-pass-123),
the first layer used different cells for “camp” and “home”. Then:

1. On “and”, cell 89 detected “camp” through one group of connections
   and “home” through another. Both groups correctly predicted “and”.
2. Other cells could see that cell 89 was active. They could not see
   which group had activated it. The other two cells for “and” also
   matched on both paths.
3. On “finds”, both paths again used the same five cells. A prediction
   based only on those cells could no longer distinguish the two places.

This happened on one of five scoring passes. It does not show that the
network permanently forgot either path. It also cannot explain a wrong
forecast made **before** “and”. At that point the upper layer could still
tell the places apart.

## Why we have not changed the learning rule

The lower layer learns which cells to activate for each input. The upper
layer receives those cells and learns patterns across several inputs.
Changing the lower layer changes what the upper layer has to learn.

We [tested six ways to choose cells](../htm_flow/docs/ALLOCATION_TRANSFER.md).
One protected connections that had recently made correct predictions.
It improved early text forecasts from 19 to 23 out of 40.

On a separate test with different endings, that rule also helped the
lower layer. It correctly predicted 91.8% of newly active groups of cells,
up from 85.5%. But with **only the lower rule changed**, the upper layer
made 488 false predictions instead of 212. All six alternatives missed
more of the expected activity and made a higher proportion of wrong
predictions in the upper layer on this test.

## What to investigate next

**First, trace one extra false prediction in the upper layer.** Run the
same inputs twice. Change only the lower rule that protected recent
successes. Keep the upper learning rule, starting conditions and input
order the same. Let both networks keep learning.

1. **Did the same path change?** Show path A, then B, then A again.
   Find the first step where the two runs choose different lower cells
   for learning. Check whether that changes the cells the upper layer
   actually receives. A different internal choice may leave the output
   unchanged.
2. **Did different paths become identical?** Compare A and B just before
   their endings. If the lower layer sends the same cells, work backwards
   to the last step where they differed. Repeat with common endings to
   check when sharing is harmless.
3. **Did the upper layer lose a useful connection?** If the lower signals
   remain distinct and repeat reliably, follow them into the upper layer.
   Check whether it stopped using the old cells, replaced a connection,
   or learned to predict both endings. Compare with pooling switched off.
4. **Does the clue predict the future on new data?** Check later visits
   that were not used to select the clue. Include cases where the same
   history leads to a random ending. No extra cells can predict a random
   choice from that history.

## What would count as a fix?

The network must predict more correct continuations without adding false
alarms or losing familiar paths after learning new ones. Test new text,
binary events and noisy motion signals. Vary the training order, network
size and number of shared steps. Score predictions before the answer
arrives. Check recognition afterwards as a separate result.

Follow the [HTM Flow constitution](../htm_flow/docs/HTM_FLOW_CONSTITUTION.md).
Cells may use their own connections, activity and prediction results.
Only the test may know the path names, expected endings or where a
sequence starts. The learner must work on a continuous stream without
those hints.
