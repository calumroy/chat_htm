# Runtime Config Overrides

Use `runtime_parameter_schedule` in a config YAML to apply small runtime patches
at specific timesteps during a headless run.

```yaml
runtime_parameter_schedule:
  - at_timestep: 1000
    override: overrides/word_rows_2layer_enable_temporal_pooling.yaml
```

`override` paths are resolved relative to the config file. The example above
loads `configs/overrides/word_rows_2layer_enable_temporal_pooling.yaml` when the
runtime timestep reaches `1000`.

Override files use the same layer order as the main config, but only
hot-swappable values are allowed. Leave unchanged layers as `{}`:

```yaml
layers:
  - {}
  - temporal_pooling:
      enabled: true
      spatial_permanence_inc: 0.04
      active_predict_proximal_scale: 0.25
      prev_predict_proximal_scale: 0.1
      sequence_permanence_inc: 0.2
      sequence_permanence_dec: 0.004
```

`spatial_permanence_inc` is the base TP proximal learning rate. Both scale
settings multiply it.

`active_predict_proximal_scale` strengthens inputs a column already wins for.
It does not create pooling across inputs.

`prev_predict_proximal_scale` teaches a column the input it was predicted for
at `t-1` but lost at `t`. This is the setting that makes one column win across
several sequence positions. See `htm_flow/docs/TEMPORAL_POOLING_CONFIG.md`.

Run it like any other config:

```bash
./build/chat_htm --input tests/test_data/simple_sentences.txt \
  --config configs/word_rows_2layer_delayed_temporal_pooling_text.yaml \
  --steps 2000 --log
```

When the patch applies, the app prints a `[runtime_patch]` line. Runtime
schedules are processed by `TextRuntime::step()`, so they apply in both
headless runs and GUI stepping.
