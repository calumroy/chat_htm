#include <cstdlib>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include <yaml-cpp/yaml.h>

#include <htm_flow/config_loader.hpp>
#include <htm_gui/snapshot.hpp>

#include "diagnostics/layer_metrics.hpp"
#include "encoders/scalar_encoder.hpp"
#include "encoders/word_row_encoder.hpp"
#include "runtime/text_runtime.hpp"
#include "text/text_chunker.hpp"
#include "text/word_chunker.hpp"

#ifdef HTM_FLOW_WITH_GUI
#include <htm_gui/debugger.hpp>
#endif

namespace {

using chat_htm::diagnostics::LayerMetrics;

enum class TextMode {
  Character,
  WordRows
};

void usage(const char* prog) {
  std::cerr
      << "Usage:\n"
      << "  " << prog << " --input FILE --config FILE [options]\n\n"
      << "Required:\n"
      << "  --input  FILE   Path to a text file to feed to the HTM network\n"
      << "  --config FILE   Path to a YAML config file (see configs/)\n\n"
      << "Options:\n"
      << "  --steps  N      Number of input steps to process (default: whole file/word list)\n"
      << "  --epochs N      Number of passes through the text file (default: 1)\n"
      << "  --swap-input FILE\n"
      << "                 Swap to this input file at --swap-at (default: 1000)\n"
      << "  --swap-at N     Timestep to swap input streams when --swap-input is set\n"
      << "  --gui           Launch the htm_gui debugger for visualization\n"
      << "  --theme MODE    GUI theme: light|dark (CLI overrides YAML gui.theme)\n"
      << "  --log           Print per-step logging (character, epoch, accuracy)\n"
      << "  --list-configs  List available YAML configs in configs/\n"
      << "  -h, --help      Show this help message\n\n"
      << "Examples:\n"
      << "  " << prog << " --input data/hello.txt --config configs/small_text.yaml\n"
      << "  " << prog << " --input data/hello.txt --config configs/default_text.yaml --gui\n"
      << "  " << prog << " --input data/hello.txt --config configs/small_text.yaml --epochs 10 --log\n";
}

class PooledRepresentationAccumulator {
public:
  void add(const htm_gui::Snapshot& snap) {
    if (snap.cells_per_column <= 0 || snap.column_cell_masks.empty()) {
      return;
    }

    const std::size_t bits_per_snapshot =
        snap.column_cell_masks.size() * static_cast<std::size_t>(snap.cells_per_column);
    if (union_bits_.size() != bits_per_snapshot) {
      union_bits_.assign(bits_per_snapshot, 0);
      prev_bits_.clear();
    }

    std::vector<std::uint8_t> current(bits_per_snapshot, 0);
    for (std::size_t col = 0; col < snap.column_cell_masks.size(); ++col) {
      const auto learning = snap.column_cell_masks[col].learning;
      for (int cell = 0; cell < snap.cells_per_column && cell < 64; ++cell) {
        if ((learning & (std::uint64_t{1} << cell)) != 0) {
          const std::size_t idx = col * static_cast<std::size_t>(snap.cells_per_column) +
                                  static_cast<std::size_t>(cell);
          current[idx] = 1;
          union_bits_[idx] = 1;
        }
      }
    }

    if (!prev_bits_.empty() && prev_bits_.size() == current.size()) {
      const int prev_active = count_active(prev_bits_);
      if (prev_active > 0) {
        ++temporal_pairs_;
        temporal_overlap_sum_ += intersection_count(prev_bits_, current) /
                                 static_cast<double>(prev_active);
      }
    }
    prev_bits_ = std::move(current);
    ++samples_;
  }

  int samples() const { return samples_; }
  int active_bits() const { return count_active(union_bits_); }
  double temporal_pooling() const {
    if (temporal_pairs_ == 0) return 0.0;
    return temporal_overlap_sum_ / static_cast<double>(temporal_pairs_);
  }
  const std::vector<std::uint8_t>& representation() const { return union_bits_; }

