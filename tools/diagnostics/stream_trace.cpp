// Record what Layer 1 does on every word of a shuffled sentence stream.
//
// The tool only reads the network. It calls the const accessors of HTMLayer
// and never writes to a layer, so it cannot change learning. The stream and
// the seeds match run_sentence_trials() in tests/integration/test_text_htm.cpp.
//
// Output is one record per line. analyse_trace.py reads it.
//   S t pass sentence position word     start of a step
//   W layer col:learn:active:burst ...  winners, with hexadecimal cell masks
//   P col:mask ...                      Layer 1 cells predicting the next input
//   F col.cell.seg:kind:hits ...        Layer 1 segments that fired at t
//   D col.cell.seg kind before | after  a changed Layer 1 distal segment
// "kind" is the owner: s = claimed by sequence memory, p = pooling only.
// Synapses print as cell:permanence, where cell = column * cells + index.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <yaml-cpp/yaml.h>

#include <htm_flow/config_loader.hpp>

#include "runtime/text_runtime.hpp"

namespace {

using Segment = std::vector<std::pair<int, float>>;

struct Options {
  std::string file, config, out;
  int passes = 120;
  int extra = 5;
  unsigned order = 31;
  unsigned seed = 123;
  int from_pass = 0;
};

Options parse(int argc, char** argv) {
  Options o;
  for (int i = 1; i + 1 < argc; i += 2) {
    const std::string key = argv[i], value = argv[i + 1];
    if (key == "--file") o.file = value;
    else if (key == "--config") o.config = value;
    else if (key == "--out") o.out = value;
    else if (key == "--passes") o.passes = std::stoi(value);
    else if (key == "--extra") o.extra = std::stoi(value);
    else if (key == "--order") o.order = std::stoul(value);
    else if (key == "--seed") o.seed = std::stoul(value);
    else if (key == "--from-pass") o.from_pass = std::stoi(value);
    else throw std::invalid_argument("unknown option " + key);
  }
  if (o.file.empty() || o.config.empty() || o.out.empty() || argc % 2 == 0) {
    throw std::invalid_argument(
        "usage: stream_trace --file F --config C --out O [--passes N] [--extra N] "
        "[--order N] [--seed N] [--from-pass N]");
  }
  return o;
}

chat_htm::WordRowEncoder make_encoder(const std::string& path, int rows, int cols) {
  chat_htm::WordRowEncoder::Params p;
  p.rows = rows;
  p.cols = cols;
  const auto node = YAML::LoadFile(path)["encoder"];
  if (node["letter_bits"]) p.letter_bits = node["letter_bits"].as<int>();
  if (node["alphabet"]) p.alphabet = node["alphabet"].as<std::string>();
  return chat_htm::WordRowEncoder(p);
}

std::vector<Segment> read_segments(const htm_flow::HTMLayer& layer) {
  const auto& cfg = layer.config();
  std::vector<Segment> out;
  out.reserve(static_cast<std::size_t>(layer.num_columns()) * cfg.cells_per_column *
              cfg.max_segments_per_cell);
  for (int col = 0; col < layer.num_columns(); ++col) {
    for (int cell = 0; cell < cfg.cells_per_column; ++cell) {
      for (int seg = 0; seg < cfg.max_segments_per_cell; ++seg) {
        const auto q = layer.query_distal(col % cfg.num_column_cols, col / cfg.num_column_cols, cell, seg);
        Segment s;
        for (const auto& syn : q.synapses) {
          if (syn.permanence <= 0) continue;
          const int target = syn.dst_column_y * cfg.num_column_cols + syn.dst_column_x;
          s.push_back({target * cfg.cells_per_column + syn.dst_cell, syn.permanence});
        }
        std::sort(s.begin(), s.end());
        out.push_back(std::move(s));
      }
    }
  }
  return out;
}

void print_segment(std::FILE* f, const Segment& s) {
  for (const auto& [cell, perm] : s) std::fprintf(f, " %d:%.3f", cell, perm);
}

}  // namespace

