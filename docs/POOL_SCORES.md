# Forecasting the next pool

Generate a fresh [context trace](CONTEXT_TRACE.md) with the engine
pinned on the branch being measured. Run both 120-pass tests. Their
accuracy assertions still fail. The scoring tool reads their trace.

```sh
python3 tools/pool_scores.py "$trace" --reference 120 --split 7
python3 tools/pool_scores.py "$trace" --reference 120 --split 7 --single
```

The scorer freezes prefix and ending references independently at pass
120. Each set contains columns that won at least twice within that part.
The original forecast uses only layer 2 predictive columns before the ending.
The active-cell comparison below uses the same instant.
Use the unique positive best Dice score. Empty sets and ties count as
misses. Learning continues during five scoring passes.

## Can the current active cells identify the sequence?

At the last prefix word, compare the set of active (column, cell) pairs
against two frozen references. Each reference contains the cells active
at least twice in the relevant part of the sentence. Use the same scoring
rule for ties and empty sets. The scorer sees the labels. The network
learns continuously without those labels.

| Readout over 40 presentations | Local | Repeated evidence |
|---|---:|---:|
| Active cells identify prefix | 18 | 23 |
| Prefix identified and later cell pool recognised | 18 | 14 |
| Active cells already match future ending pool | 4 | 7 |
| Future match and later cell pool recognised | 4 | 3 |
| Ending cell pool recognised after seeing it | 34 | 27 |

The prefix match identifies a familiar sequence. It could support a forecast
when that sequence has a unique ending. It cannot establish that a genuinely
ambiguous prefix predicts a particular ending. Direct similarity to the future
pool is a stricter and different question. The local rule produced 4/20
direct matches for order 5 and 0/20 for order 31. Bursts are included.
These saved traces lack a matched pooling-off control, so they cannot
establish how much temporal pooling helped.

## Predictive columns and repeated winners

| Layer 2 across both orders | Local | Repeated evidence |
|---|---:|---:|
| Within-phrase winners retained from previous word | 1054/3840 | 605/3840 |
| Winners retained across the split | 104/480 | 93/480 |
| Winners retained between sentences | 144/456 | 129/456 |
| Endings with repeated winners | 40/40 | 35/40 |
| Recognised ending | 34/40 | 23/40 |
| Correct forecast before ending | 19/40 | 15/40 |
| Correct forecast and subsequent recognition | 18/40 | 14/40 |
| Both pools recognised and forecast correct | 14/40 | 9/40 |

All nine complete successes came from order 5. Order 31 had none.
Retention between sentences exceeded retention within phrases. Adjacent
winners alone cannot establish selective pooling. The optional single-cell
check excludes all multi-cell winners, including bursts and legitimate
multi-cell predictions. It reduced correct early forecasts to 5/40 with
repeated evidence. That check is stricter than the standard chat score.

The [generated tests](https://github.com/calumroy/htm_flow/blob/eeee38202b2cc3990ad5e493bdcc83d0b227d98a/docs/POOL_VALIDATION.md)
exclude bursting columns from pool references using live burst timestamps.
Their forecast and recognition scores must be compared separately.
