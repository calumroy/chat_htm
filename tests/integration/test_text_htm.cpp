#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <stdexcept>
#include <iostream>
#include <map>
#include <numeric>
#include <optional>
#include <random>
#include <set>
#include <filesystem>
#include <fstream>
#include <memory>

#include <yaml-cpp/yaml.h>

#include <htm_flow/config.hpp>
#include <htm_flow/config_loader.hpp>

#include "../../htm_flow/tools/diagnostics/pool_forecaster.hpp"
#include "encoders/scalar_encoder.hpp"
#include "encoders/word_row_encoder.hpp"
#include "runtime/text_runtime.hpp"
#include "text/text_chunker.hpp"
#include "text/word_chunker.hpp"

using chat_htm::ScalarEncoder;
using chat_htm::TextChunker;
using chat_htm::TextRuntime;
using chat_htm::WordChunker;
using chat_htm::WordRowEncoder;

namespace {

/// Create a small single-layer config suitable for fast integration tests.
htm_flow::HTMRegionConfig make_test_config(int input_rows, int input_cols) {
  htm_flow::HTMLayerConfig layer;
  layer.num_input_rows = input_rows;
  layer.num_input_cols = input_cols;
  layer.num_column_rows = 10;
  layer.num_column_cols = 20;
  layer.pot_width = 10;
  layer.pot_height = 1;
  layer.center_pot_synapses = true;
  layer.connected_perm = 0.3f;
  layer.min_overlap = 2;
  layer.wrap_input = true;
  layer.inhibition_width = 20;
  layer.inhibition_height = 1;
  layer.desired_local_activity = 1;
  layer.spatial_permanence_inc = 0.1f;
  layer.spatial_permanence_dec = 0.05f;
  layer.cells_per_column = 4;
  layer.max_segments_per_cell = 3;
  layer.max_synapses_per_segment = 15;
  layer.activation_threshold = 4;
  layer.sequence_permanence_inc = 0.1f;
  layer.sequence_permanence_dec = 0.05f;
  layer.temp_enabled = false;
  layer.log_timings = false;

  htm_flow::HTMRegionConfig cfg;
  cfg.layers.push_back(layer);
  return cfg;
}

std::filesystem::path write_temp_yaml(const std::string& stem, const std::string& contents) {
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto path = std::filesystem::temp_directory_path() /
                    (stem + "_" + std::to_string(stamp) + ".yaml");
  std::ofstream out(path);
  out << contents;
  out.close();
  return path;
}

std::string test_data_dir() {
#ifdef CHAT_HTM_TEST_DATA_DIR
  return CHAT_HTM_TEST_DATA_DIR;
#else
  return ".";
#endif
}

WordRowEncoder::Params parse_word_row_encoder_params(const std::string& config_path,
                                                     int input_rows,
                                                     int input_cols) {
  WordRowEncoder::Params p;
  p.rows = input_rows;
  p.cols = input_cols;

  YAML::Node root = YAML::LoadFile(config_path);
  if (root["encoder"]) {
    const auto& enc = root["encoder"];
    if (enc["letter_bits"]) {
      p.letter_bits = enc["letter_bits"].as<int>();
    }
    if (enc["alphabet"]) {
      p.alphabet = enc["alphabet"].as<std::string>();
    }
  }

  return p;
}

struct LayerWindowMetrics {
  double mean_burst_fraction = 0.0;
  double mean_retention = 0.0;
  double mean_predictive_fraction = 0.0;
  double mean_learning_fraction = 0.0;
};

LayerWindowMetrics sample_layer_window(TextRuntime& rt, int layer_idx, int steps) {
  LayerWindowMetrics out;
  const auto& layer = rt.region().layer(layer_idx);
  for (int i = 0; i < steps; ++i) {
    const auto previous = layer.active_column_indices();
    rt.step(1);
    const auto snap = layer.snapshot();
    if (!previous.empty()) {
      const auto retained = std::count_if(previous.begin(), previous.end(), [&](int col) {
        return snap.column_cell_masks[col].active != 0;
      });
      out.mean_retention += static_cast<double>(retained) / previous.size();
    }
    const auto& bursts = layer.burst_columns_time();
    const auto& predictions = layer.predict_cells_time();
    const int cells = layer.config().cells_per_column;
    const int active_cols = static_cast<int>(snap.active_column_indices.size());
    EXPECT_GT(active_cols, 0) << "No winners at step " << snap.timestep;
    if (active_cols <= 0) {
      continue;
    }

    int bursting_cols = 0;
    int predictive_cols = 0;
    int learning_cols = 0;
    for (int idx : snap.active_column_indices) {
      if (idx < 0 || idx >= static_cast<int>(snap.column_cell_masks.size())) {
        continue;
      }
      const auto& masks = snap.column_cell_masks[static_cast<std::size_t>(idx)];
      // Several cells can predict correctly without a burst.
      if (bursts[2 * idx] == snap.timestep || bursts[2 * idx + 1] == snap.timestep) {
        ++bursting_cols;
      }
      // Predictions made now apply to the next input.
      for (int cell = 0; cell < cells; ++cell) {
        const int slot = 2 * (idx * cells + cell);
        if (predictions[slot] == snap.timestep - 1 || predictions[slot + 1] == snap.timestep - 1) {
          ++predictive_cols;
          break;
        }
      }
      if (masks.learning != 0) {
        ++learning_cols;
      }
    }

    out.mean_burst_fraction += static_cast<double>(bursting_cols) / static_cast<double>(active_cols);
    out.mean_predictive_fraction += static_cast<double>(predictive_cols) / static_cast<double>(active_cols);
    out.mean_learning_fraction += static_cast<double>(learning_cols) / static_cast<double>(active_cols);
  }

  if (steps > 0) {
    out.mean_burst_fraction /= static_cast<double>(steps);
    out.mean_retention /= steps;
    out.mean_predictive_fraction /= static_cast<double>(steps);
    out.mean_learning_fraction /= static_cast<double>(steps);
  }
  return out;
}

}  // namespace

// ---------------------------------------------------------------------------
// Smoke test: can we create a TextRuntime and step it?
// ---------------------------------------------------------------------------

TEST(TextHTMIntegration, SmokeTestSteps) {
  int rows = 10, cols = 10;
  auto cfg = make_test_config(rows, cols);
  ScalarEncoder::Params ep{.n = rows * cols, .w = 9, .min_val = 0, .max_val = 127};
  ScalarEncoder enc(ep);

  auto chunker = std::make_unique<TextChunker>(
      TextChunker::from_string("abcabcabc"));
  TextRuntime rt(cfg, std::move(chunker), enc, "smoke");

  // Should not throw
  rt.step(20);
  EXPECT_GT(rt.chunker().total_steps(), 0u);
}

// ---------------------------------------------------------------------------
// Verify that the encoder output matches the HTM input dimensions
// ---------------------------------------------------------------------------

TEST(TextHTMIntegration, EncoderDimensionsMatchLayer0) {
  int rows = 10, cols = 10;
  auto cfg = make_test_config(rows, cols);
  ScalarEncoder::Params ep{.n = rows * cols, .w = 9, .min_val = 0, .max_val = 127};
  ScalarEncoder enc(ep);

  auto sdr = enc.encode('a');
  EXPECT_EQ(static_cast<int>(sdr.size()),
            cfg.layers[0].num_input_rows * cfg.layers[0].num_input_cols);
}

// ---------------------------------------------------------------------------
// Feed a simple repeating pattern and verify the network runs
// ---------------------------------------------------------------------------

TEST(TextHTMIntegration, RepeatingPatternRuns) {
  int rows = 10, cols = 10;
  auto cfg = make_test_config(rows, cols);
  ScalarEncoder::Params ep{.n = rows * cols, .w = 9, .min_val = 0, .max_val = 127};
  ScalarEncoder enc(ep);

  // "ababab..." is a simple repeating sequence the HTM should eventually learn.
  auto chunker = std::make_unique<TextChunker>(
      TextChunker::from_string("ababababababababababab"));
  TextRuntime rt(cfg, std::move(chunker), enc, "pattern");

  // Run for multiple passes through the text.
  rt.step(200);

  // At minimum, the network should have processed characters.
  EXPECT_EQ(rt.chunker().total_steps(), 200u);
}

// ---------------------------------------------------------------------------
// Multi-layer region with text input
// ---------------------------------------------------------------------------

TEST(TextHTMIntegration, MultiLayerRuns) {
  int rows = 10, cols = 10;
  auto cfg = make_test_config(rows, cols);

  // Add a second layer
  htm_flow::HTMLayerConfig layer2;
  layer2.num_column_rows = 10;
  layer2.num_column_cols = 20;
  layer2.pot_width = 10;
  layer2.pot_height = 1;
  layer2.center_pot_synapses = true;
  layer2.min_overlap = 2;
  layer2.inhibition_width = 20;
  layer2.desired_local_activity = 1;
  layer2.cells_per_column = 3;
  layer2.max_segments_per_cell = 2;
  layer2.activation_threshold = 3;
  layer2.temp_enabled = false;
  layer2.log_timings = false;
  cfg.layers.push_back(layer2);

  ScalarEncoder::Params ep{.n = rows * cols, .w = 9, .min_val = 0, .max_val = 127};
  ScalarEncoder enc(ep);

  auto chunker = std::make_unique<TextChunker>(
      TextChunker::from_string("hello world "));
  TextRuntime rt(cfg, std::move(chunker), enc, "multilayer");

  // Run several epochs
  rt.step(100);
  EXPECT_EQ(rt.num_layers(), 2);
  EXPECT_EQ(rt.chunker().total_steps(), 100u);
}

// ---------------------------------------------------------------------------
// Load config from YAML file
// ---------------------------------------------------------------------------

TEST(TextHTMIntegration, LoadFromYAML) {
  // Use the small_text.yaml config that ships with the project.
  std::string config_path = test_data_dir() + "/../../configs/small_text.yaml";

  htm_flow::HTMRegionConfig cfg;
  ASSERT_NO_THROW(cfg = htm_flow::load_region_config(config_path));
  EXPECT_GE(cfg.layers.size(), 1u);

  int input_bits = cfg.layers[0].num_input_rows * cfg.layers[0].num_input_cols;
  ScalarEncoder::Params ep{.n = input_bits, .w = 9, .min_val = 0, .max_val = 127};
  ScalarEncoder enc(ep);

  auto chunker = std::make_unique<TextChunker>(
      TextChunker::from_string("test"));
  TextRuntime rt(cfg, std::move(chunker), enc, "yaml_test");
  rt.step(10);
}

