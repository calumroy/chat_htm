# Evaluation gate

The gate decides if an engine or config change helps learning in general.
It trains two engines on the same new sentences and compares their scores.
The sentences in `tests/test_data` are not part of it. They are a regression check only.

## Scores

| Score | Meaning | Better |
|---|---|---|
| Forecast | After the first part of a sentence, the predicted top-layer columns match the pool of the correct ending best. A tie or no prediction is a miss. | Higher |
| Next word | The word that the network predicts next is correct. | Higher |
| Burst | Share of active top-layer columns that no cell predicted. | Lower |
| Precision | Share of predicted top-layer columns that become active at the next step. | Higher |

Other scores are reported but do not decide the result. The main one is **context word**.
It is the next-word score for the words that the previous word alone cannot decide.

## Data

| Part | Values |
|---|---|
| Sentence shapes | crossed, phrases, unrelated, natural, framed |
| Sentences per file | 4, 8, 16, 32 |
| Words per sentence | 10 to 14, 20 to 28, 30 |
| Networks | base, twice the columns, twice the cells, one more layer, 10 letters per word |
| Training passes | 20, and 80 on some files |
| Seeds | 123, 7, 2026 |
| Sentence orders | 42, 91, 7 |

- One gate run trains 303 networks. It takes about 30 minutes on 4 cores.
- Natural sentences come from Aesop's fables. The other shapes use a word list in `make_heldout.py`.
- The large files use one seed each, to limit the run time.
- A second set, `final`, uses The Wonderful Wizard of Oz. Score it once, when all work is done.

## Keep or reject rule

The rule was committed in `d1ff1fa`, before any two engines were compared.

1. Pair the runs of both engines by file, network, seed and order.
2. Give each group of data, network and training length the same weight.
3. Treat each file as one independent sample.
4. Keep a change only if forecast, next word, burst or precision improves. The 95% interval must exclude zero.
5. Reject it if any of these four scores gets worse overall. The 95% interval must exclude zero.
6. Reject it if any one shape, size, length, network or training length loses more than 2 points. The 99% interval must exclude zero.

## Fast screen

The screen is a fixed part of the gate. It trains 60 networks in about 5 minutes.
It was chosen from the data layout and the run cost, before any changed engine was scored on it.

- It uses one seed per file.
- On the base network it covers 8 short, 8 long and 16 short sentences, in four shapes.
- With twice the columns and twice the cells it covers 8 short sentences.

The screen decides on one change at a time.

| Result | Rule |
|---|---|
| KEEP | One of the four scores is better and none is worse. The 95% interval must exclude zero. |
| TOO CLOSE | One score is better, and one is worse at 95% but not at 99%. Run the full gate. |
| REJECT | Everything else, including no clear change. |

The full gate runs once on all kept changes together. It reuses the screen runs.

## Baseline for `main`

Chat commit `a2167be`, engine commit `c90a49e`. All values are percent.

| Data | Forecast | Next word | Burst | Precision | Context word |
|---|---:|---:|---:|---:|---:|
| **all** | **19.0** | **48.6** | **28.2** | **33.5** | **27.6** |
| crossed | 12.0 | 59.5 | 23.6 | 36.4 | 3.2 |
| framed | 30.0 | 47.8 | 36.1 | 31.2 | 35.3 |
| natural | 34.8 | 42.4 | 44.3 | 28.3 | 28.1 |
| phrases | 18.9 | 53.7 | 26.3 | 34.1 | 43.4 |
| unrelated | 15.8 | 35.6 | 25.6 | 33.0 | 33.5 |
| 4 sentences | 44.4 | 65.2 | 28.4 | 37.1 | 40.6 |
| 8 sentences | 26.4 | 50.3 | 35.6 | 31.4 | 32.6 |
| 16 sentences | 9.2 | 37.1 | 37.3 | 29.7 | 18.9 |
| 32 sentences | 3.4 | 32.2 | 27.6 | 30.2 | 15.1 |
| 10-14 words | 20.8 | 46.1 | 33.0 | 31.8 | 27.0 |
| 20-28 words | 15.7 | 45.0 | 35.0 | 31.9 | 19.5 |
| 30 words | 13.6 | 46.8 | 23.4 | 37.0 | 17.1 |
| base network | 18.9 | 46.0 | 32.1 | 32.6 | 24.3 |
| twice the columns | 21.4 | 48.9 | 32.2 | 33.1 | 28.2 |
| twice the cells | 18.1 | 52.1 | 33.2 | 32.0 | 32.1 |
| one more layer | 9.2 | 47.6 | 17.0 | 36.5 | 26.3 |
| 10 letters per word | 17.3 | 48.6 | 26.2 | 33.6 | 26.7 |
| 80 passes | 40.7 | 53.6 | 21.1 | 35.6 | 35.2 |

A random forecast scores 11.2%.

## Noise check

The same engine was scored again with seeds 11, 29 and 53. A correct gate must find no change.
It found none, in either direction.

| Score | Seeds 123, 7, 2026 | Seeds 11, 29, 53 | Change | 95% interval |
|---|---:|---:|---:|---:|
| Forecast | 19.0 | 18.3 | -0.7 | -2.0 to +0.7 |
| Next word | 48.6 | 48.6 | 0.0 | -0.4 to +0.4 |
| Burst | 28.2 | 28.6 | -0.4 | -0.8 to +0.1 |
| Precision | 33.5 | 33.5 | 0.0 | -0.2 to +0.2 |

A positive change is better for every score.

The screen failed the same check in one direction. It rejected `main` against `main` on burst, by 1.2 points.
The false results were then counted. The two `main` logs were swapped at random, run by run, many times.
There is no real change in this test, so each result below is false.

| Result | Rate |
|---|---:|
| Screen rejects | 0.8% of 1000 |
| Gate shows a gain | 5.7% of 300 |
| Gate shows an overall loss | 5.7% of 300 |
| Gate shows a loss on one slice | 5.0% of 300 |

These rates are close to the design values, so the rule did not change. The failed check was a chance result.

## Limits

- The false result rates assume that runs with different seeds are independent.
- One slice can move by 3 points from the seed alone. Do not draw conclusions from one slice without its interval.
- The largest network has twice the columns or cells of the base network. Larger networks are not tested.

## Commands

Build the scorer.

```bash
cmake -S . -B build -DCHAT_HTM_BUILD_TOOLS=ON
cmake --build build --target stream_eval
```

Score an engine. Run the same command again to resume a stopped run.

```bash
python3 tools/diagnostics/sweep.py run --engine build/stream_eval --config configs/word_rows_2layer_text.yaml --log new.tsv
```

Add `--screen` to `run` and `compare` to use only the fast screen.

Compare it with `main`. The last line says KEEP or REJECT.

```bash
python3 tools/diagnostics/sweep.py compare tools/diagnostics/baselines/main.tsv new.tsv
```

Run the regression check.

```bash
python3 tools/diagnostics/sweep.py run --set fixtures --engine build/stream_eval --config configs/word_rows_2layer_text.yaml --log fixtures.tsv
python3 tools/diagnostics/sweep.py report tools/diagnostics/baselines/main_fixtures.tsv fixtures.tsv
```
