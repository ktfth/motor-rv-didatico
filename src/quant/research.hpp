#pragma once
#include "quant/stats.hpp"
namespace rv::quant {
struct Split {
  size_t winner;
  double train, test, logit;
  Vec train_ranks, test_ranks;
};
struct Pbo {
  double probability{};
  bool approximate{};
  std::vector<Split> splits;
};
Pbo cscv(const Rows& columns, size_t blocks, size_t limit, uint64_t seed);
struct Inference {
  double estimate;
  Metric se, t, p, lower, upper;
};
Inference hac(const Vec&, size_t lags);
struct Adjusted {
  Vec bonferroni, holm, bh;
};
Adjusted adjust(const Vec& p);
struct Scenario {
  std::string method = "block";
  size_t paths = 10000, horizon = 252, block = 10;
  uint64_t seed = 42;
  double vol = 1, crash = 0, bear = 0, extra_cost = 0;
};
Metrics monte_carlo(const Vec& history, const Scenario&);
}  // namespace rv::quant