TEST(TextHTMIntegration, RuntimePatchFileUpdatesLiveParameters) {
  int rows = 10, cols = 10;
  auto cfg = make_test_config(rows, cols);
  ScalarEncoder::Params ep{.n = rows * cols, .w = 9, .min_val = 0, .max_val = 127};
  ScalarEncoder enc(ep);

  auto chunker = std::make_unique<TextChunker>(TextChunker::from_string("abcabcabc"));
  TextRuntime rt(cfg, std::move(chunker), enc, "runtime_patch");
  rt.step(3);
  ASSERT_EQ(rt.timestep(), 3);

  const auto patch_path = write_temp_yaml(
      "text_runtime_patch",
      R"(layers:
  - spatial_learning:
      permanence_inc: 0.23
    sequence_memory:
      activation_threshold: 8
    temporal_pooling:
      spatial_permanence_inc: 0.07
      active_predict_proximal_scale: 0.8
      prev_predict_proximal_scale: 0.1
)");

  const auto result = rt.apply_runtime_patch_file(patch_path.string());
  ASSERT_TRUE(result.ok) << result.message;
  EXPECT_EQ(rt.timestep(), 3);
  EXPECT_FLOAT_EQ(rt.region().layer(0).config().spatial_permanence_inc, 0.23f);
  EXPECT_EQ(rt.region().layer(0).config().activation_threshold, 8);
  EXPECT_FLOAT_EQ(rt.region().layer(0).config().temp_spatial_permanence_inc, 0.07f);
  EXPECT_FLOAT_EQ(rt.region().layer(0).config().temp_active_predict_proximal_scale, 0.8f);
  EXPECT_FLOAT_EQ(rt.region().layer(0).config().temp_prev_predict_proximal_scale, 0.1f);
}

TEST(TextHTMIntegration, ConfigYAMLLoadsTemporalPoolingProximalReinforcement) {
  const auto config_path = write_temp_yaml(
      "tp_proximal_reinforcement_config",
      R"(layers:
  - input:
      rows: 10
      cols: 10
    columns:
      rows: 10
      cols: 20
    temporal_pooling:
      enabled: true
      spatial_permanence_inc: 0.075
      active_predict_proximal_scale: 0.9
      prev_predict_proximal_scale: 0.1
)");

  htm_flow::HTMRegionConfig cfg;
  ASSERT_NO_THROW(cfg = htm_flow::load_region_config(config_path.string()));
  ASSERT_EQ(cfg.layers.size(), 1u);
  EXPECT_FLOAT_EQ(cfg.layers[0].temp_spatial_permanence_inc, 0.075f);
  EXPECT_FLOAT_EQ(cfg.layers[0].temp_active_predict_proximal_scale, 0.9f);
  EXPECT_FLOAT_EQ(cfg.layers[0].temp_prev_predict_proximal_scale, 0.1f);
}

TEST(TextHTMIntegration, WordRowsModeLearnsSimpleSentenceSequence) {
  // For the word-row encoder:
  // rows = max word length, cols = letter_bits * (alphabet_size + unknown_bucket)
  int rows = 5;
  int cols = 108;  // 4 * (26 + 1)
  auto cfg = make_test_config(rows, cols);

  WordRowEncoder::Params ep;
  ep.rows = rows;
  ep.cols = cols;
  ep.letter_bits = 4;
  ep.alphabet = "abcdefghijklmnopqrstuvwxyz";
  WordRowEncoder enc(ep);

  auto chunker = std::make_unique<WordChunker>(
      WordChunker::from_string("small cat likes warm milk small dog likes warm soup "));
  TextRuntime rt(cfg, std::move(chunker), enc, "word_rows");

  rt.step(600);
  auto snap = rt.region().layer(0).snapshot();
  int predictive_cells = 0;
  for (const auto& masks : snap.column_cell_masks) {
    predictive_cells += (masks.predictive != 0) ? 1 : 0;
  }

  EXPECT_EQ(rt.num_layers(), 1);
  EXPECT_EQ(rt.word_chunker().total_steps(), 600u);
  EXPECT_GT(snap.active_column_indices.size(), 0u);
  EXPECT_GT(predictive_cells, 0);
}

TEST(TextHTMIntegration, RuntimeEnableTemporalPoolingDoesNotSpikeLayer1Bursting) {
  const std::string config_path =
      test_data_dir() + "/../../configs/word_rows_2layer_text.yaml";
  htm_flow::HTMRegionConfig cfg;
  ASSERT_NO_THROW(cfg = htm_flow::load_region_config(config_path));
  ASSERT_EQ(cfg.layers.size(), 2u);
  cfg.layers[0].random_seed = 123u;
  cfg.layers[1].random_seed = 124u;
  cfg.layers[1].temp_enabled = false;
  cfg.layers[1].temp_spatial_permanence_inc = 0.0f;
  cfg.layers[1].temp_sequence_permanence_inc = 0.08f;
  cfg.layers[1].temp_sequence_permanence_dec = 0.01f;

  const auto encoder_params = parse_word_row_encoder_params(
      config_path, cfg.layers[0].num_input_rows, cfg.layers[0].num_input_cols);
  WordRowEncoder enc(encoder_params);
  auto chunker = std::make_unique<WordChunker>(
      WordChunker::from_string("small cat likes warm milk small dog likes warm soup "));
  TextRuntime rt(cfg, std::move(chunker), enc, "word_rows_schedule");

  const int patch_timestep = 1000;
  const int compare_window = 80;
  ASSERT_GT(patch_timestep, compare_window);
  ASSERT_EQ(rt.num_layers(), 2);

  rt.step(patch_timestep - compare_window);
  ASSERT_EQ(rt.timestep(), patch_timestep - compare_window);

  const LayerWindowMetrics before_enable = sample_layer_window(rt, /*layer_idx=*/1, compare_window);
  ASSERT_EQ(rt.timestep(), patch_timestep);

  const auto patch_path = write_temp_yaml(
      "layer1_enable_temporal_pooling",
      R"(layers:
  - {}
  - temporal_pooling:
      enabled: true
      spatial_permanence_inc: 0.01
      sequence_permanence_inc: 0.08
      sequence_permanence_dec: 0.01
)");
  const auto result = rt.apply_runtime_patch_file(patch_path.string());
  ASSERT_TRUE(result.ok) << result.message;
  EXPECT_FLOAT_EQ(rt.region().layer(1).config().temp_spatial_permanence_inc, 0.01f);

  const int post_window = compare_window;
  ASSERT_GT(post_window, 0);

  const LayerWindowMetrics after_enable = sample_layer_window(rt, /*layer_idx=*/1, post_window);

  EXPECT_LE(after_enable.mean_burst_fraction, before_enable.mean_burst_fraction + 0.10)
      << "Layer 1 burst fraction spiked after enabling temporal pooling. before="
      << before_enable.mean_burst_fraction << " after=" << after_enable.mean_burst_fraction;
  EXPECT_GE(after_enable.mean_predictive_fraction, before_enable.mean_predictive_fraction - 0.10)
      << "Layer 1 predictive coverage collapsed after enabling temporal pooling. before="
      << before_enable.mean_predictive_fraction << " after=" << after_enable.mean_predictive_fraction;
  EXPECT_GE(after_enable.mean_learning_fraction, before_enable.mean_learning_fraction - 0.10)
      << "Layer 1 learning coverage collapsed after enabling temporal pooling. before="
      << before_enable.mean_learning_fraction << " after=" << after_enable.mean_learning_fraction;
}

TEST(TextHTMIntegration, DelayedProfilePoolsWithoutSustainedBursting) {
  // 1. Apply the shipped override after 1,000 words. Check the next 100.
  // 2. Keep learning. Compare the last 100 of 2,000 words with the pre-switch window.
  // Pass: retention rises by >=25 percentage points and bursts stay <=10% in both windows.
  const auto dir = test_data_dir() + "/../../configs/";
  const auto path = dir + "word_rows_2layer_delayed_temporal_pooling_text.yaml";
  auto cfg = htm_flow::load_region_config(path);
  ASSERT_EQ(cfg.layers.size(), 2u);
  const auto params = parse_word_row_encoder_params(
      path, cfg.layers[0].num_input_rows, cfg.layers[0].num_input_cols);
  auto words = std::make_unique<WordChunker>(
      WordChunker::from_string("small cat likes warm milk small dog likes warm soup "));
  TextRuntime rt(cfg, std::move(words), WordRowEncoder(params));
  rt.step(900);
  const auto before = sample_layer_window(rt, 1, 100);
  ASSERT_EQ(rt.timestep(), 1000);
  ASSERT_FALSE(rt.region().layer(1).config().temp_enabled);
  const auto result = rt.apply_runtime_patch_file(
      dir + "overrides/word_rows_2layer_enable_temporal_pooling.yaml");
  ASSERT_TRUE(result.ok) << result.message;
  ASSERT_TRUE(rt.region().layer(1).config().temp_enabled);
  const auto start = sample_layer_window(rt, 1, 100);
  rt.step(800);
  const auto late = sample_layer_window(rt, 1, 100);
  std::cout << "Layer 1 retention before/late: " << before.mean_retention << "/" << late.mean_retention
            << " bursts start/late: " << start.mean_burst_fraction << "/" << late.mean_burst_fraction << '\n';
  EXPECT_GE(late.mean_retention, before.mean_retention + 0.25);
  EXPECT_LE(start.mean_burst_fraction, 0.10);
  EXPECT_LE(late.mean_burst_fraction, 0.10);
}

