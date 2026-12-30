#pragma once
#include "quant/simulation.hpp"
namespace rv::quant {
struct Limits {
  Vec cap, liquidity;
  std::vector<std::string> sector;
  std::map<std::string, double> sectors;
  double exposure = 1, turnover = 2;
};
struct Objective {
  double lambda = 1, trading = 0, holding = 0;
  size_t horizon = 1, iterations = 2000;
  double tolerance = 1e-8;
  bool invested = true;
};
struct Solution {
  Rows plan;
  std::string status;
  size_t iterations{};
  double residual{}, violation{}, micros{};
};
Solution optimize(const Vec& mu, const Vec& cov, const Vec& current, const Limits&,
                  const Objective&, const Rows& downside = {});
std::vector<Solution> frontier(const Covariance&, const Limits&, const Vec& penalties);
Vec momentum(const Rows&, size_t t, size_t window, size_t skip);
Vec selected(const Vec& scores, const std::vector<bool>& eligible, const Vec& current,
             const Config&, bool absolute = false);
struct Decision {
  Vec weights;
  std::optional<Solution> solver;
};
Decision strategy(const std::string& name, const Panel&, const Rows&, size_t t, const Vec& current,
                  const Config&);
}  // namespace rv::quant
