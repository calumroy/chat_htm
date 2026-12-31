// Score one engine and one config on any sentence file.
//
// The layers see a continuous shuffled word stream. They get no labels,
// boundaries or resets. Labels are used here for scoring only.
//
// This file uses only accessors that exist on main, so the same source can
// score main and any changed engine.
//
// Every scored step compares the prediction made at t-1 with the winners at t.
//   recall     winners at t that had a predictive cell at t-1
//   precision  predictive columns at t-1 that won at t
//   settled    the same two numbers only for words that the sentence so far
//              determines. The first word of a sentence is never settled.
//   later      predictive columns at t-1 that won at t or later in the same
//              sentence. Reported to separate early predictions from wrong ones.
//   word       Layer 0 names the settled next word (unique best match)
//   context    the same, only where the previous word alone does not determine
//              the next word, so the layer must use earlier words
//   forecast   just after the cue, predictive Layer 1 columns match the frozen
//              pool of the correct suffix better than every other pool
//   recognise  the same match, using the winners seen in the suffix
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <numeric>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include <yaml-cpp/yaml.h>

#include <htm_flow/config_loader.hpp>
#include <htm_flow/htm_region.hpp>

#include "encoders/word_row_encoder.hpp"
#include "text/word_chunker.hpp"

namespace {

using Columns = std::vector<int>;

struct Score {
  long hits = 0, winners = 0, predicted = 0, bursts = 0, later = 0;
  void add(const Columns& prediction, const Columns& actual, int bursting) {
    for (int c : actual) hits += std::binary_search(prediction.begin(), prediction.end(), c);
    winners += actual.size();
    predicted += prediction.size();
    bursts += bursting;
  }
  double recall() const { return winners ? double(hits) / winners : 0; }
  double precision() const { return predicted ? double(hits) / predicted : 0; }
  double eventual() const { return predicted ? double(later) / predicted : 0; }
  double burst() const { return winners ? double(bursts) / winners : 0; }
};

Columns winners(const htm_flow::HTMLayer& layer) {
  auto cols = layer.active_column_indices();
  std::sort(cols.begin(), cols.end());
  return cols;
}

Columns predictive(const htm_flow::HTMLayer& layer) {
  Columns cols;
  const auto& times = layer.predict_cells_time();
  const int width = 2 * layer.config().cells_per_column;
  for (int c = 0; c < layer.num_columns(); ++c) {
    const auto first = times.begin() + c * width;
    if (std::find(first, first + width, layer.timestep()) != first + width) cols.push_back(c);
  }
  return cols;
}

int bursting(const htm_flow::HTMLayer& layer) {
  const auto& times = layer.burst_columns_time();
  const int t = layer.timestep();
  int count = 0;
  for (int c : layer.active_column_indices()) count += times[2 * c] == t || times[2 * c + 1] == t;
  return count;
}

double similarity(const Columns& a, const Columns& b) {
  if (a.empty() || b.empty()) return 0;
  int hits = 0;
  for (int c : a) hits += std::binary_search(b.begin(), b.end(), c);
  return 2.0 * hits / (a.size() + b.size());
}

// A tie or a zero score is a miss.
int closest(const std::vector<Columns>& refs, const Columns& cols) {
  int choice = -1;
  double best = 0;
  for (int i = 0; i < static_cast<int>(refs.size()); ++i) {
    const double s = similarity(cols, refs[i]);
    if (s > best) {
      best = s;
      choice = i;
    } else if (s == best) {
      choice = -1;
    }
  }
  return choice;
}

}  // namespace

