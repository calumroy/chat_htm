#include "runtime/text_runtime.hpp"

#include <htm_flow/config_loader.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>

namespace chat_htm {

TextRuntime::TextRuntime(const htm_flow::HTMRegionConfig& cfg,
                         std::unique_ptr<TextChunker> chunker,
                         const ScalarEncoder& encoder,
                         const std::string& name)
    : region_(std::make_unique<htm_flow::HTMRegion>(cfg, name)),
      chunker_(std::move(chunker)),
      encoder_(encoder),
      word_encoder_(WordRowEncoder::Params{}),
      input_mode_(InputMode::Character),
      name_(name) {
  if (!chunker_) {
    throw std::invalid_argument("TextRuntime: chunker must not be null");
  }
  register_input_file(chunker_->path(), "Input");
}

TextRuntime::TextRuntime(const htm_flow::HTMRegionConfig& cfg,
                         std::unique_ptr<WordChunker> chunker,
                         const WordRowEncoder& encoder,
                         const std::string& name)
    : region_(std::make_unique<htm_flow::HTMRegion>(cfg, name)),
      word_chunker_(std::move(chunker)),
      encoder_(ScalarEncoder::Params{}),
      word_encoder_(encoder),
      input_mode_(InputMode::WordRows),
      name_(name) {
  if (!word_chunker_) {
    throw std::invalid_argument("TextRuntime: word chunker must not be null");
  }
  register_input_file(word_chunker_->path(), "Input");
}

htm_gui::Snapshot TextRuntime::snapshot() const {
  if (!region_ || active_layer_idx_ < 0 || active_layer_idx_ >= num_layers()) {
    return {};
  }
  return region_->layer(active_layer_idx_).snapshot();
}

void TextRuntime::step(int n) {
  if (!region_ || n <= 0) return;
  if (input_mode_ == InputMode::Character && !chunker_) return;
  if (input_mode_ == InputMode::WordRows && !word_chunker_) return;

  for (int i = 0; i < n; ++i) {
    apply_due_runtime_patches();
    apply_due_input_swap();

    const auto& layer = region_->layer(0);
    const int previous = layer.timestep();
    const bool score = previous > 0;
    std::optional<std::string> prediction;
    if (score) {
      const auto& times = layer.predict_cells_time();
      const int stamps_per_column = 2 * layer.config().cells_per_column;
      prediction = decoder_.predict([&](int col) {
        const auto first = times.begin() + col * stamps_per_column;
        const auto end = first + stamps_per_column;
        return std::find(first, end, previous) != end;
      });
    }

    std::vector<int> sdr;
    if (input_mode_ == InputMode::Character) {
      if (!chunker_) return;
      int char_val = chunker_->next();
      last_char_ = static_cast<char>(char_val);
      sdr = encoder_.encode(char_val);
    } else {
      if (!word_chunker_) return;
      last_word_ = word_chunker_->next();
      sdr = word_encoder_.encode(last_word_);
    }
    const auto token = input_mode_ == InputMode::Character ? std::string(1, last_char_) : last_word_;
    region_->set_input(sdr);
    region_->step(1);
    if (score) {
      ++total_predictions_;
      correct_predictions_ += prediction == token;
    }
    decoder_.observe(token, layer.active_column_indices());

    // Log text context after each step if enabled.
    if (log_text_) {
      std::cout << "[text] step=" << region_->timestep()
                << "  epoch=" << input_epoch()
                << "  accuracy=" << std::fixed << std::setprecision(1)
                << (prediction_accuracy() * 100.0) << "%"
                << "  | " << input_context()
                << std::endl;
    }
  }
}

void TextRuntime::set_runtime_schedule(
    std::vector<htm_flow::RuntimeParameterScheduleEntry> schedule) {
  runtime_schedule_ = std::move(schedule);
  next_runtime_override_ = 0;
}

void TextRuntime::schedule_input_swap(std::string path, int at_timestep) {
  if (path.empty()) {
    throw std::invalid_argument("TextRuntime: swap input path must not be empty");
  }
  if (at_timestep < 0) {
    throw std::invalid_argument("TextRuntime: swap timestep must be >= 0");
  }
  swap_input_path_ = std::move(path);
  swap_input_at_timestep_ = at_timestep;
  input_swap_applied_ = false;
  const int before = next_input_option_id_;
  register_input_file(swap_input_path_, "Swap");
  swap_input_option_id_ = before;
}

void TextRuntime::apply_due_input_swap() {
  if (!region_ || input_swap_applied_ || swap_input_path_.empty() ||
      region_->timestep() != swap_input_at_timestep_) {
    return;
  }

  const auto option_it = std::find_if(
      input_options_.begin(),
      input_options_.end(),
      [this](const TextInputOption& option) { return option.id == swap_input_option_id_; });
  if (option_it != input_options_.end()) {
    switch_to_input_option(*option_it);
  } else if (input_mode_ == InputMode::Character) {
    chunker_ = std::make_unique<TextChunker>(swap_input_path_);
  } else {
    word_chunker_ = std::make_unique<WordChunker>(swap_input_path_);
  }
  input_swap_applied_ = true;
  std::cout << "[input_swap] t=" << region_->timestep()
            << " file=" << swap_input_path_
            << " size=" << input_size()
            << (input_mode_ == InputMode::WordRows ? " words" : " characters")
            << std::endl;
}

void TextRuntime::apply_due_runtime_patches() {
  if (!region_) {
    return;
  }

  while (next_runtime_override_ < runtime_schedule_.size() &&
         runtime_schedule_[next_runtime_override_].at_timestep == region_->timestep()) {
    const auto& item = runtime_schedule_[next_runtime_override_];
    const auto result = apply_runtime_patch_file(item.override_path);
    std::ostream& stream = result.ok ? std::cout : std::cerr;
    stream << "[runtime_patch] t=" << region_->timestep()
           << " file=" << item.override_path
           << " | " << result.message << std::endl;
    if (!result.ok) {
      throw std::runtime_error("Failed to apply runtime patch: " + result.message);
    }
    ++next_runtime_override_;
  }
}

htm_gui::ProximalSynapseQuery TextRuntime::query_proximal(int column_x, int column_y) const {
  if (!region_ || active_layer_idx_ < 0 || active_layer_idx_ >= num_layers()) {
    return {};
  }
  return region_->layer(active_layer_idx_).query_proximal(column_x, column_y);
}

int TextRuntime::num_segments(int column_x, int column_y, int cell) const {
  if (!region_ || active_layer_idx_ < 0 || active_layer_idx_ >= num_layers()) {
    return 0;
  }
  return region_->layer(active_layer_idx_).num_segments(column_x, column_y, cell);
}

htm_gui::DistalSynapseQuery TextRuntime::query_distal(int column_x, int column_y,
                                                       int cell, int segment) const {
  if (!region_ || active_layer_idx_ < 0 || active_layer_idx_ >= num_layers()) {
    return {};
  }
  return region_->layer(active_layer_idx_).query_distal(column_x, column_y, cell, segment);
}

std::vector<htm_gui::InputSequence> TextRuntime::input_sequences() const {
  std::vector<htm_gui::InputSequence> out;
  out.reserve(input_options_.size());
  for (const auto& option : input_options_) {
    out.push_back({option.id, option.name});
  }
  if (!out.empty()) {
    return out;
  }
  return {{0, "Text: <unknown>"}};
}

void TextRuntime::set_input_sequence(int id) {
  const auto it = std::find_if(
      input_options_.begin(),
      input_options_.end(),
      [id](const TextInputOption& option) { return option.id == id; });
  if (it == input_options_.end()) {
    return;
  }
  switch_to_input_option(*it);
  std::cout << "[input_select] t=" << timestep()
            << " id=" << id
            << " source=" << it->source
            << " size=" << input_size()
            << (input_mode_ == InputMode::WordRows ? " words" : " characters")
            << std::endl;
}

void TextRuntime::register_input_file(const std::string& path, const std::string& label) {
  if (path.empty()) {
    return;
  }

  const std::string filename = std::filesystem::path(path).filename().string();
  const std::string display = filename.empty() ? path : filename;
  add_input_option(label + ": " + display, path, {}, false);

  std::ifstream file(path);
  if (!file.is_open()) {
    return;
  }

  std::string line;
  int line_number = 0;
  int sentence_number = 0;
  while (std::getline(file, line)) {
    ++line_number;
    const auto first = line.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
      continue;
    }
    const auto last = line.find_last_not_of(" \t\r\n");
    std::string sentence = line.substr(first, last - first + 1);
    ++sentence_number;

    std::string preview = sentence;
    if (preview.size() > 56) {
      preview = preview.substr(0, 53) + "...";
    }
    add_input_option(label + " sentence " + std::to_string(sentence_number) +
                         " (line " + std::to_string(line_number) + "): " + preview,
                     path + ":" + std::to_string(line_number),
                     std::move(sentence),
                     true);
  }
}