TEST(TextHTMIntegration, AlwaysOnTemporalPoolingDoesNotRaiseLayer1BurstingVsNoTP) {
  const std::string config_path =
      test_data_dir() + "/../../configs/word_rows_2layer_text.yaml";

  htm_flow::HTMRegionConfig cfg_off;
  ASSERT_NO_THROW(cfg_off = htm_flow::load_region_config(config_path));
  ASSERT_EQ(cfg_off.layers.size(), 2u);
  cfg_off.layers[0].random_seed = 123u;
  cfg_off.layers[1].random_seed = 124u;
  cfg_off.layers[1].temp_enabled = false;

  htm_flow::HTMRegionConfig cfg_on = cfg_off;
  cfg_on.layers[1].temp_enabled = true;
  cfg_on.layers[1].temp_spatial_permanence_inc = 0.01f;
  cfg_on.layers[1].temp_sequence_permanence_inc = 0.08f;
  cfg_on.layers[1].temp_sequence_permanence_dec = 0.01f;

  const auto encoder_params = parse_word_row_encoder_params(
      config_path, cfg_on.layers[0].num_input_rows, cfg_on.layers[0].num_input_cols);
  WordRowEncoder enc(encoder_params);

  auto chunker_off = std::make_unique<WordChunker>(
      WordChunker::from_string("small cat likes warm milk small dog likes warm soup "));
  auto chunker_on = std::make_unique<WordChunker>(
      WordChunker::from_string("small cat likes warm milk small dog likes warm soup "));

  TextRuntime rt_off(cfg_off, std::move(chunker_off), enc, "word_rows_tp_off");
  TextRuntime rt_on(cfg_on, std::move(chunker_on), enc, "word_rows_tp_on");

  const int warmup_steps = 900;
  const int measure_steps = 120;
  rt_off.step(warmup_steps);
  rt_on.step(warmup_steps);

  const LayerWindowMetrics off_metrics = sample_layer_window(rt_off, /*layer_idx=*/1, measure_steps);
  const LayerWindowMetrics on_metrics = sample_layer_window(rt_on, /*layer_idx=*/1, measure_steps);

  EXPECT_LE(on_metrics.mean_burst_fraction, off_metrics.mean_burst_fraction + 0.10)
      << "Always-on temporal pooling increased Layer 1 bursting too much. off="
      << off_metrics.mean_burst_fraction << " on=" << on_metrics.mean_burst_fraction;
  EXPECT_GE(on_metrics.mean_predictive_fraction, off_metrics.mean_predictive_fraction - 0.10)
      << "Always-on temporal pooling reduced Layer 1 predictive coverage too much. off="
      << off_metrics.mean_predictive_fraction << " on=" << on_metrics.mean_predictive_fraction;
  EXPECT_GE(on_metrics.mean_learning_fraction, off_metrics.mean_learning_fraction - 0.10)
      << "Always-on temporal pooling reduced Layer 1 learning coverage too much. off="
      << off_metrics.mean_learning_fraction << " on=" << on_metrics.mean_learning_fraction;
}

TEST(TextHTMIntegration, StrongTemporalPoolingDoesNotRaiseLayer1BurstingVsNoTP) {
  const std::string config_path =
      test_data_dir() + "/../../configs/word_rows_2layer_text.yaml";

  htm_flow::HTMRegionConfig cfg_off;
  ASSERT_NO_THROW(cfg_off = htm_flow::load_region_config(config_path));
  ASSERT_EQ(cfg_off.layers.size(), 2u);
  cfg_off.layers[0].random_seed = 123u;
  cfg_off.layers[1].random_seed = 124u;
  cfg_off.layers[1].temp_enabled = false;

  htm_flow::HTMRegionConfig cfg_on = cfg_off;
  cfg_on.layers[1].temp_enabled = true;
  cfg_on.layers[1].temp_spatial_permanence_inc = 0.04f;
  cfg_on.layers[1].temp_sequence_permanence_inc = 0.18f;
  cfg_on.layers[1].temp_sequence_permanence_dec = 0.004f;

  const auto encoder_params = parse_word_row_encoder_params(
      config_path, cfg_on.layers[0].num_input_rows, cfg_on.layers[0].num_input_cols);
  WordRowEncoder enc(encoder_params);

  auto chunker_off = std::make_unique<WordChunker>(
      WordChunker::from_string("small cat likes warm milk small dog likes warm soup "));
  auto chunker_on = std::make_unique<WordChunker>(
      WordChunker::from_string("small cat likes warm milk small dog likes warm soup "));

  TextRuntime rt_off(cfg_off, std::move(chunker_off), enc, "word_rows_tp_off");
  TextRuntime rt_on(cfg_on, std::move(chunker_on), enc, "word_rows_tp_strong");

  const int warmup_steps = 900;
  const int measure_steps = 120;
  rt_off.step(warmup_steps);
  rt_on.step(warmup_steps);

  const LayerWindowMetrics off_metrics = sample_layer_window(rt_off, /*layer_idx=*/1, measure_steps);
  const LayerWindowMetrics on_metrics = sample_layer_window(rt_on, /*layer_idx=*/1, measure_steps);

  EXPECT_LE(on_metrics.mean_burst_fraction, off_metrics.mean_burst_fraction + 0.10)
      << "Strong temporal pooling increased Layer 1 bursting too much. off="
      << off_metrics.mean_burst_fraction << " on=" << on_metrics.mean_burst_fraction;
  EXPECT_GE(on_metrics.mean_predictive_fraction, off_metrics.mean_predictive_fraction - 0.10)
      << "Strong temporal pooling reduced Layer 1 predictive coverage too much. off="
      << off_metrics.mean_predictive_fraction << " on=" << on_metrics.mean_predictive_fraction;
  EXPECT_GE(on_metrics.mean_learning_fraction, off_metrics.mean_learning_fraction - 0.10)
      << "Strong temporal pooling reduced Layer 1 learning coverage too much. off="
      << off_metrics.mean_learning_fraction << " on=" << on_metrics.mean_learning_fraction;
}

namespace {

TEST(TokenDecoder, RequiresUniquePositiveCoverage) {
  chat_htm::TokenDecoder decoder;
  decoder.observe("milk", {1, 2});
  decoder.observe("soup", {2, 3, 4, 5});
  EXPECT_FALSE(decoder.predict([](int) { return false; }));
  EXPECT_FALSE(decoder.predict([](int) { return true; }));
  EXPECT_EQ(decoder.predict([](int col) { return col == 2; }), "milk");
  decoder.observe("milk", {6});
  EXPECT_EQ(decoder.predict([](int col) { return col == 2; }), "soup");
}

TEST(TextHTMIntegration, LineBreaksDoNotChangeLearningOrScoring) {
  // 1. Replay the same words with spaces and line breaks.
  // 2. Compare both streams across six passes.
  // Pass: cell states and scores match. Only the first word is unscored.
  auto cfg = make_test_config(5, 108);
  cfg.layers[0].random_seed = 123;
  auto words = [](const std::string& text) {
    return std::make_unique<WordChunker>(WordChunker::from_string(text));
  };
  TextRuntime flat(cfg, words("cat runs dog sits"), WordRowEncoder({}));
  TextRuntime lines(cfg, words("cat runs.\r\n\n dog sits"), WordRowEncoder({}));
  for (int i = 0; i < 24; ++i) {
    flat.step();
    lines.step();
    EXPECT_EQ(lines.last_word(), flat.last_word());
    EXPECT_EQ(lines.scored_predictions(), i);
    EXPECT_EQ(flat.scored_predictions(), i);
    EXPECT_EQ(lines.prediction_accuracy(), flat.prediction_accuracy());
    const auto a = flat.snapshot();
    const auto b = lines.snapshot();
    ASSERT_EQ(a.timestep, i + 1);
    ASSERT_EQ(b.timestep, a.timestep);
    ASSERT_EQ(a.column_cell_masks.size(), b.column_cell_masks.size());
    for (size_t c = 0; c < a.column_cell_masks.size(); ++c) {
      EXPECT_EQ(a.column_cell_masks[c].active, b.column_cell_masks[c].active);
      EXPECT_EQ(a.column_cell_masks[c].learning, b.column_cell_masks[c].learning);
      EXPECT_EQ(a.column_cell_masks[c].predictive, b.column_cell_masks[c].predictive);
    }
  }
}

TEST(TextHTMIntegration, ScoresNextWordBeforeLearningIt) {
  auto cfg = make_test_config(5, 108);
  cfg.layers[0].random_seed = 123;
  cfg.layers[0].activation_threshold = 1;
  auto words = std::make_unique<WordChunker>(WordChunker::from_string("cat dog"));
  TextRuntime rt(cfg, std::move(words), WordRowEncoder({}));
  rt.step();
  EXPECT_EQ(rt.scored_predictions(), 0);
  auto cat = rt.region().layer(0).active_column_indices();
  rt.step();
  EXPECT_EQ(rt.scored_predictions(), 1);
  EXPECT_EQ(rt.prediction_accuracy(), 0);
  auto dog = rt.region().layer(0).active_column_indices();
  int correct = 0;
  for (int i = 0; i < 40; ++i) {
    const auto before = rt.snapshot();
    const auto hits = [&](const std::vector<int>& cols) {
      return std::count_if(cols.begin(), cols.end(), [&](int col) {
        return before.column_cell_masks[col].predictive != 0;
      });
    };
    ASSERT_FALSE(cat.empty());
    ASSERT_FALSE(dog.empty());
    const auto cat_score = hits(cat) * dog.size();
    const auto dog_score = hits(dog) * cat.size();
    rt.step();
    const bool is_cat = rt.last_word() == "cat";
    correct += is_cat ? cat_score > dog_score : dog_score > cat_score;
    (is_cat ? cat : dog) = rt.region().layer(0).active_column_indices();
    EXPECT_EQ(rt.scored_predictions(), i + 2);
    EXPECT_DOUBLE_EQ(rt.prediction_accuracy(), static_cast<double>(correct) / (i + 2));
  }
  EXPECT_GT(correct, 0);
}

struct Trial {
  int sentences;
  int passes;
  unsigned seed;
  bool pooling = true;
  unsigned order_seed = 42;
  int trace_pass = 0;
};

struct WordProbe {
  std::set<std::vector<int>> patterns;
  int samples = 0;
  int winners = 0;
  int predicted = 0;
  int bursts = 0;

  void record(const htm_flow::HTMLayer& layer) {
    auto cols = layer.active_column_indices();
    std::sort(cols.begin(), cols.end());
    patterns.insert(cols);
    ++samples;
    const auto& times = layer.predict_cells_time();
    const auto& burst = layer.burst_columns_time();
    const int t = layer.timestep();
    const int cells = layer.config().cells_per_column;
    for (int col : cols) {
      ++winners;
      const auto first = times.begin() + 2 * col * cells;
      predicted += std::find(first, first + 2 * cells, t - 1) != first + 2 * cells;
      bursts += burst[2 * col] == t || burst[2 * col + 1] == t;
    }
  }
};

struct ContextProbe {
  std::map<std::vector<std::uint64_t>, std::set<int>> animals;
  std::map<std::vector<std::uint64_t>, std::set<int>> learning;
  int multi = 0;
  int bursts = 0;

  void record(const htm_flow::HTMLayer& layer, int animal) {
    const auto snap = layer.snapshot();
    std::vector<std::uint64_t> active, selected;
    const auto& times = layer.burst_columns_time();
    for (int col = 0; col < layer.num_columns(); ++col) {
      const auto mask = snap.column_cell_masks[col].active;
      active.push_back(mask);
      selected.push_back(snap.column_cell_masks[col].learning);
      if (times[2 * col] == snap.timestep || times[2 * col + 1] == snap.timestep) ++bursts;
      else if (mask && (mask & (mask - 1))) ++multi;
    }
    animals[active].insert(animal);
    learning[selected].insert(animal);
  }