  static int count_active(const std::vector<std::uint8_t>& bits) {
    int total = 0;
    for (std::uint8_t bit : bits) {
      if (bit != 0) ++total;
    }
    return total;
  }

  static int intersection_count(const std::vector<std::uint8_t>& a,
                                const std::vector<std::uint8_t>& b) {
    const std::size_t n = std::min(a.size(), b.size());
    int total = 0;
    for (std::size_t i = 0; i < n; ++i) {
      if (a[i] != 0 && b[i] != 0) ++total;
    }
    return total;
  }

  static int union_count(const std::vector<std::uint8_t>& a,
                         const std::vector<std::uint8_t>& b) {
    const std::size_t n = std::max(a.size(), b.size());
    int total = 0;
    for (std::size_t i = 0; i < n; ++i) {
      const bool abit = i < a.size() && a[i] != 0;
      const bool bbit = i < b.size() && b[i] != 0;
      if (abit || bbit) ++total;
    }
    return total;
  }

  static double overlap_a_to_b(const std::vector<std::uint8_t>& a,
                               const std::vector<std::uint8_t>& b) {
    const int active_a = count_active(a);
    if (active_a == 0) return 0.0;
    return intersection_count(a, b) / static_cast<double>(active_a);
  }

  static double jaccard(const std::vector<std::uint8_t>& a,
                        const std::vector<std::uint8_t>& b) {
    const int uni = union_count(a, b);
    if (uni == 0) return 0.0;
    return intersection_count(a, b) / static_cast<double>(uni);
  }

private:
  std::vector<std::uint8_t> union_bits_;
  std::vector<std::uint8_t> prev_bits_;
  int samples_{0};
  int temporal_pairs_{0};
  double temporal_overlap_sum_{0.0};
};

/// Parse the text/encoder sections from the YAML config.
/// These are chat_htm-specific keys that htm_flow's loader silently ignores.
TextMode parse_text_mode(const std::string& config_path) {
  try {
    YAML::Node root = YAML::LoadFile(config_path);
    if (root["text"] && root["text"]["mode"]) {
      const std::string mode = root["text"]["mode"].as<std::string>();
      if (mode == "word_rows") return TextMode::WordRows;
    }
  } catch (const YAML::Exception& e) {
    std::cerr << "Warning: could not parse text mode: " << e.what() << "\n";
  }
  return TextMode::Character;
}

std::string parse_gui_theme(const std::string& config_path) {
  try {
    YAML::Node root = YAML::LoadFile(config_path);
    if (root["gui"] && root["gui"]["theme"]) {
      return root["gui"]["theme"].as<std::string>();
    }
  } catch (const YAML::Exception& e) {
    std::cerr << "Warning: could not parse gui theme: " << e.what() << "\n";
  }
  return {};
}

chat_htm::ScalarEncoder::Params parse_scalar_encoder_params(const std::string& config_path,
                                                            int layer0_input_bits) {
  chat_htm::ScalarEncoder::Params p;
  p.n = layer0_input_bits;  // must match Layer 0 input size

  try {
    YAML::Node root = YAML::LoadFile(config_path);
    if (root["encoder"]) {
      const auto& enc = root["encoder"];
      if (enc["active_bits"]) p.w = enc["active_bits"].as<int>();
      if (enc["min_value"]) p.min_val = enc["min_value"].as<int>();
      if (enc["max_value"]) p.max_val = enc["max_value"].as<int>();
    }
  } catch (const YAML::Exception& e) {
    std::cerr << "Warning: could not parse encoder section: " << e.what() << "\n";
  }

  return p;
}

chat_htm::WordRowEncoder::Params parse_word_row_encoder_params(const std::string& config_path,
                                                               int input_rows, int input_cols) {
  chat_htm::WordRowEncoder::Params p;
  p.rows = input_rows;
  p.cols = input_cols;
  try {
    YAML::Node root = YAML::LoadFile(config_path);
    if (root["encoder"]) {
      const auto& enc = root["encoder"];
      if (enc["letter_bits"]) p.letter_bits = enc["letter_bits"].as<int>();
      if (enc["alphabet"]) p.alphabet = enc["alphabet"].as<std::string>();
    }
  } catch (const YAML::Exception& e) {
    std::cerr << "Warning: could not parse word-row encoder section: " << e.what() << "\n";
  }
  return p;
}

}  // namespace

