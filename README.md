# Chat HTM

Teach an HTM (Hierarchical Temporal Memory) network to learn and predict patterns in simple text.

We want to recognise a sequence and anticipate its continuation using
only the active cells in the upper layer. Compare this with predictive
cells and a control with temporal pooling off. In the lower layer a feature
can persist without a fresh prediction. Measure newly appearing features,
false forecasts and bursts separately. Decoding the exact next word is
a different task. See [sequence tests](docs/POOL_SCORES.md).

## Overview

This project uses [htm_flow](https://github.com/calumroy/htm_flow) to learn patterns in text. Each step encodes one character or word as a Sparse Distributed Representation (SDR) and sends it to the network.

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for a detailed explanation of how everything works.

## Setup

1. Clone the repository with submodules:
```bash
git clone --recurse-submodules <repo-url>
cd chat_htm
```

Or if already cloned:
```bash
git submodule update --init --recursive
```

2. Build:
```bash
./build.sh
```

That handles dependencies, cmake, and compilation in one step. See `./build.sh -h` for options (e.g. `./build.sh Debug`, `./build.sh Release GUI`).

## Usage

All examples assume you are in the project root (not `build/`).

```bash
# Feed a text file to the HTM network
./build/chat_htm --input tests/test_data/hello_world.txt --config configs/small_text.yaml

# With logging to see progress
./build/chat_htm --input tests/test_data/hello_world.txt --config configs/default_text.yaml --epochs 10 --log

# Simple repeating pattern (good for seeing the HTM learn quickly)
./build/chat_htm --input tests/test_data/simple_patterns.txt --config configs/small_text.yaml --epochs 5 --log

# Word-row mode: one word per step, one row per letter position
./build/chat_htm --input tests/test_data/simple_sentences.txt --config configs/word_rows_text.yaml --epochs 20 --log

# Word-row input-swap experiment: train on one sentence stream until t=1000,
# swap to a related stream, stop at t=2000, and print top-layer pooling stats
./build/chat_htm --input tests/test_data/simple_sentences.txt --swap-input tests/test_data/simple_sentences_variant.txt --swap-at 1000 --config configs/word_rows_2layer_text.yaml --steps 2000 --log

# Process a specific number of steps
./build/chat_htm --input tests/test_data/alphabet.txt --config configs/small_text.yaml --steps 500

# List available configs
./build/chat_htm --list-configs
```

### CLI Options

| Flag | Description |
|------|-------------|
| `--input FILE` | Path to a text file (required) |
| `--config FILE` | Path to a YAML config file (required) |
| `--steps N` | Number of characters or words to process (default: entire file) |
| `--epochs N` | Number of passes through the file (default: 1) |
| `--swap-input FILE` | Swap to another input file during the run |
| `--swap-at N` | Timestep for `--swap-input` (default: 1000) |
| `--gui` | Launch the htm_gui visual debugger |
| `--theme MODE` | GUI theme: `light` or `dark` (overrides YAML `gui.theme`) |
| `--log` | Print progress and cumulative next-word or next-character accuracy |
| `--list-configs` | List YAML configs in `configs/` |

## Configuration

YAML config files in `configs/` control both the text encoding and HTM network parameters:

- **`configs/small_text.yaml`** -- Single-layer, 100-bit SDR. Fast for testing.
- **`configs/default_text.yaml`** -- Two-layer, 400-bit SDR. Better capacity.
- **`configs/word_rows_text.yaml`** -- Single-layer word mode. One word per HTM step and one input row per letter position with non-overlapping per-letter bit blocks.
- **`configs/word_rows_2layer_text.yaml`** -- Two layers. Words form a continuous stream across line breaks.

You can create your own configs to experiment with different network sizes, numbers of layers, learning rates, and temporal pooling settings. See the existing configs and [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for details on all parameters.

## Running Tests

```bash
cd build && ctest --output-on-failure
```

[Sentence tests](docs/SENTENCE_CAPACITY.md) ·
[Temporal pooling results](docs/TEMPORAL_POOLING_INVESTIGATION.md) ·
[Constitution review and next work](docs/TEMPORAL_POOLING_FIX_PLAN.md)

## GUI Debugger

The htm_gui Qt6 debugger lets you visualize the HTM network as it processes text -- you can watch column activations, cell predictions, and synapses update in real time.

**You do not need Qt6 installed.** The GUI runs inside a container (podman). The image is built automatically on first use:

```bash
# Launch the GUI (image builds automatically the first time)
./run_gui.sh --input tests/test_data/hello_world.txt --config configs/small_text.yaml

# Force dark theme from CLI
./run_gui.sh --input tests/test_data/hello_world.txt --config configs/small_text.yaml --theme dark

# With logging
./run_gui.sh --input tests/test_data/alphabet.txt --config configs/default_text.yaml --log

# Word-row mode in GUI
./run_gui.sh --input tests/test_data/simple_sentences.txt --config configs/word_rows_text.yaml --epochs 20 --log

# Word-row input-swap experiment in GUI
./run_gui.sh --input tests/test_data/simple_sentences.txt --swap-input tests/test_data/simple_sentences_variant.txt --swap-at 1000 --config configs/word_rows_2layer_text.yaml --log --theme dark

# Your own text file
./run_gui.sh --input mydata.txt --config configs/default_text.yaml --epochs 10
```

When the runtime has text input files, the GUI `Input` dropdown includes the whole file plus each non-empty line as a selectable sentence. With `--swap-input`, both the original and swap file sentences are available, so you can switch streams manually while stepping.

If you have Qt6 installed locally and prefer a native build:
```bash
./build.sh Release GUI
./build/chat_htm --input tests/test_data/hello_world.txt --config configs/default_text.yaml --gui
```

Theme can also be set in YAML and will be used as the default when `--theme` is not provided:

```yaml
gui:
  theme: dark
```

## Project Structure

```
chat_htm/
├── htm_flow/          HTM library (git submodule)
├── src/               Source code
│   ├── main.cpp       CLI entry point
│   ├── encoders/      Character-to-SDR encoding
│   ├── text/          Text file reading and chunking
│   └── runtime/       HTM runtime with text input (GUI-compatible)
├── gui/               Container-based GUI scripts
│   ├── build_image.sh Build the Qt6 container image
│   └── run_gui.sh     Run chat_htm with GUI in the container
├── configs/           YAML configuration files
├── tests/             Unit and integration tests
├── docs/              Architecture documentation
└── CMakeLists.txt     Build configuration
```