  static int shared(const std::map<std::vector<std::uint64_t>, std::set<int>>& patterns) {
    return std::count_if(patterns.begin(), patterns.end(), [](const auto& state) {
      return state.second.size() > 1;
    });
  }
};

// Unlike single-word patterns, one pool can be a strict subset of another.
// Count extra columns as well as missing ones. Both sets must be sorted.
double pool_similarity(const std::vector<int>& predicted, const std::vector<int>& observed) {
  if (predicted.empty() || observed.empty()) return 0.0;
  const auto hits = std::count_if(predicted.begin(), predicted.end(), [&](int col) {
    return std::binary_search(observed.begin(), observed.end(), col);
  });
  return 2.0 * hits / (predicted.size() + observed.size());
}

int closest_pool(const std::vector<std::vector<int>>& references, const std::vector<int>& columns) {
  int choice = -1;
  double best = 0;
  for (int i = 0; i < static_cast<int>(references.size()); ++i) {
    const double score = pool_similarity(columns, references[i]);
    if (score > best) {
      best = score;
      choice = i;
    } else if (score == best) {
      choice = -1;
    }
  }
  return choice;
}

// Prediction runs before sequence learning and pooling change the synapses.
// Save the connections before the last word of the first phrase arrives.
struct ConnectedSegment {
  int column;
  bool pooling;
  std::vector<int> targets;
  int slot;
};

std::vector<ConnectedSegment> connected_segments(const htm_flow::HTMLayer& layer) {
  const auto& cfg = layer.config();
  std::vector<ConnectedSegment> segments;
  for (int col = 0; col < layer.num_columns(); ++col) {
    for (int cell = 0; cell < cfg.cells_per_column; ++cell) {
      for (int seg = 0; seg < cfg.max_segments_per_cell; ++seg) {
        const auto query = layer.query_distal(col % cfg.num_column_cols, col / cfg.num_column_cols,
                                              cell, seg);
        const int slot = (col * cfg.cells_per_column + cell) * cfg.max_segments_per_cell + seg;
        // Sequence memory may have reclaimed a segment the pooler once used.
        const bool pooling = query.last_temporal_pooling_update >= 0 &&
                             layer.sequence_segments_time()[slot] < 0;
        ConnectedSegment segment{col, pooling, {}, slot};
        for (const auto& syn : query.synapses) {
          if (!syn.connected) continue;
          const int target = syn.dst_column_y * cfg.num_column_cols + syn.dst_column_x;
          segment.targets.push_back(target * cfg.cells_per_column + syn.dst_cell);
        }
        if (!segment.targets.empty()) segments.push_back(std::move(segment));
      }
    }
  }
  return segments;
}

// Read the live network without advancing it or feeding any labels back.
// Each row describes one layer after a step. Distal targets are sampled
// before that step because learning can change them after prediction.
struct ContextTrace {
  std::ofstream out;
  std::vector<ConnectedSegment> before[2];

  ContextTrace() {
    if (const auto path = std::getenv("CHAT_HTM_CONTEXT_TRACE")) {
      out.open(path, std::ios::app);
      if (!out) throw std::runtime_error("Cannot open context trace");
    }
  }

  void capture(const TextRuntime& rt) {
    if (!out.is_open()) return;
    for (int i = 0; i < 2; ++i) before[i] = connected_segments(rt.region().layer(i));
  }