void TextRuntime::add_input_option(std::string name,
                                   std::string source,
                                   std::string text,
                                   bool in_memory) {
  input_options_.push_back(
      TextInputOption{next_input_option_id_++, std::move(name), std::move(source), std::move(text), in_memory});
}

void TextRuntime::switch_to_input_option(const TextInputOption& option) {
  if (input_mode_ == InputMode::Character) {
    if (option.in_memory) {
      chunker_ = std::make_unique<TextChunker>(TextChunker::from_string(option.text));
    } else {
      chunker_ = std::make_unique<TextChunker>(option.source);
    }
  } else {
    if (option.in_memory) {
      word_chunker_ = std::make_unique<WordChunker>(WordChunker::from_string(option.text));
    } else {
      word_chunker_ = std::make_unique<WordChunker>(option.source);
    }
  }
  active_input_id_ = option.id;
}

int TextRuntime::activation_threshold() const {
  if (!region_ || active_layer_idx_ < 0 || active_layer_idx_ >= num_layers()) {
    return 0;
  }
  return region_->layer(active_layer_idx_).activation_threshold();
}

std::string TextRuntime::name() const {
  return name_ + " (Layer " + std::to_string(active_layer_idx_) + "/"
         + std::to_string(num_layers()) + ")";
}

htm_gui::RuntimePatchResult TextRuntime::apply_runtime_patch_file(const std::string& path) {
  if (!region_) {
    return {false, "Cannot apply runtime patch: no region is loaded."};
  }

  try {
    const htm_flow::HTMRegionRuntimePatch patch = htm_flow::load_runtime_patch(path);
    const htm_flow::RuntimePatchReport report = region_->apply_runtime_patch(patch);
    return {report.ok(), htm_flow::format_runtime_patch_report(report)};
  } catch (const std::exception& e) {
    return {false, e.what()};
  }
}

