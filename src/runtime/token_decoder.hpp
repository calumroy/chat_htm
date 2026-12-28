#pragma once

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace chat_htm {

// Each token uses the columns that won the last time it appeared.
class TokenDecoder {
public:
  void observe(const std::string& token, const std::vector<int>& columns) {
    patterns_[token] = columns;
  }

  // Only a unique, positive match counts. Never break ties by word order.
  template <typename IsPredicted>
  std::optional<std::string> predict(IsPredicted predicted) const {
    std::optional<std::string> choice;
    double best = 0;
    for (const auto& [token, cols] : patterns_) {
      if (cols.empty()) continue;
      const auto hits = std::count_if(cols.begin(), cols.end(), predicted);
      const double score = static_cast<double>(hits) / cols.size();
      if (score > best) {
        best = score;
        choice = token;
      } else if (score == best) {
        choice.reset();
      }
    }
    return choice;
  }

private:
  std::map<std::string, std::vector<int>> patterns_;
};

}  // namespace chat_htm