  void record(const TextRuntime& rt, int order, int pass, int id, int word) {
    if (!out.is_open()) return;
    for (int i = 0; i < 2; ++i) {
      const auto& layer = rt.region().layer(i);
      const int width = layer.config().cells_per_column;
      if (width > 64) throw std::runtime_error("Trace masks support up to 64 cells per column");
      const auto snap = layer.snapshot();
      out << order << ' ' << pass << ' ' << id << ' ' << word << ' ' << i << ' '
          << snap.timestep << ' ' << width << ' ' << layer.config().activation_threshold << ' ' << layer.config().max_segments_per_cell;
      for (int col = 0; col < layer.num_columns(); ++col) {
        const auto& m = snap.column_cell_masks[col];
        if (m.active || m.learning || m.predictive)
          out << " c" << col << ',' << m.active << ',' << m.learning << ',' << m.predictive;
      }
      for (const auto& seg : before[i]) {
        out << (seg.pooling ? " p" : " s") << seg.slot;
        for (int target : seg.targets) out << ',' << target;
      }
      out << '\n';
      if (!out) throw std::runtime_error("Context trace write failed");
    }
  }
};

// Recheck the same distal segments with some of the learning cells omitted.
// This does not step the layer, change its synapses or learn a second predictor.
std::vector<int> predicted_columns(const std::vector<ConnectedSegment>& segments,
                                   const std::vector<bool>& context, int threshold) {
  std::vector<int> result;
  for (const auto& segment : segments) {
    if (!result.empty() && result.back() == segment.column) continue;
    const auto support = std::count_if(segment.targets.begin(), segment.targets.end(),
                                       [&](int cell) { return context[cell]; });
    if (support > threshold) result.push_back(segment.column);
  }
  return result;
}

std::vector<int> repeated_columns(const std::vector<int>& counts) {
  std::vector<int> columns;
  for (int col = 0; col < static_cast<int>(counts.size()); ++col) {
    if (counts[col] >= 2) columns.push_back(col);
  }
  return columns;
}

enum class SentenceCheck { Report, LayerZero, BothLayers, ExtendedPooling, Forecast, BothForecasts,
                           ForecastControl, Direct, DirectAccuracy, LearnedPool, EmptyPoolControl };

void check_direct_predictions(TextRuntime& rt, const Trial& trial, const std::vector<int>& stream,
                              const std::vector<int>& lengths, int split, SentenceCheck check) {
  const auto& top = rt.region().layer(1);
  const auto& cfg = top.config();
  ASSERT_TRUE(cfg.use_learning_context);
  ASSERT_TRUE(cfg.unique_sequence_targets);
  const int n = trial.sentences;
  const int training_lines = trial.passes * n;
  const int words_per_pass = std::accumulate(lengths.begin(), lengths.begin() + n, 0);
  // Capture the earlier cue without resetting the network or changing the
  // stream. A different previous sentence can legitimately change the cells.
  std::vector<std::map<int, std::uint64_t>> earlier(n);
  std::vector<int> preceding(n);
  ContextTrace trace;
  if (trial.trace_pass) {
    ASSERT_GT(trial.trace_pass, 1);
    ASSERT_LT(trial.trace_pass, trial.passes);
    rt.step((trial.trace_pass - 1) * words_per_pass);
    for (int j = (trial.trace_pass - 1) * n; j < trial.trace_pass * n; ++j) {
      const int id = stream[j];
      preceding[id] = stream[j - 1];
      int position = 0;
      auto advance = [&](int count) {
        if (!trace.out.is_open()) return rt.step(count);
        for (int j = 0; j < count; ++j) {
          trace.capture(rt);
          rt.step(1);
          trace.record(rt, trial.order_seed, trial.trace_pass, id, ++position);
        }
      };
      advance(split);
      const auto snap = top.snapshot();
      for (int col : top.active_column_indices()) earlier[id][col] = snap.column_cell_masks[col].learning;
      advance(lengths[id] - split);
    }
  }
  rt.step((trial.passes - 1 - trial.trace_pass) * words_per_pass);
  std::vector<std::vector<int>> first(n), second(n);
  std::vector<int> correct(n);
  int recognised_first = 0, recognised_second = 0, empty_start = 0;
  int copied = 0, repeated_only = 0, new_only = 0, both_correct = 0;
  int enough = 0, any_repeated_prediction = 0, target_hits = 0, targets = 0, at_first_word = 0;
  int pooling_hits = 0, sequence_hits = 0, both_hits = 0, no_pooling_segment = 0;
  // Compare the native prediction with both the first input and the whole pool.
  // Measure split sensitivity on the same stream one and two words later.
  int predicted_count = 0, pooling_count = 0;
  int entry_hits = 0, entries = 0;
  int next_hits = 0, next_count = 0, after_first = 0, after_second = 0;
  int below = 0, lost = 0, predicted_below = 0, predicted_lost = 0;
  std::map<int, int> target_overlap, target_potential, winner_overlap;
  ContextProbe lower_split, upper_split, lower_first, upper_first;
  // Count shared winners by position. A column can occur in several
  // pairs, but still counts only once in the scored pool.
  std::map<std::pair<int, int>, int> shared_winners;
  int empty_pools = 0;
  // Replay the identical Layer 0 outputs through a separate spatial
  // control. With zero proximal permanences and no increments it can
  // select columns only via potential overlap and tie breaking. Its
  // predictions are never read or fed back into the trained network.
  auto control_cfg = cfg;
  control_cfg.temp_enabled = false;
  control_cfg.spatial_permanence_inc = 0.0f;
  htm_flow::HTMLayer spatial_control(control_cfg);
  int identical_winners = 0, suffix_steps = 0;
  int pooling_predictions = 0, sequence_predictions = 0, near_threshold = 0;
  int new_bursts = 0, continued_bursts = 0;
  double burst_sum = 0;
  for (int j = training_lines - n; j < static_cast<int>(stream.size()); ++j) {
    const bool scoring = j >= training_lines;
    const int id = stream[j];
    int position = 0;
    const auto advance = [&]() {
      trace.capture(rt);
      rt.step(1);
      trace.record(rt, trial.order_seed, j / n + 1, id, ++position);
      if (!scoring) return;
      const auto& winners = top.active_column_indices();
      const auto& times = top.burst_columns_time();
      ASSERT_FALSE(winners.empty());
      int bursts = 0;
      for (int col : winners) {
        const auto burst_at = [&](int t) {
          return times[2 * col] == t || times[2 * col + 1] == t;
        };
        if (!burst_at(top.timestep())) continue;
        ++bursts;
        if (burst_at(top.timestep() - 1)) ++continued_bursts;
        else ++new_bursts;
      }
      burst_sum += static_cast<double>(bursts) / winners.size();
    };
    std::vector<int> wins(top.num_columns());
    std::vector<std::uint64_t> seen(top.num_columns());
    for (int word = 1; word < split; ++word) {
      advance();
      for (int col : top.active_column_indices()) ++wins[col];
      if (!scoring) continue;
      if (word == 3) empty_start += repeated_columns(wins).empty();
      const auto snap = top.snapshot();
      for (int col : top.active_column_indices()) seen[col] |= snap.column_cell_masks[col].learning;
    }
    std::vector<ConnectedSegment> segments;
    if (scoring) segments = connected_segments(top);
    advance();
    for (int col : top.active_column_indices()) ++wins[col];
    if (trial.trace_pass && !scoring) {
      const auto snap = top.snapshot();
      int columns = 0, masks = 0;
      for (int col : top.active_column_indices()) {
        const auto it = earlier[id].find(col);
        if (it == earlier[id].end()) continue;
        ++columns;
        masks += it->second == snap.column_cell_masks[col].learning;
      }
      std::cout << "Cue passes " << trial.trace_pass << "/" << trial.passes << " ending " << id
                << " preceding endings=" << preceding[id] << "/" << stream[j - 1]
                << " same columns=" << columns << "/" << earlier[id].size()
                << " identical learning masks=" << masks << "/" << columns << '\n';
    }
    // Only trace a tie between identical, nonempty frozen references.
    // Cell identity is diagnostic and never changes the column score.
    const bool collision = scoring && !second[id].empty() &&
                           std::count(second.begin(), second.end(), second[id]) > 1;
    std::vector<std::uint64_t> cue, learned, repeated_cells;
    if (collision) {
      cue.resize(top.num_columns());
      learned.resize(top.num_columns());
      repeated_cells.resize(top.num_columns());
    }
    std::vector<int> prediction;
    std::vector<bool> previous_winners(top.num_columns());
    std::vector<int> pooling_support(top.num_columns(), -1), sequence_support(top.num_columns(), -1);
    if (scoring) {
      lower_split.record(rt.region().layer(0), id);
      upper_split.record(top, id);
      const auto snap = top.snapshot();
      std::vector<bool> all(top.num_columns() * cfg.cells_per_column);
      std::vector<bool> repeated(all.size()), fresh(all.size());
      for (int col = 0; col < top.num_columns(); ++col) {
        const auto& mask = snap.column_cell_masks[col];
        if (mask.predictive) prediction.push_back(col);
        previous_winners[col] = mask.active != 0;
        if (collision) cue[col] = mask.predictive;
        for (int cell = 0; cell < cfg.cells_per_column; ++cell) {
          const auto bit = std::uint64_t{1} << cell;
          if (!(mask.learning & bit)) continue;
          const int index = col * cfg.cells_per_column + cell;
          all[index] = true;
          repeated[index] = (seen[col] & bit) != 0;
          fresh[index] = !repeated[index];
        }
      }
      const auto predict = [&](const std::vector<bool>& cells) {
        return predicted_columns(segments, cells, cfg.activation_threshold);
      };
      ASSERT_EQ(predict(all), prediction) << "Reconstructed prediction differs from Layer 1";
      // The threshold applies to one segment, not the sum across a column.
      for (const auto& segment : segments) {
        auto& best = (segment.pooling ? pooling_support : sequence_support)[segment.column];
        const int count = std::count_if(segment.targets.begin(), segment.targets.end(),
                                        [&](int cell) { return all[cell]; });
        best = std::max(best, count);
      }
      std::vector<int> pooling_cols, sequence_cols;
      for (int col = 0; col < top.num_columns(); ++col) {
        if (pooling_support[col] > cfg.activation_threshold) pooling_cols.push_back(col);
        if (sequence_support[col] > cfg.activation_threshold) sequence_cols.push_back(col);
      }
      predicted_count += prediction.size();
      pooling_count += pooling_cols.size();
      pooling_predictions += closest_pool(second, pooling_cols) == id;
      sequence_predictions += closest_pool(second, sequence_cols) == id;
      const auto from_repeated = predict(repeated);
      enough += std::count(repeated.begin(), repeated.end(), true) > cfg.activation_threshold;
      any_repeated_prediction += !from_repeated.empty();
      recognised_first += closest_pool(first, repeated_columns(wins)) == id;
      const bool hit = closest_pool(second, prediction) == id;
      const bool repeated_hit = closest_pool(second, from_repeated) == id;
      if (!hit && (check == SentenceCheck::Direct || trial.trace_pass)) {
        // Inspect the frozen target before any suffix input changes the segments.
        std::cout << "Miss at step " << top.timestep() << " ending " << id
                  << " best pooling support (column=active targets)";
        if (second[id].empty()) std::cout << " empty reference";
        for (int col : second[id]) std::cout << " " << col << "=" << pooling_support[col];
        std::cout << " required=" << cfg.activation_threshold + 1 << '\n';
      }
      correct[id] += hit;
      repeated_only += repeated_hit;
      both_correct += hit && repeated_hit;
      new_only += closest_pool(second, predict(fresh)) == id;
      copied += closest_pool(second, top.active_column_indices()) == id;
    } else {
      first[id] = repeated_columns(wins);
    }
    std::fill(wins.begin(), wins.end(), 0);
    std::vector<bool> initial(top.num_columns());
    std::vector<std::vector<int>> suffix_winners;
    std::vector<int> overlap(top.num_columns()), potential(top.num_columns());
    for (int word = split + 1; word <= lengths[id]; ++word) {
      advance();
      if (collision) {
        const auto current = top.snapshot();
        for (int col : top.active_column_indices()) {
          const auto cells = current.column_cell_masks[col].learning;
          repeated_cells[col] |= learned[col] & cells;
          learned[col] |= cells;
        }
      }
      if (scoring) {
        auto current = top.active_column_indices();
        std::sort(current.begin(), current.end());
        spatial_control.set_input(rt.region().layer(0).output());
        spatial_control.step();
        auto control = spatial_control.active_column_indices();
        std::sort(control.begin(), control.end());
        identical_winners += current == control;
        ++suffix_steps;
        for (int i = 0; i < static_cast<int>(suffix_winners.size()); ++i) {
          const auto& earlier = suffix_winners[i];
          shared_winners[{i + 1, word - split}] += std::count_if(earlier.begin(), earlier.end(),
              [&](int col) { return std::binary_search(current.begin(), current.end(), col); });
        }
        suffix_winners.push_back(std::move(current));
      }
      if (scoring && word <= split + 2) {
        const auto snap = top.snapshot();
        std::vector<int> later;
        for (int col = 0; col < top.num_columns(); ++col) {
          if (snap.column_cell_masks[col].predictive) later.push_back(col);
          if (word == split + 1) {
            // Drop the fractional tie breaker from the stored pre-learning score.
            const auto query = top.query_proximal(col % cfg.num_column_cols, col / cfg.num_column_cols);
            overlap[col] = static_cast<int>(query.overlap);
            potential[col] = static_cast<int>(query.potential_overlap);
          }
        }
        if (word == split + 1) {
          after_first += closest_pool(second, later) == id;
          lower_first.record(rt.region().layer(0), id);
          upper_first.record(top, id);
          for (int col : top.active_column_indices()) {
            ++winner_overlap[overlap[col]];
            const bool hit = std::binary_search(prediction.begin(), prediction.end(), col);
            if (!previous_winners[col]) {
              ++entries;
              entry_hits += hit;
            }
            next_hits += hit;
            ++next_count;
          }
        } else {
          after_second += closest_pool(second, later) == id;
        }
      }
      for (int col : top.active_column_indices()) {
        ++wins[col];
        if (word == split + 1) initial[col] = true;
      }
    }
    const auto actual = repeated_columns(wins);
    if (!scoring) {
      second[id] = actual;
      continue;
    }
    if (collision) {
      std::cout << "Shared reference, ending " << id << " column=predicted/repeated learning cell masks";
      for (int col : second[id]) std::cout << " " << col << "=" << cue[col] << "/" << repeated_cells[col];
      std::cout << '\n';
    }
    empty_pools += actual.empty();
    recognised_second += closest_pool(second, actual) == id;
    for (int col : actual) {
      at_first_word += initial[col];
      ++target_overlap[overlap[col]];
      ++target_potential[potential[col]];
      if (!initial[col]) {
        const bool predicted = std::binary_search(prediction.begin(), prediction.end(), col);
        if (overlap[col] < cfg.min_overlap) {
          ++below;
          predicted_below += predicted;
        } else {
          ++lost;
          predicted_lost += predicted;
        }
      }
      ++targets;
      target_hits += std::binary_search(prediction.begin(), prediction.end(), col);
      const bool pooled = pooling_support[col] > cfg.activation_threshold;
      const bool sequence = sequence_support[col] > cfg.activation_threshold;
      pooling_hits += pooled;
      sequence_hits += sequence;
      both_hits += pooled && sequence;
      no_pooling_segment += pooling_support[col] < 0;
      near_threshold += pooling_support[col] == cfg.activation_threshold;
    }
  }
  const int trials = static_cast<int>(stream.size()) - training_lines;
  const double mean_bursts = burst_sum / ((trials / n) * words_per_pass);
  const auto [shortest, longest] = std::minmax_element(lengths.begin(), lengths.begin() + n);
  std::cout << "Frozen suffix winners by ending";
  for (int i = 0; i < n; ++i) {
    std::cout << " [" << i << "]";
    for (int col : second[i]) std::cout << " " << col;
  }
  std::cout << '\n';
  std::cout << "Suffix length=" << *shortest - split;
  if (*longest != *shortest) std::cout << ".." << *longest - split;
  std::cout << " same winners as spatial control=" << identical_winners << "/" << suffix_steps
            << " empty pools=" << empty_pools << "/" << trials
            << " shared winners by position pair";
  int pair_count = 0;
  for (const auto& [positions, count] : shared_winners) {
    std::cout << " " << positions.first << "-" << positions.second << "=" << count;
    pair_count += count;
  }
  std::cout << '\n';
  EXPECT_GE(pair_count, targets);
  EXPECT_EQ(suffix_steps, (trials / n) * words_per_pass - trials * split);
  std::cout << "At split: L0/L1 learning patterns=" << lower_split.learning.size()
            << "/" << upper_split.learning.size()
            << " shared across endings=" << ContextProbe::shared(lower_split.learning)
            << "/" << ContextProbe::shared(upper_split.learning) << '\n';
  std::cout << "First word: predicted winners=" << next_hits << "/" << next_count
            << " distinct active patterns L0/L1=" << lower_first.animals.size() << "/" << upper_first.animals.size()
            << " below minimum=" << below << " predicted below=" << predicted_below
            << " lost above minimum=" << lost << " predicted losers=" << predicted_lost
            << " match after first/second word=" << after_first << "/" << after_second
            << " target overlap (count:frequency)";
  for (auto [value, count] : target_overlap) std::cout << " " << value << ":" << count;
  std::cout << " target potential";
  for (auto [value, count] : target_potential) std::cout << " " << value << ":" << count;
  std::cout << " winner overlap";
  for (auto [value, count] : winner_overlap) std::cout << " " << value << ":" << count;
  std::cout << '\n';
  // Later pool hits are extra predictions when judged against the next input.
  std::cout << "Entry precision=" << entry_hits << "/" << entry_hits + predicted_count - next_hits
            << " entry recall=" << entry_hits << "/" << entries
            << " full precision=" << next_hits << "/" << predicted_count
            << " recall=" << next_hits << "/" << next_count
            << " new/continued bursts over scoring stream=" << new_bursts << "/" << continued_bursts << '\n';
  std::cout << "Predicted columns=" << predicted_count << " by pooling=" << pooling_count
            << " outside first word=" << predicted_count - next_hits
            << " outside actual pool=" << predicted_count - target_hits << '\n';
  EXPECT_EQ(below + lost + at_first_word, targets);
  if (check == SentenceCheck::LearnedPool) {
    EXPECT_LT(identical_winners, suffix_steps);
    EXPECT_EQ(empty_pools, 0);
    EXPECT_GT(shared_winners[std::make_pair(2, 3)], 0);
  }
  if (check == SentenceCheck::DirectAccuracy || check == SentenceCheck::LearnedPool) {
    for (int i = 0; i < n; ++i) EXPECT_GE(correct[i], 4) << "ending index " << i;
    EXPECT_GT(pooling_predictions, copied);
    EXPECT_GT(pooling_predictions, sequence_predictions);
    EXPECT_GE(pooling_predictions, 4 * n);
    EXPECT_GT(entries, 0);
    EXPECT_GE(entry_hits, 0.9 * entries);
  }
  std::cout << "Direct prediction, pooling=" << trial.pooling << " order=" << trial.order_seed
            << " seed=" << trial.seed << " passes=" << trial.passes
            << " trials=" << trials << " empty after verb=" << empty_start
            << " recognised first/second=" << recognised_first << "/" << recognised_second
            << " predicted=" << std::accumulate(correct.begin(), correct.end(), 0)
            << " copied=" << copied
            << " repeated cells above threshold=" << enough
            << " repeated cells fired a segment=" << any_repeated_prediction
            << " repeated only=" << repeated_only << " new only=" << new_only
            << " correct with both full and repeated=" << both_correct
            << " target columns predicted=" << target_hits << "/" << targets
            << " by pooling=" << pooling_hits << " by sequence=" << sequence_hits
            << " by both=" << both_hits << " no connected pooling segment=" << no_pooling_segment
            << " one short=" << near_threshold << " pooling alone correct=" << pooling_predictions
            << " sequence alone correct=" << sequence_predictions << " bursts=" << mean_bursts
            << " active on first word=" << at_first_word << " correct by ending:";
  for (int hits : correct) std::cout << " " << hits;
  std::cout << '\n';
  EXPECT_EQ(recognised_first, trials);
  if (check == SentenceCheck::EmptyPoolControl && !trial.pooling) {
    // Only this negative control expects an empty reference and no hits.
    EXPECT_EQ(identical_winners, suffix_steps);
    EXPECT_EQ(empty_pools, trials);
    EXPECT_EQ(targets, 0);
    EXPECT_EQ(recognised_second, 0);
    for (int hits : correct) EXPECT_EQ(hits, 0);
  } else {
    EXPECT_EQ(recognised_second, trials);
    EXPECT_GT(targets, at_first_word);
  }
  EXPECT_EQ(target_hits, pooling_hits + sequence_hits - both_hits);
  EXPECT_LE(mean_bursts, 0.10);
  if (!trial.pooling) EXPECT_EQ(no_pooling_segment, targets);
}

void run_sentence_trials(const std::string& filename, const std::vector<Trial>& trials,
                         SentenceCheck check = SentenceCheck::Report, int cue_words = 2) {
  const auto path = test_data_dir() + "/../../configs/word_rows_2layer_text.yaml";
  auto cfg = htm_flow::load_region_config(path);
  ASSERT_EQ(cfg.layers.size(), 2u);
  const WordRowEncoder encoder(parse_word_row_encoder_params(
      path, cfg.layers[0].num_input_rows, cfg.layers[0].num_input_cols));
  std::ifstream file(test_data_dir() + "/" + filename);
  ASSERT_TRUE(file) << filename;
  std::vector<std::string> lines;
  std::vector<std::string> final_words;
  const bool direct = check == SentenceCheck::Direct || check == SentenceCheck::DirectAccuracy ||
                      check == SentenceCheck::LearnedPool || check == SentenceCheck::EmptyPoolControl;
  std::vector<int> lengths;
  int length = 0;
  for (std::string line; std::getline(file, line); ) {
    const auto words = WordChunker::from_string(line).words();
    ASSERT_GE(words.size(), 5u);
    if (lines.empty()) length = static_cast<int>(words.size());
    if (!direct) {
      ASSERT_EQ(words.size(), static_cast<size_t>(length));
    }
    lengths.push_back(static_cast<int>(words.size()));
    ASSERT_GE(lengths.back() - cue_words, 3);
    lines.push_back(line);
    final_words.push_back(words.back());
  }
  ASSERT_EQ(std::set<std::string>(final_words.begin(), final_words.end()).size(), lines.size());
  ASSERT_GE(cue_words, 2);
  ASSERT_FALSE(lines.empty());
  for (const auto& trial : trials) {
    const auto& [n, train, seed, pooling, order_seed, trace_pass] = trial;
    SCOPED_TRACE(filename + " order " + std::to_string(order_seed));
    ASSERT_GE(static_cast<int>(lines.size()), n);
    cfg.layers[0].random_seed = seed;
    cfg.layers[1].random_seed = seed + 1;
    cfg.layers[1].temp_enabled = pooling;
    std::mt19937 rng(order_seed);
    std::vector<int> order(n), stream;
    std::iota(order.begin(), order.end(), 0);
    std::string text;
    for (int pass = 0; pass < train + 5; ++pass) {
      // Use the same evaluation order for both training lengths.
      if (pass == train) {
        rng.seed(43);
        std::iota(order.begin(), order.end(), 0);
      }
      std::shuffle(order.begin(), order.end(), rng);
      for (int i : order) {
        stream.push_back(i);
        text += lines[i] + ' ';
      }
    }
    TextRuntime rt(cfg, std::make_unique<WordChunker>(WordChunker::from_string(text)),
                   encoder, "sentence_capacity");
    if (direct) {
      check_direct_predictions(rt, trial, stream, lengths, cue_words, check);
      continue;
    }
    const auto& top = rt.region().layer(1);
    const bool check_forecast = check == SentenceCheck::Forecast || check == SentenceCheck::BothForecasts;
    std::optional<htm_flow::diagnostics::PoolForecaster> forecast, top_forecast;
    if (check_forecast || check == SentenceCheck::ForecastControl) {
      forecast.emplace(rt.region().layer(0), top, length - cue_words);
      top_forecast.emplace(top, top, length - cue_words);
    }
    // Train on every step, including windows that cross between lines.
    // Freeze the associations before the first evaluation word.
    const auto advance = [&]() {
      rt.step(1);
      if (forecast && rt.timestep() <= train * n * length) {
        forecast->observe();
        top_forecast->observe();
      }
    };
    for (int i = 0; i < (train - 1) * n * length; ++i) advance();
    chat_htm::TokenDecoder endings[2];
    int ties[2] = {};
    int no_match[2] = {};
    std::vector<std::vector<int>> correct(2, std::vector<int>(n));
    std::map<std::string, WordProbe> probes;
    std::vector<ContextProbe> context(length - cue_words - 1);
    ContextProbe animal_cells;
    std::vector<std::vector<int>> pools(n);
    std::vector<int> early_endings(n);
    std::vector<int> pool_hits(n), endpoint_hits(n);
    std::vector<int> top_hits(n), top_endpoints(n);
    double pool_f1 = 0.0, top_f1 = 0.0;
    int early_sequences = 0;
    int carried_pools = 0;
    int recalled_sequences = 0;
    int carried_endings = 0;
    int empty_pools = 0;
    double burst_sum = 0.0;
    for (int j = (train - 1) * n; j < (train + 5) * n; ++j) {
      const int expected = stream[j];
      const auto step = [&]() {
        advance();
        if (j >= train * n) {
          const auto& layer = rt.region().layer(1);
          const auto& winners = layer.active_column_indices();
          const auto& times = layer.burst_columns_time();
          ASSERT_FALSE(winners.empty());
          const auto bursts = std::count_if(winners.begin(), winners.end(), [&](int col) {
            return times[2 * col] == layer.timestep() || times[2 * col + 1] == layer.timestep();
          });
          burst_sum += static_cast<double>(bursts) / winners.size();
        }
        if (n == 3 && j >= train * n) {
          probes[rt.last_word()].record(rt.region().layer(0));
        }
      };
      step();  // small
      step();  // animal
      if (j >= train * n) animal_cells.record(rt.region().layer(0), expected);
      for (int i = 2; i < cue_words; ++i) step();
      htm_flow::diagnostics::PoolForecaster::Forecast future, from_top;
      if (j >= train * n) {
        const auto snap = top.snapshot();
        std::vector<int> predicted, active;
        for (int col = 0; col < top.num_columns(); ++col) {
          if (snap.column_cell_masks[col].predictive) predicted.push_back(col);
          if (snap.column_cell_masks[col].active) active.push_back(col);
        }
        early_sequences += closest_pool(pools, predicted) == expected;
        carried_pools += closest_pool(pools, active) == expected;
      }
      if (forecast && j >= train * n) {
        future = forecast->predict();
        from_top = top_forecast->predict();
        pool_hits[expected] += closest_pool(pools, future.pool) == expected;
        top_hits[expected] += closest_pool(pools, from_top.pool) == expected;
        const auto correct_endpoint = [&](const std::vector<int>& endpoint) {
          return endings[1].predict([&](int col) {
            return std::binary_search(endpoint.begin(), endpoint.end(), col);
          }) == final_words[expected];
        };
        endpoint_hits[expected] += correct_endpoint(future.endpoint);
        top_endpoints[expected] += correct_endpoint(from_top.endpoint);
      }
      std::map<int, int> suffix;
      for (int pos = 0; pos < length - cue_words - 1; ++pos) {
        step();
        for (int col : top.active_column_indices()) ++suffix[col];
        if (j >= train * n) {
          context[pos].record(rt.region().layer(0), expected);
          if (pos == length - cue_words - 3) {
            const auto snap = top.snapshot();
            const auto choice = endings[1].predict([&](int col) {
              return snap.column_cell_masks[col].predictive != 0;
            });
            early_endings[expected] += choice == final_words[expected];
            const auto carried = endings[1].predict([&](int col) {
              return snap.column_cell_masks[col].active != 0;
            });
            carried_endings += carried == final_words[expected];
          }
        }
      }
      if (j >= train * n) {
        for (int l = 0; l < 2; ++l) {
          const auto snap = rt.region().layer(l).snapshot();
          bool any = false;
          const auto choice = endings[l].predict([&](int col) {
            const bool predicted = snap.column_cell_masks[col].predictive != 0;
            any |= predicted;
            return predicted;
          });
          if (!any) ++no_match[l];
          else if (!choice) ++ties[l];
          else correct[l][expected] += *choice == rt.word_chunker().peek();
        }
      }
      step();
      // Compare the forecast with what we can recognise after the words arrive.
      for (int col : top.active_column_indices()) ++suffix[col];
      std::vector<int> repeated;
      for (const auto& [col, count] : suffix) {
        if (count >= 2) repeated.push_back(col);
      }
      if (j < train * n) {
        empty_pools += repeated.empty();
        pools[expected] = repeated;
        for (int l = 0; l < 2; ++l) {
          const auto& cols = rt.region().layer(l).active_column_indices();
          ASSERT_FALSE(cols.empty());
          endings[l].observe(rt.last_word(), cols);
        }
      } else {
        if (forecast) {
          pool_f1 += pool_similarity(future.pool, repeated);
          top_f1 += pool_similarity(from_top.pool, repeated);
        }
        recalled_sequences += closest_pool(pools, repeated) == expected;
      }
    }
    const int early_hits = std::accumulate(early_endings.begin(), early_endings.end(), 0);
    const double mean_bursts = burst_sum / (n * 5 * length);
    const int forecasts = std::accumulate(pool_hits.begin(), pool_hits.end(), 0);
    pool_f1 /= n * 5;
    top_f1 /= n * 5;
    std::cout << filename << " TP=" << pooling << " order_seed=" << order_seed;
    if (forecast) {
      std::cout << " diagnostic horizon=" << length - cue_words
              << " forecast=" << forecasts << "/" << n * 5 << " pool F1=" << pool_f1
              << " endpoint=" << std::accumulate(endpoint_hits.begin(), endpoint_hits.end(), 0)
              << "/" << n * 5 << " L1-only=" << std::accumulate(top_hits.begin(), top_hits.end(), 0)
              << "/" << n * 5 << " L1-only F1=" << top_f1
              << " L1-only endpoint=" << std::accumulate(top_endpoints.begin(), top_endpoints.end(), 0)
              << "/" << n * 5;
    }
    std::cout << " one-step vs pool=" << early_sequences << "/" << n * 5
              << " carried vs pool=" << carried_pools << "/" << n * 5
              << " observed suffix=" << recalled_sequences << "/" << n * 5
              << " empty training pools=" << empty_pools << "/" << n
              << " ending two steps ahead=" << early_hits << "/" << n * 5
              << " carried winners=" << carried_endings << "/" << n * 5
              << " mean burst fraction=" << mean_bursts << '\n';
    if (check == SentenceCheck::ForecastControl) continue;
    if (check_forecast) {
      EXPECT_EQ(empty_pools, 0);
      EXPECT_GE(recalled_sequences, 4 * n);
      EXPECT_GE(forecasts, 4 * n);
      EXPECT_GT(forecasts, early_sequences);
      EXPECT_GT(forecasts, carried_pools);
      EXPECT_GE(pool_f1, 0.8);
      if (check == SentenceCheck::BothForecasts) EXPECT_GE(top_f1, 0.8);
      EXPECT_LE(mean_bursts, 0.10);
      for (int i = 0; i < n; ++i) {
        SCOPED_TRACE(final_words[i]);
        EXPECT_GE(pool_hits[i], 4);
        EXPECT_GE(endpoint_hits[i], 4);
        if (check == SentenceCheck::BothForecasts) {
          EXPECT_GE(top_hits[i], 4);
          EXPECT_GE(top_endpoints[i], 4);
        }
      }
      continue;
    }
    if (check == SentenceCheck::ExtendedPooling) {
      EXPECT_EQ(empty_pools, 0);
      EXPECT_GE(recalled_sequences, 4 * n);
      EXPECT_GE(early_hits, 4 * n);
      EXPECT_GT(early_hits, carried_endings);
      EXPECT_LE(mean_bursts, 0.10);
    }
    std::cout << "L0 animal learning patterns=" << animal_cells.learning.size()
              << " shared=" << ContextProbe::shared(animal_cells.learning) << '\n';
    for (int i = 0; i < length - cue_words - 1; ++i) {
      const auto& pos = context[i];
      std::cout << "L0 word=" << i + cue_words + 1 << " learning patterns=" << pos.learning.size()
                << " shared=" << ContextProbe::shared(pos.learning)
                << " shared active patterns=" << ContextProbe::shared(pos.animals) << " bursts=" << pos.bursts
                << " multi-cell winners=" << pos.multi << '\n';
      if (check != SentenceCheck::Report) {
        EXPECT_EQ(ContextProbe::shared(pos.animals), 0);
        EXPECT_EQ(ContextProbe::shared(pos.learning), 0);
        if (check == SentenceCheck::BothLayers) EXPECT_EQ(pos.bursts, 0);
      }
    }
    if (check != SentenceCheck::Report) {
      for (int i = 0; i < n; ++i) {
        SCOPED_TRACE(final_words[i]);
        EXPECT_GE(correct[0][i], 4);
        if (check == SentenceCheck::BothLayers) {
          EXPECT_GE(correct[1][i], 4);
          EXPECT_GE(early_endings[i], 4);
        }
      }
    }
    if (!probes.empty()) std::cout << filename << " Layer 0, passes=" << train << '\n';
    for (const auto& [word, probe] : probes) {
      std::cout << word << " patterns=" << probe.patterns.size() << "/" << probe.samples
                << " predicted=" << probe.predicted << "/" << probe.winners
                << " bursts=" << probe.bursts << " example winners:";
      for (int col : *probe.patterns.begin()) std::cout << ' ' << col;
      std::cout << '\n';
    }
    for (int l = 0; l < 2; ++l) {
      std::cout << "sentences=" << n << " passes=" << train << " seed=" << seed
                << " layer=" << l << " correct out of 5:";
      for (int hits : correct[l]) std::cout << ' ' << hits;
      std::cout << " ties=" << ties[l] << " no_match=" << no_match[l];
      std::cout << (*std::min_element(correct[l].begin(), correct[l].end()) >= 4
                        ? " learned" : " missed") << std::endl;
    }
  }
}

TEST(TextHTMIntegration, DISABLED_ShortSentenceCapacity) {
  /*
  Can the network use the animal to predict the word after "likes warm"?

  Steps:
  1. Train a fresh network on each set. Shuffle the sentences every pass.
  2. Record each ending's winning columns on the last training pass.
  3. Score predictions before showing each ending on five more passes.

  Pass for each layer: predict every ending correctly at least four times.
  Report misses without stopping the experiment.
  */
  run_sentence_trials("sentence_capacity.txt",
                      {{2, 20, 123}, {3, 20, 123}, {4, 20, 123}, {6, 20, 123},
                       {8, 20, 123}, {2, 60, 123}, {3, 60, 123},
                       {2, 20, 456, true, 91}, {3, 20, 456, true, 91}});
}

TEST(TextHTMIntegration, DISABLED_ShortSentenceCapacityControl) {
  /*
  Can the network predict the ending from the word immediately before it?

  Steps:
  1. Give each ending a different cue: cold milk, warm soup, raw meat, dry corn.
  2. Repeat the same training and scoring for two, three and four sentences.

  Pass for each layer: predict every ending correctly at least four times out of five.
  */
  run_sentence_trials("sentence_capacity_control.txt", {{2, 20, 123}, {3, 20, 123}, {4, 20, 123}});
}

TEST(TextHTMIntegration, DISABLED_ThreeSentenceDiagnosis) {
  run_sentence_trials("sentence_capacity.txt", {{3, 20, 123, false}, {3, 20, 123},
                                               {3, 60, 123}, {3, 20, 456, true, 91}});
  run_sentence_trials("sentence_capacity_control.txt", {{3, 20, 123}});
}

TEST(TextHTMIntegration, DISABLED_LongerSentenceDiagnosis) {
  // 1. Separate the animal and ending with five shared words.
  // 2. Test four endings that depend on both the animal and the verb.
  // Pass per layer: at least four correct predictions per ending in five trials.
  run_sentence_trials("sentence_capacity_long.txt", {{3, 20, 123}, {3, 20, 123, true, 91}});
  run_sentence_trials("sentence_capacity_pairs.txt", {{4, 20, 123}, {4, 20, 123, true, 91}},
                      SentenceCheck::Report, 3);
  run_sentence_trials("sentence_capacity.txt", {{4, 20, 123}});
}

TEST(TextHTMIntegration, LayerZeroKeepsAnimalContextsSeparate) {
  // 1. Train on three shuffled sentences without marking sentence boundaries.
  // 2. Compare active and learning cells at both shared words.
  // Pass: no shared patterns across animals and at least 4/5 per ending.
  run_sentence_trials("sentence_capacity.txt", {{3, 20, 123}}, SentenceCheck::LayerZero);
}

TEST(TextHTMIntegration, ExtendedPoolingKeepsTwoStepPredictions) {
  // 1. Train on three shuffled sentences for 60 passes without resets.
  // 2. Rank the endings after "likes" over five more passes.
  // Pass: all pools form. Recall and two-step scores are >=12/15.
  // Layer 1 beats carried winners and bursts <=10%.
  // Layer 0 keeps the contexts separate and scores >=4/5 for each ending.
  run_sentence_trials("sentence_capacity.txt", {{3, 60, 123}}, SentenceCheck::ExtendedPooling);
}

TEST(TextHTMIntegration, DISABLED_ForecastsThreeWordsAfterAnimal) {
  // 1. Train on all overlapping three-word windows. Freeze the forecast.
  // 2. Predict after the animal, before "likes warm" and the final word.
  // Pass: >=4/5 per pool and ending, mean pool F1 >=0.8 and bursts <=10%.
  run_sentence_trials("sentence_capacity.txt", {{3, 60, 123}, {3, 60, 123, true, 91}},
                      SentenceCheck::Forecast);
}

TEST(TextHTMIntegration, DISABLED_ForecastsAcrossFiveSharedWords) {
  // 1. Shuffle the sentences and train on every six-word window.
  // 2. Predict the pool and the ending before the five shared words arrive.
  // Pass: >=4/5 per pool and ending, mean pool F1 >=0.8 and bursts <=10%.
  run_sentence_trials("sentence_capacity_long.txt", {{3, 60, 123}, {3, 60, 123, true, 91}},
                      SentenceCheck::Forecast);
}

TEST(TextHTMIntegration, DISABLED_ForecastsFourWordsFromAnimalAndVerb) {
  // 1. Train on two animals crossed with two verbs.
  // 2. Predict before "fresh food near" and the place name.
  // Pass in both orders: >=4/5 per pool and ending, mean F1 >=0.8 and bursts <=10%.
  run_sentence_trials("sentence_capacity_pairs.txt", {{4, 20, 123}, {4, 20, 123, true, 91}},
                      SentenceCheck::Forecast, 3);
}

TEST(TextHTMIntegration, DISABLED_ForecastsEightWordsFromAnimalAndVerb) {
  // 1. Train on four eleven-word sentences. Neither cue alone gives the answer.
  // 2. Predict after the verb using Layer 0 and then Layer 1 as context.
  // Pass for both layers and orders: >=4/5 per pool and ending, F1 >=0.8 and bursts <=10%.
  run_sentence_trials("sentence_capacity_complex.txt", {{4, 20, 123}, {4, 20, 123, true, 91}},
                      SentenceCheck::BothForecasts, 3);
}

TEST(TextHTMIntegration, RecognisesBothPhrasesWithoutSustainedBursting) {
  // 1. Record Layer 1 predictions after the place, before "and then finds ...".
  // 2. Check the same segments with repeated learning cells only, then without them.
  // 3. Count predictions from pooling and sequence segments separately.
  // Require >=4/5 for each ending, a pooling advantage, >=90% next-word
  // newly active winner recall and <=10% bursts. No external forecaster runs here.
  run_sentence_trials("sentence_capacity_complex.txt", {{4, 20, 123}, {4, 20, 123, true, 91}},
                      SentenceCheck::DirectAccuracy, 7);
}

TEST(TextHTMIntegration, DISABLED_DirectSharedPlaceDiagnosis) {
  // The word before the split is identical. Only earlier context distinguishes the endings.
  run_sentence_trials("sentence_capacity_shared_place.txt", {{4, 20, 123}, {4, 20, 123, true, 91}},
                      SentenceCheck::Direct, 7);
}

TEST(TextHTMIntegration, PredictsLongerSuffixBeforeFirstWord) {
  // Same split, thresholds and scoring as the four-word suffix.
  run_sentence_trials("sentence_capacity_long_suffix.txt", {{4, 20, 123}, {4, 20, 123, true, 91}},
                      SentenceCheck::DirectAccuracy, 7);
}

TEST(TextHTMIntegration, LearnsDisjointSuffixBeforeFirstWord) {
  // Shuffle 73 previously had no repeated winner for soup after 20 passes.
  run_sentence_trials("sentence_capacity_short_suffix.txt",
                      {{4, 20, 123}, {4, 20, 123, true, 91}, {4, 20, 123, true, 73}},
                      SentenceCheck::LearnedPool, 7);
}

TEST(TextHTMIntegration, PredictsShortSuffixWithOneDistinguishingColumn) {
  // In shuffle 31, soup adds a single column to the corn pool.
  // Losing it after pass 25 made both endings impossible to recognise.
  run_sentence_trials("sentence_capacity_short_suffix.txt",
                      {{4, 20, 123, true, 31}, {4, 60, 123, true, 31}}, SentenceCheck::LearnedPool, 7);
}

TEST(TextHTMIntegration, KeepsSimilarShortSuffixPoolsDistinct) {
  // In shuffle 5, three columns used to learn the same missing bit
  // together, making soup and corn indistinguishable from pass 7.
  run_sentence_trials("sentence_capacity_short_suffix.txt",
                      {{4, 20, 123, true, 5}, {4, 60, 123, true, 5}}, SentenceCheck::LearnedPool, 7);
}

TEST(TextHTMIntegration, SeparatesShortSuffixPoolsAfterIncidentalOverlap) {
  // Soup and corn previously shared the same singleton reference in this
  // shuffle. A tie cannot pass the direct test's full recognition check.
  run_sentence_trials("sentence_capacity_short_suffix.txt",
                      {{4, 20, 123, true, 17}}, SentenceCheck::Direct, 7);
}

TEST(TextHTMIntegration, RetainsShortSuffixForecastAfterExtendedTraining) {
  // Check the original per-ending requirement after the segment turnover
  // that previously removed every corn prediction in order 91.
  run_sentence_trials("sentence_capacity_short_suffix.txt",
                      {{4, 60, 123, true, 91}}, SentenceCheck::LearnedPool, 7);
}

TEST(TextHTMIntegration, PredictsCarriedSuffixBeforeTheFirstWord) {
  // The references are already distinct here. In both shuffles the
  // original distal rule missed every soup cue despite full recognition.
  run_sentence_trials("sentence_capacity_short_suffix.txt",
                      {{4, 20, 123, true, 101}, {4, 60, 123, true, 73}}, SentenceCheck::LearnedPool, 7);
}

TEST(TextHTMIntegration, DISABLED_DisjointSuffixControls) {
  // Compare pooling on and off with identical input orders.
  run_sentence_trials("sentence_capacity_short_suffix.txt",
                      {{4, 20, 123}, {4, 20, 123, true, 91},
                       {4, 20, 123, false}, {4, 20, 123, false, 91}}, SentenceCheck::EmptyPoolControl, 7);
}

TEST(TextHTMIntegration, DISABLED_DisjointGeneralisationDiagnosis) {
  run_sentence_trials("sentence_capacity_short_suffix.txt",
                      {{4, 20, 123, true, 73}, {4, 20, 123, true, 17},
                       {4, 60, 123}, {4, 60, 123, true, 91},
                       {4, 60, 123, true, 73}, {4, 60, 123, true, 17}}, SentenceCheck::Direct, 7);
}

TEST(TextHTMIntegration, DISABLED_ShortSuffixCollisionDiagnosis) {
  // Compare early and late collisions with the same recognition and prediction checks.
  run_sentence_trials("sentence_capacity_short_suffix.txt",
                      {{4, 20, 123, true, 5}, {4, 20, 123, true, 31},
                       {4, 20, 123, true, 59}, {4, 20, 123, true, 83},
                       {4, 60, 123, true, 5}, {4, 60, 123, true, 31}},
                      SentenceCheck::LearnedPool, 7);
}

TEST(TextHTMIntegration, RetainsShortSuffixCuesAfter120Passes) {
  // Shuffle 5 previously recognised all endings but forecast only 10/20.
  run_sentence_trials("sentence_capacity_short_suffix.txt",
                      {{4, 120, 123, true, 5, 60}}, SentenceCheck::LearnedPool, 7);
}

TEST(TextHTMIntegration, DISABLED_ExtendedShortSuffixCueDiagnosis) {
  // Keep the original per-ending accuracy checks on the unresolved order.
  run_sentence_trials("sentence_capacity_short_suffix.txt",
                      {{4, 120, 123, true, 31, 60}}, SentenceCheck::LearnedPool, 7);
}

TEST(TextHTMIntegration, DISABLED_ShortSuffixSupportDiagnosis) {
  // Repeat with a fresh shuffle and a different initial seed, then
  // inspect missed predictions after longer training on the two hard orders.
  run_sentence_trials("sentence_capacity_short_suffix.txt",
                      {{4, 20, 123, true, 101}, {4, 20, 124, true, 91},
                       {4, 60, 123, true, 73}, {4, 60, 123, true, 17}}, SentenceCheck::Direct, 7);
}

TEST(TextHTMIntegration, DISABLED_InterleavedSuffixDiagnosis) {
  run_sentence_trials("sentence_capacity_now_suffix.txt",
                      {{4, 20, 123}, {4, 20, 123, true, 91},
                       {4, 20, 123, false}, {4, 20, 123, false, 91},
                       {4, 60, 123}, {4, 60, 123, true, 91}}, SentenceCheck::Direct, 7);
}

TEST(TextHTMIntegration, DISABLED_DirectSuffixLengthDiagnosis) {
  // Delete one token at a time from "and then finds ...". Keep the
  // recognition failures visible if an ending has no repeated columns.
  for (const auto* file : {"sentence_capacity_without_finds.txt", "sentence_capacity_short_suffix.txt"}) {
    std::cout << file << '\n';
    run_sentence_trials(file, {{4, 20, 123}, {4, 20, 123, true, 91}}, SentenceCheck::Direct, 7);
  }
}

TEST(TextHTMIntegration, DISABLED_MixedSuffixDiagnosis) {
  // The scorer uses each line's length. The layer only sees the shuffled
  // word stream, with no breaks between the two lengths.
  run_sentence_trials("sentence_capacity_mixed_suffix.txt", {{4, 20, 123}, {4, 20, 123, true, 91}},
                      SentenceCheck::DirectAccuracy, 7);
}

TEST(TextHTMIntegration, DISABLED_LongSuffixControls) {
  run_sentence_trials("sentence_capacity_long_suffix.txt",
                      {{4, 20, 123, false}, {4, 20, 123, false, 91}}, SentenceCheck::Direct, 7);
  run_sentence_trials("sentence_capacity_long_suffix.txt",
                      {{4, 60, 123}, {4, 60, 123, true, 91}}, SentenceCheck::DirectAccuracy, 7);
}

TEST(TextHTMIntegration, DISABLED_DirectGeneralisationDiagnosis) {
  run_sentence_trials("sentence_capacity_complex.txt", {{4, 20, 123, true, 73}, {4, 20, 456, true, 91},
                                                       {4, 60, 123}, {4, 60, 123, true, 91}},
                      SentenceCheck::Direct, 7);
}

TEST(TextHTMIntegration, DISABLED_DirectPoolPredictionDiagnosis) {
  // 1. Repeat the two training orders with pooling off.
  // 2. Check the same predictions before the second phrase starts.
  // Pass: no pooling segment contributes, both phrases are recognised and bursts stay <=10%.
  run_sentence_trials("sentence_capacity_complex.txt", {{4, 20, 123, false}, {4, 20, 123, false, 91}},
                      SentenceCheck::Direct, 7);
}

TEST(TextHTMIntegration, DISABLED_PoolForecastControls) {
  // 1. Test the eight-step forecast with Layer 1 pooling off.
  // 2. Repeat with two more training orders and pooling on.
  // Report all scores. A strong off score means the forecast alone
  // cannot show that temporal pooling caused the improvement.
  run_sentence_trials("sentence_capacity_complex.txt",
                      {{4, 20, 123, false}, {4, 20, 123, false, 91},
                       {4, 20, 123, true, 73}, {4, 20, 123, true, 147}},
                      SentenceCheck::ForecastControl, 3);
}

TEST(TextHTMIntegration, RemembersAnimalAcrossTwoSharedWords) {
  /*
  1. Shuffle three sentences and train for 20 passes.
  2. Compare Layer 0 active cells at "likes" and "warm" over five passes.

  Pass: no bursts or identical patterns across animals at either word.
  Both layers identify each ending at least four times out of five after
  "warm". Layer 1 must also do this one word earlier, after "likes".
  */
  run_sentence_trials("sentence_capacity.txt", {{3, 20, 123}}, SentenceCheck::BothLayers);
}

}  // namespace
