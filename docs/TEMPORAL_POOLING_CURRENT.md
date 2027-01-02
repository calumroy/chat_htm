# Why the network predicts both endings

**Layer 2 can tell two paths apart and still predict both endings.**
In the first error we traced, four shared cells activated three groups
of connections for the wrong ending. Other cells still represented the
right path. The network predicted all six correct columns and three extra
ones.

## What should the network remember?

Imagine two machines that send different startup signals, then the same
three readings. If one heats up next and the other cools down, the startup
signal matters. If both follow the same cycle from then on, separating
them wastes memory. If the next state is chosen at random, remembering
the startup signal cannot tell the network which state comes next.

Temporal pooling should keep useful activity across several readings.
We want to predict the next features before they arrive. Recognising
them afterwards without a burst is a separate measure. A continuing
feature can stay active without earning another prediction hit.

## Where can information disappear?

The [text investigation](CONTEXT_ALLOCATION.md) showed that different
groups of connections can activate the same cell on different paths.
The next layer sees the active cell. It cannot see which connections
activated it. If the rest of the activity also matches, the next layer
needs to retain an earlier difference.

The [two-layer investigation](../htm_flow/docs/UPPER_PREDICTION.md)
found a second problem. The active cells can differ while a segment
receives enough shared inputs to make a wrong prediction. In that case,
allocating a different lower cell may leave the wrong prediction intact.

## Why keep the current learning rule?

We [tested six allocation rules](../htm_flow/docs/ALLOCATION_TRANSFER.md).
One protected connections that recently made correct predictions.
With that change in layer 1 alone, the network predicted more of the
new winners in layer 1. Layer 2 missed more and made more false forecasts.

| Different endings, 240 decisions | Current | Protect recent success |
|---|---:|---:|
| Layer 1 new winners predicted | 85.5% | 91.8% |
| Layer 2 new winners predicted | 97.8% | 84.4% |
| Layer 2 false forecasts | 212 | 488 |
| Layer 2 new winners that burst | 29 | 206 |

Layer 1 reproduced the same active cells more often when a path
returned after its competitor. Layer 2 reproduced them less often.
Swapping the lower signals for the last seven inputs before the first
extra error left each network's forecast unchanged. Earlier learning
mattered in that case. The trial helped on one larger network and hurt
on others. We kept the existing rule.

A partial match can signal trouble. On a fresh input stream, a segment
that fired with a subset of its earlier successful inputs made 34 wrong
forecasts out of 40 eligible cases. With twice as many columns and the
same number of winners, it made 36 wrong forecasts out of 122. Blocking
every partial match would lose 86 forecasts of columns that won.

## What to investigate next

Trace the inputs to an upper segment from the time it forms. Compare
which cells are present when its prediction succeeds and when it fails.
Check whether cells that distinguish the paths were available, whether
the segment connected to them, and whether those connections survived.
When exactly the same sources predict both outcomes, look further back
for the last useful difference.

Test any proposed distinction on later visits. Include common endings
and random choices. Reject a change that reduces false predictions by
missing familiar continuations or causing more bursts. Test new text,
binary events and noisy motion signals. Vary the training order, network
size and number of shared steps.

Follow the [HTM Flow constitution](../htm_flow/docs/HTM_FLOW_CONSTITUTION.md).
Cells may use their own connections, activity and prediction results.
Only the test may know path names, expected endings or where a sequence
starts. The learner receives a continuous stream without those hints.