int main(int argc, char* argv[]) {
  std::string input_file;
  std::string swap_input_file;
  std::string config_file;
  int steps = -1;    // -1 means "whole file"
  int epochs = 1;
  int swap_at = 1000;
  bool use_gui = false;
  bool log = false;
  std::string cli_theme;

  // --- Parse arguments ---
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "-h" || arg == "--help") {
      usage(argv[0]);
      return 0;
    }
    if (arg == "--list-configs") {
      std::cout << "Available YAML configs in configs/:\n";
      auto files = htm_flow::list_config_files("configs");
      if (files.empty()) {
        std::cout << "  (none found)\n";
      } else {
        for (const auto& f : files) {
          std::cout << "  " << f << "\n";
        }
      }
      return 0;
    }
    if (arg == "--input") {
      if (i + 1 >= argc) { std::cerr << "--input requires a file path\n"; return 2; }
      input_file = argv[++i];
      continue;
    }
    if (arg == "--swap-input") {
      if (i + 1 >= argc) { std::cerr << "--swap-input requires a file path\n"; return 2; }
      swap_input_file = argv[++i];
      continue;
    }
    if (arg == "--config") {
      if (i + 1 >= argc) { std::cerr << "--config requires a file path\n"; return 2; }
      config_file = argv[++i];
      continue;
    }
    if (arg == "--steps") {
      if (i + 1 >= argc) { std::cerr << "--steps requires a number\n"; return 2; }
      steps = std::atoi(argv[++i]);
      continue;
    }
    if (arg == "--epochs") {
      if (i + 1 >= argc) { std::cerr << "--epochs requires a number\n"; return 2; }
      epochs = std::atoi(argv[++i]);
      continue;
    }
    if (arg == "--swap-at") {
      if (i + 1 >= argc) { std::cerr << "--swap-at requires a number\n"; return 2; }
      swap_at = std::atoi(argv[++i]);
      continue;
    }
    if (arg == "--theme") {
      if (i + 1 >= argc) { std::cerr << "--theme requires a value: light|dark\n"; return 2; }
      cli_theme = argv[++i];
      continue;
    }
    if (arg == "--gui") { use_gui = true; continue; }
    if (arg == "--log") { log = true; continue; }

    std::cerr << "Unknown argument: " << arg << "\n";
    usage(argv[0]);
    return 2;
  }

  if (input_file.empty() || config_file.empty()) {
    std::cerr << "Error: --input and --config are required.\n\n";
    usage(argv[0]);
    return 2;
  }
  if (!swap_input_file.empty() && swap_at < 0) {
    std::cerr << "Error: --swap-at must be >= 0.\n";
    return 2;
  }

  // --- Load configuration ---
  htm_flow::HTMRegionConfig region_cfg;
  std::vector<htm_flow::RuntimeParameterScheduleEntry> runtime_schedule;
  try {
    region_cfg = htm_flow::load_region_config(config_file);
    runtime_schedule = htm_flow::load_runtime_parameter_schedule(config_file);
  } catch (const std::exception& e) {
    std::cerr << "Error loading config: " << e.what() << "\n";
    return 1;
  }

  // Apply logging setting
  for (auto& layer_cfg : region_cfg.layers) {
    layer_cfg.log_timings = log;
  }

  // Compute Layer 0 input size
  const int input_rows = region_cfg.layers[0].num_input_rows;
  const int input_cols = region_cfg.layers[0].num_input_cols;
  const int input_bits = input_rows * input_cols;
  const TextMode text_mode = parse_text_mode(config_file);
  const std::string yaml_theme = parse_gui_theme(config_file);
  const std::string effective_theme = cli_theme.empty() ? yaml_theme : cli_theme;

  std::cout << "Config:  " << config_file << " (" << region_cfg.layers.size() << " layer"
            << (region_cfg.layers.size() > 1 ? "s" : "") << ")\n";
  std::cout << "Input:   " << input_file << "\n";
  if (!swap_input_file.empty()) {
    std::cout << "Swap:    " << swap_input_file << " at timestep " << swap_at << "\n";
  }
  std::unique_ptr<chat_htm::TextRuntime> runtime;
  std::string name = std::filesystem::path(config_file).stem().string();
  try {
    if (text_mode == TextMode::WordRows) {
      auto enc_params = parse_word_row_encoder_params(config_file, input_rows, input_cols);
      chat_htm::WordRowEncoder encoder(enc_params);
      auto chunker = std::make_unique<chat_htm::WordChunker>(input_file);
      runtime = std::make_unique<chat_htm::TextRuntime>(
          region_cfg, std::move(chunker), encoder, name);
      runtime->set_runtime_schedule(runtime_schedule);
      std::cout << "Mode:    word_rows\n";
      std::cout << "Encoder: rows=" << enc_params.rows
                << " cols=" << enc_params.cols
                << " letter_bits=" << enc_params.letter_bits
                << " alphabet_size=" << enc_params.alphabet.size() << "\n";
      std::cout << "Text:    " << runtime->input_size() << " words\n\n";
    } else {
      auto enc_params = parse_scalar_encoder_params(config_file, input_bits);
      chat_htm::ScalarEncoder encoder(enc_params);
      auto chunker = std::make_unique<chat_htm::TextChunker>(input_file);
      runtime = std::make_unique<chat_htm::TextRuntime>(
          region_cfg, std::move(chunker), encoder, name);
      runtime->set_runtime_schedule(runtime_schedule);
      std::cout << "Mode:    character\n";
      std::cout << "Encoder: n=" << enc_params.n << " w=" << enc_params.w
                << " range=[" << enc_params.min_val << "," << enc_params.max_val << "]\n";
      std::cout << "Text:    " << runtime->input_size() << " characters\n\n";
    }
  } catch (const std::exception& e) {
    std::cerr << "Error creating runtime: " << e.what() << "\n";
    return 1;
  }

  if (!swap_input_file.empty()) {
    try {
      runtime->schedule_input_swap(swap_input_file, swap_at);
    } catch (const std::exception& e) {
      std::cerr << "Error scheduling input swap: " << e.what() << "\n";
      return 2;
    }
  }

  // Compute total steps
  int total_steps = steps;
  if (total_steps < 0) {
    total_steps = static_cast<int>(runtime->input_size()) * epochs;
  }

  // Enable per-step text logging (works in both GUI and headless modes)
  if (log) {
    runtime->set_log_text(true);
  }

  // --- GUI mode ---
  if (use_gui) {
#ifdef HTM_FLOW_WITH_GUI
    std::cout << "Launching GUI debugger...\n";
    htm_gui::DebuggerOptions opts;
    opts.window_title = name;
    opts.theme = effective_theme;
    return htm_gui::run_debugger(argc, argv, *runtime, opts);
#else
    std::cerr << "This binary was built without GUI support.\n"
              << "Use the container-based GUI instead (no local Qt6 needed):\n"
              << "  ./run_gui.sh --input " << input_file
              << " --config " << config_file << "\n"
              << "\n"
              << "Or rebuild natively with Qt6 installed:\n"
              << "  ./build.sh Release GUI\n";
    return 2;
#endif
  }

  // --- Headless mode ---
  int log_interval = std::max(1, total_steps / 20);  // Log ~20 times
  const int measured_layer = (runtime->num_layers() > 1) ? 1 : 0;
  const int first_override_timestep =
      runtime_schedule.empty() ? -1 : runtime_schedule.front().at_timestep;
  LayerMetrics pre_override_metrics;
  LayerMetrics post_override_metrics;
  PooledRepresentationAccumulator pre_swap_pooled;
  PooledRepresentationAccumulator post_swap_pooled;
  for (int i = 0; i < total_steps; ++i) {
    try {
      runtime->step(1);
    } catch (const std::exception& e) {
      std::cerr << e.what() << "\n";
      return 1;
    }

    const auto& measured = runtime->region().layer(measured_layer);
    const auto layer_snapshot = measured.snapshot();
    const auto& measured_cfg = measured.config();
    const int input_size = static_cast<int>(runtime->input_size());
    const int input_position =
        (input_size > 0 && runtime->input_total_steps() > 0)
            ? static_cast<int>((runtime->input_total_steps() - 1) % static_cast<std::size_t>(input_size))
            : -1;
    if (!swap_input_file.empty()) {
      if (runtime->timestep() <= swap_at) {
        pre_swap_pooled.add(layer_snapshot);
      } else {
        post_swap_pooled.add(layer_snapshot);
      }
    }
    if (first_override_timestep >= 0 && runtime->timestep() > first_override_timestep) {
      post_override_metrics.add(layer_snapshot,
                                measured.burst_columns_time(),
                                measured.predict_cells_time(),
                                measured.active_segments_time(),
                                measured_cfg.cells_per_column,
                                measured_cfg.max_segments_per_cell,
                                input_position,
                                input_size);
    } else {
      pre_override_metrics.add(layer_snapshot,
                               measured.burst_columns_time(),
                               measured.predict_cells_time(),
                               measured.active_segments_time(),
                               measured_cfg.cells_per_column,
                               measured_cfg.max_segments_per_cell,
                               input_position,
                               input_size);
    }

    if (log && (i % log_interval == 0 || i == total_steps - 1)) {
      std::cout << "Step " << (i + 1) << "/" << total_steps
                << "  epoch=" << runtime->input_epoch()
                << "  accuracy=" << (runtime->prediction_accuracy() * 100.0) << "%"
                << "  | " << runtime->input_context()
                << "\n";
    }
  }

  std::cout << "\nDone. " << total_steps << " steps processed.\n";
  std::cout << (runtime->input_mode() == chat_htm::TextRuntime::InputMode::WordRows
                    ? "Next-word accuracy: " : "Next-character accuracy: ")
            << (runtime->prediction_accuracy() * 100.0) << "% (scored: "
            << runtime->scored_predictions() << ")\n";
  if (first_override_timestep >= 0) {
    pre_override_metrics.print(std::cout, "Pre-override metrics", measured_layer);
    post_override_metrics.print(std::cout, "Post-override metrics", measured_layer);
  } else {
    pre_override_metrics.print(std::cout, "Run metrics", measured_layer);
  }
  if (!swap_input_file.empty()) {
    const auto& a = pre_swap_pooled.representation();
    const auto& b = post_swap_pooled.representation();
    const int intersection = PooledRepresentationAccumulator::intersection_count(a, b);
    const int uni = PooledRepresentationAccumulator::union_count(a, b);
    std::cout << std::fixed << std::setprecision(4);
    std::cout << "Input-swap temporal pooling stats"
              << " layer=" << measured_layer
              << " swap_at=" << swap_at
              << " pre_samples=" << pre_swap_pooled.samples()
              << " post_samples=" << post_swap_pooled.samples()
              << " pre_active_bits=" << pre_swap_pooled.active_bits()
              << " post_active_bits=" << post_swap_pooled.active_bits()
              << " shared_bits=" << intersection
              << " union_bits=" << uni
              << " pre_to_post_similarity="
              << PooledRepresentationAccumulator::overlap_a_to_b(a, b)
              << " post_to_pre_similarity="
              << PooledRepresentationAccumulator::overlap_a_to_b(b, a)
              << " jaccard_similarity="
              << PooledRepresentationAccumulator::jaccard(a, b)
              << " pre_within_temporal_pooling="
              << pre_swap_pooled.temporal_pooling()
              << " post_within_temporal_pooling="
              << post_swap_pooled.temporal_pooling()
              << "\n";
    std::cout.unsetf(std::ios::floatfield);
  }

  return 0;
}
