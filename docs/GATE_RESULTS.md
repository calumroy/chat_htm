# Gate results

Each change was tested alone against `main` on the fast screen (60 runs).
[EVALUATION_GATE.md](EVALUATION_GATE.md) gives the scores and the rules.
The logs are in `tools/diagnostics/results`.

All values are changes in percentage points. A positive change is better for every score.
Bold means that the 95% interval excludes zero.

| Change | `htm_flow` commit | Forecast | Next word | Burst | Precision | Result |
|---|---|---:|---:|---:|---:|---|
| Pooling cannot change a segment that sequence memory uses | `94298d9` | +2.1 | 0.0 | **-7.5** | **+3.5** | REJECT |
| Distinct synapse targets | `0625157` | -2.0 | **-28.5** | **-2.1** | **+6.4** | REJECT |
| Distinct synapse targets, thresholds scaled to the live synapses | `5cbb928` | -3.0 | **-8.6** | **-2.6** | **+2.5** | REJECT |

`main` scores 21.6 forecast, 49.1 next word, 35.2 burst and 31.3 precision on the same runs.

## Notes

**Pooling cannot change sequence segments.**
Sequence memory uses more segments over time, so pooling has fewer left. More columns then burst.
The loss is larger with 16 sentences (9.3 points) than with natural sentences (1.3 points).

**Distinct synapse targets.**
A word gives Layer 0 about one distinct cell per letter. A Layer 0 segment fires with more than 7 active synapses.
Short words cannot reach that count without duplicate targets, so Layer 0 burst rises by 36.0 points.
The experiment branch lowers the threshold to 2. That value depends on the word length, so it was not ported.

**Scaled thresholds.**
Each threshold becomes a share of the live synapses. This needs no new setting and does not depend on the word length.
It recovers 19.9 of the 28.5 next-word points, but the result is still worse than `main`.
Assumption: a matched segment fills its empty slots from the current context and slowly mixes contexts. This is not tested yet.

## Experiment branch

The full gate was stopped after 229 of 303 runs. No natural sentences had run yet.
On those runs, `experiment/short-sentence-capacity` is worse than `main`.

| Score | `main` | Experiment branch |
|---|---:|---:|
| Forecast | 15.5 | 2.9 |
| Next word | 50.2 | 39.7 |
| Burst | 24.5 | 90.5 |
| Precision | 34.7 | 33.3 |

The change in precision is not clear. The other three are clear losses.