int main(int argc, char** argv) try {
  std::map<std::string, std::string> o{{"--passes", "20"}, {"--extra", "5"}, {"--order", "42"},
                                       {"--seed", "123"}, {"--cue", "0"}, {"--label", ""}};
  for (int i = 1; i + 1 < argc; i += 2) o[argv[i]] = argv[i + 1];
  if (!o.count("--file") || !o.count("--config")) {
    throw std::invalid_argument("usage: stream_eval --file F --config C [--passes N] [--extra N] "
                                "[--order N] [--seed N] [--cue WORDS] [--label TEXT]");
  }
  const int passes = std::stoi(o["--passes"]), extra = std::stoi(o["--extra"]);
  auto cfg = htm_flow::load_region_config(o["--config"]);
  const unsigned seed = std::stoul(o["--seed"]);
  for (std::size_t l = 0; l < cfg.layers.size(); ++l) cfg.layers[l].random_seed = seed + l;

  chat_htm::WordRowEncoder::Params p;
  p.rows = cfg.layers.at(0).num_input_rows;
  p.cols = cfg.layers[0].num_input_cols;
  const auto node = YAML::LoadFile(o["--config"])["encoder"];
  if (node["letter_bits"]) p.letter_bits = node["letter_bits"].as<int>();
  if (node["alphabet"]) p.alphabet = node["alphabet"].as<std::string>();
  const chat_htm::WordRowEncoder encoder(p);

  std::vector<std::vector<std::string>> lines;
  std::ifstream in(o["--file"]);
  if (!in) throw std::runtime_error("cannot read " + o["--file"]);
  for (std::string line; std::getline(in, line);) {
    if (!line.empty()) lines.push_back(chat_htm::WordChunker::from_string(line).words());
  }
  const int n = lines.size();
  if (!n) throw std::runtime_error("empty file");

  // A word is settled if every sentence with the same start continues with it.
  std::map<std::vector<std::string>, std::set<std::string>> next;
  std::map<std::string, std::set<std::string>> follows;
  for (const auto& w : lines) {
    for (std::size_t i = 1; i < w.size(); ++i) {
      next[{w.begin(), w.begin() + i}].insert(w[i]);
      follows[w[i - 1]].insert(w[i]);
    }
  }
  const auto settled = [&](int id, std::size_t i) {
    const auto& w = lines[id];
    return i > 0 && next[{w.begin(), w.begin() + i}].size() == 1;
  };
  // The default cue is half the sentence, or the shortest start that
  // identifies the sentence if that is longer. The pool needs two more words.
  const int fixed_cue = std::stoi(o["--cue"]);
  std::vector<int> cue(n);
  for (int id = 0; id < n; ++id) {
    const auto& w = lines[id];
    const int len = w.size();
    const auto same_start = [&](int k) {
      return std::count_if(lines.begin(), lines.end(), [&](const auto& other) {
        return static_cast<int>(other.size()) >= k && std::equal(w.begin(), w.begin() + k, other.begin());
      });
    };
    cue[id] = fixed_cue ? fixed_cue : std::max(1, len / 2);
    while (!fixed_cue && cue[id] < len && same_start(cue[id]) > 1) ++cue[id];
    if (len - cue[id] < 2) throw std::runtime_error("no two words left after the cue: " + w[0]);
  }

  htm_flow::HTMRegion region(cfg);
  const int layers = cfg.layers.size();
  const auto& top = region.layer(layers - 1);
  std::vector<Score> all(layers), sure(layers);
  std::map<std::string, Columns> words;
  std::vector<Columns> pools(n);
  long word_hits = 0, word_trials = 0, context_hits = 0, context_trials = 0;
  int forecast = 0, copied = 0, recognised = 0, trials = 0, empty = 0;

  std::mt19937 rng(std::stoul(o["--order"]));
  std::vector<int> order(n);
  std::iota(order.begin(), order.end(), 0);
  std::vector<Columns> prediction(layers);
  for (int pass = 0; pass < passes + extra; ++pass) {
    const bool scoring = pass >= passes;
    if (pass == passes) {
      rng.seed(43);
      std::iota(order.begin(), order.end(), 0);
    }
    std::shuffle(order.begin(), order.end(), rng);
    for (int id : order) {
      std::map<int, int> wins;
      std::vector<std::pair<int, Columns>> open;  // settled top layer predictions
      for (int i = 0; i < static_cast<int>(lines[id].size()); ++i) {
        const auto& word = lines[id][i];
        std::string guess;
        if (scoring && settled(id, i)) {
          double best = 0;
          for (const auto& [name, cols] : words) {
            int hits = 0;
            for (int c : cols) hits += std::binary_search(prediction[0].begin(), prediction[0].end(), c);
            const double s = cols.empty() ? 0 : double(hits) / cols.size();
            if (s > best) {
              best = s;
              guess = name;
            } else if (s == best) {
              guess.clear();
            }
          }
          ++word_trials;
          word_hits += guess == word;
          if (follows[lines[id][i - 1]].size() > 1) {
            ++context_trials;
            context_hits += guess == word;
          }
        }
        region.set_input(encoder.encode(word));
        region.step(1);
        if (scoring && settled(id, i)) open.push_back({i, prediction[layers - 1]});
        for (int l = 0; l < layers; ++l) {
          const auto cols = winners(region.layer(l));
          if (scoring && l == layers - 1) {
            for (auto& [start, waiting] : open) {
              const auto won = [&](int c) { return std::binary_search(cols.begin(), cols.end(), c); };
              const auto end = std::remove_if(waiting.begin(), waiting.end(), won);
              sure[l].later += waiting.end() - end;
              waiting.erase(end, waiting.end());
            }
          }
          if (scoring) {
            all[l].add(prediction[l], cols, bursting(region.layer(l)));
            if (settled(id, i)) sure[l].add(prediction[l], cols, bursting(region.layer(l)));
          }
          prediction[l] = predictive(region.layer(l));
        }
        words[word] = winners(region.layer(0));
        if (scoring && i + 1 == cue[id]) {
          ++trials;
          forecast += closest(pools, prediction[layers - 1]) == id;
          copied += closest(pools, winners(top)) == id;
        }
        if (i >= cue[id]) {
          for (int c : top.active_column_indices()) ++wins[c];
        }
      }
      Columns pool;
      for (const auto& [c, k] : wins) {
        if (k >= 2) pool.push_back(c);
      }
      if (scoring) recognised += closest(pools, pool) == id;
      else if (pass == passes - 1) {
        empty += pool.empty();
        pools[id] = pool;
      }
    }
  }

  std::printf("%s order=%s seed=%s passes=%d n=%d forecast=%d/%d copied=%d/%d recognise=%d/%d empty_pools=%d/%d "
              "word=%ld/%ld context=%ld/%ld",
              o["--label"].c_str(), o["--order"].c_str(), o["--seed"].c_str(), passes, n, forecast, trials, copied,
              trials, recognised, trials, empty, n, word_hits, word_trials, context_hits, context_trials);
  // "top" is the last layer, which holds the pools. "L0" names the words.
  for (int l : {0, layers - 1}) {
    const char* name = l ? "top" : "L0";
    std::printf(" %s_recall=%.4f %s_precision=%.4f %s_burst=%.4f %s_all_burst=%.4f", name, sure[l].recall(), name,
                sure[l].precision(), name, sure[l].burst(), name, all[l].burst());
  }
  std::printf(" top_later=%.4f\n", sure[layers - 1].eventual());
  return 0;
} catch (const std::exception& e) {
  std::fprintf(stderr, "stream_eval: %s\n", e.what());
  return 1;
}