int main(int argc, char** argv) try {
  const Options o = parse(argc, argv);
  auto cfg = htm_flow::load_region_config(o.config);
  cfg.layers.at(0).random_seed = o.seed;
  cfg.layers.at(1).random_seed = o.seed + 1;
  const auto encoder = make_encoder(o.config, cfg.layers[0].num_input_rows, cfg.layers[0].num_input_cols);

  std::ifstream in(o.file);
  if (!in) throw std::runtime_error("cannot read " + o.file);
  std::vector<std::vector<std::string>> lines;
  for (std::string line; std::getline(in, line);) {
    if (!line.empty()) lines.push_back(chat_htm::WordChunker::from_string(line).words());
  }
  if (lines.empty()) throw std::runtime_error("no sentences in " + o.file);

  struct Step { int pass, sentence, position; };
  std::vector<Step> steps;
  std::string text;
  std::mt19937 rng(o.order);
  std::vector<int> order(lines.size());
  std::iota(order.begin(), order.end(), 0);
  for (int pass = 0; pass < o.passes + o.extra; ++pass) {
    if (pass == o.passes) {
      rng.seed(43);
      std::iota(order.begin(), order.end(), 0);
    }
    std::shuffle(order.begin(), order.end(), rng);
    for (int id : order) {
      for (int w = 0; w < static_cast<int>(lines[id].size()); ++w) {
        steps.push_back({pass + 1, id, w + 1});
        text += lines[id][w] + ' ';
      }
    }
  }

  chat_htm::TextRuntime rt(
      cfg, std::make_unique<chat_htm::WordChunker>(chat_htm::WordChunker::from_string(text)),
      encoder, "stream_trace");
  std::FILE* f = std::fopen(o.out.c_str(), "w");
  if (!f) throw std::runtime_error("cannot write " + o.out);

  const auto& top = rt.region().layer(1);
  const int cells = top.config().cells_per_column;
  const int slots = top.config().max_segments_per_cell;
  std::vector<Segment> before;
  for (const auto& s : steps) {
    const bool record = s.pass >= o.from_pass;
    if (record && before.empty()) before = read_segments(top);
    rt.step(1);
    if (!record) continue;
    const int t = top.timestep();
    std::fprintf(f, "S %d %d %d %d %s\n", t, s.pass, s.sentence, s.position, rt.last_word().c_str());
    for (int l = 0; l < 2; ++l) {
      const auto& layer = rt.region().layer(l);
      const auto snap = layer.snapshot();
      auto winners = layer.active_column_indices();
      std::sort(winners.begin(), winners.end());
      const auto& bursts = layer.burst_columns_time();
      std::fprintf(f, "W %d", l);
      for (int col : winners) {
        const auto& m = snap.column_cell_masks[col];
        std::fprintf(f, " %d:%llx:%llx:%d", col, static_cast<unsigned long long>(m.learning),
                     static_cast<unsigned long long>(m.active),
                     bursts[2 * col] == t || bursts[2 * col + 1] == t);
      }
      std::fputc('\n', f);
      if (l == 0) continue;
      std::fputc('P', f);
      for (int col = 0; col < layer.num_columns(); ++col) {
        const auto mask = snap.column_cell_masks[col].predictive;
        if (mask) std::fprintf(f, " %d:%llx", col, static_cast<unsigned long long>(mask));
      }
      std::fputc('\n', f);
    }
    // Segments fired on the synapses that existed before this step's learning.
    const auto snap = top.snapshot();
    const auto& fired = top.active_segments_time();
    const auto& claimed = top.sequence_segments_time();
    std::fputc('F', f);
    for (int i = 0; i < static_cast<int>(before.size()); ++i) {
      if (fired[i] != t) continue;
      int hits = 0;
      for (const auto& [cell, perm] : before[i]) {
        hits += perm > top.config().connect_permanence &&
                (snap.column_cell_masks[cell / cells].learning >> (cell % cells) & 1);
      }
      std::fprintf(f, " %d.%d.%d:%c:%d", i / slots / cells, i / slots % cells, i % slots,
                   claimed[i] >= 0 ? 's' : 'p', hits);
    }
    std::fputc('\n', f);
    auto after = read_segments(top);
    for (int i = 0; i < static_cast<int>(after.size()); ++i) {
      if (after[i] == before[i]) continue;
      std::fprintf(f, "D %d.%d.%d %c", i / slots / cells, i / slots % cells, i % slots,
                   claimed[i] >= 0 ? 's' : 'p');
      print_segment(f, before[i]);
      std::fputs(" |", f);
      print_segment(f, after[i]);
      std::fputc('\n', f);
    }
    before = std::move(after);
  }
  std::fclose(f);
  return 0;
} catch (const std::exception& e) {
  std::fprintf(stderr, "stream_trace: %s\n", e.what());
  return 1;
}