std::vector<htm_gui::InputSequence> TextRuntime::layer_options() const {
  std::vector<htm_gui::InputSequence> options;
  const int n = num_layers();
  options.reserve(static_cast<std::size_t>(n));
  for (int i = 0; i < n; ++i) {
    options.push_back({i, "Layer " + std::to_string(i)});
  }
  return options;
}

int TextRuntime::num_layers() const {
  return region_ ? region_->num_layers() : 0;
}

void TextRuntime::set_active_layer(int idx) {
  if (idx >= 0 && idx < num_layers()) {
    active_layer_idx_ = idx;
  }
}

double TextRuntime::prediction_accuracy() const {
  if (total_predictions_ == 0) return 0.0;
  return static_cast<double>(correct_predictions_) / total_predictions_;
}

std::size_t TextRuntime::input_size() const {
  if (input_mode_ == InputMode::Character && chunker_) return chunker_->size();
  if (word_chunker_) return word_chunker_->size();
  return 0;
}

int TextRuntime::input_epoch() const {
  if (input_mode_ == InputMode::Character && chunker_) return chunker_->epoch();
  if (word_chunker_) return word_chunker_->epoch();
  return 0;
}

std::size_t TextRuntime::input_total_steps() const {
  if (input_mode_ == InputMode::Character && chunker_) return chunker_->total_steps();
  if (word_chunker_) return word_chunker_->total_steps();
  return 0;
}

std::string TextRuntime::input_context() const {
  if (input_mode_ == InputMode::Character && chunker_) return text_context();
  if (word_chunker_) return word_context();
  return {};
}

char TextRuntime::printable(char c) {
  if (c == '\n' || c == '\r' || c == '\t') return ' ';
  if (c < 32 || c > 126) return '.';
  return c;
}

std::string TextRuntime::text_context() const {
  if (!chunker_ || chunker_->text().empty()) return {};
  const auto& text = chunker_->text();
  auto pos = chunker_->position();
  // position() is already advanced past the char we just read,
  // so the char we just fed is at pos-1 (wrapping).
  std::size_t cur = (pos == 0) ? text.size() - 1 : pos - 1;
  const int ctx = 10;  // chars of context each side
  std::string result;
  for (int j = -ctx; j <= ctx; ++j) {
    std::size_t idx = (cur + text.size() + static_cast<std::size_t>(j)) % text.size();
    char c = printable(text[idx]);
    if (j == 0) {
      result += '[';
      result += c;
      result += ']';
    } else {
      result += c;
    }
  }
  return result;
}

std::string TextRuntime::word_context() const {
  if (!word_chunker_ || word_chunker_->words().empty()) return {};
  const auto& words = word_chunker_->words();
  auto pos = word_chunker_->position();
  std::size_t cur = (pos == 0) ? words.size() - 1 : pos - 1;
  const int ctx = 4;
  std::string result;
  for (int j = -ctx; j <= ctx; ++j) {
    std::size_t idx = (cur + words.size() + static_cast<std::size_t>(j)) % words.size();
    const std::string& w = words[idx];
    if (j == 0) {
      result += "[";
      result += w;
      result += "]";
    } else {
      result += w;
    }
    if (j < ctx) result += " ";
  }
  return result;
}

}  // namespace chat_htm
