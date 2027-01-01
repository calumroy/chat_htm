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
The forecast uses only layer 2 predictions made before the ending starts.
Use the unique positive best Dice score. Empty sets and ties count as
misses. Learning continues during five scoring passes.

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
