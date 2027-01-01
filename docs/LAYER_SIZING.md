# Sizing the two-layer network

Use [the two-layer word configuration](../configs/word_rows_2layer_text.yaml)
as a starting point. Temporal pooling is off in the sensory layer and on in
the upper layer. The file has 50 explicit values, down from 69. The omitted
values came from the existing defaults. Loading and serialising both files
gave identical settings with the updated loader.

Use `full` for a receptive field or inhibition dimension that should follow
the network. A numeric value still specifies a local region.

| Setting | What full means |
|---|---|
| overlap.pot_width | Input columns, or lower layer columns times cells per column |
| overlap.pot_height | Input rows, or lower layer rows |
| inhibition.width | Columns in this layer |
| inhibition.height | Rows in this layer |

For a new encoder, set the input rows and columns to its output shape.
The word encoder uses one row per character position and one block per
letter plus padding. With 26 letters and eight bits per block the width is
216. The upper layer follows the sensory output automatically. Saving a
resolved configuration writes numeric sizes. Keep the source YAML if you
want the dimensions to continue following future edits.

Full fields cost memory proportional to the number of columns times
the input area. For large inputs consider local receptive fields.
Check the observed number of distinct learning cells before setting the
activation threshold. Each firing segment needs more connected active
targets than the threshold. Increasing the input width alone does not
guarantee more active targets.

Before trusting a forecast, check how often pools repeat, whether different
patterns form different pools and whether the layer recognises each pool
after intervening inputs. Check next-input precision and recall separately.
