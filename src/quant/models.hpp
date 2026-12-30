#pragma once
#include "quant/portfolio.hpp"
#include "quant/research.hpp"
namespace rv::quant {
struct Regression {
  Vec coefficients, residuals, se;
  double pivot_ratio;
};
Regression ols(const Rows& x, const Vec& y);
Vec quantile_line(const Vec& x, const Vec& y, double q);
std::vector<Inference> fama_macbeth(const std::vector<Rows>& x, const Rows& y, size_t lags);
Metric cgo(const Vec& prices, const Vec& turnover);
struct Fundamental {
  int event{}, available{};
  double size{}, book_market{}, profit{}, investment{};
};
Vec five_factors(const std::vector<Fundamental>& data, int decision, const Vec& next, double rf);
struct Stump {
  size_t column{};
  double cut{}, left{}, right{};
};
struct Model {
  std::string kind;
  Vec centers, scale, weights, importance;
  std::vector<Stump> trees;
  Rows hidden;
  double intercept{};
  double predict(Vec x) const;
  void save(std::ostream&) const;
  static Model load(std::istream&);
};
Model fit(const std::string&, Rows x, const Vec& y, double penalty, uint64_t seed);
Vec features(const Panel&, const Rows&, size_t t, size_t i);
inline const std::vector<std::string> registry{"last",  "momentum5",  "momentum21",
                                               "vol21", "log_volume", "drawdown21"};
struct Fold {
  size_t first, last;
  double penalty, train_us, inference_us;
  Metrics scores;
  Model model;
};
struct Forecast {
  Rows scores;
  std::vector<Fold> folds;
};
Forecast walk_forward(const Panel&, const Rows&, const std::string& kind, size_t start, size_t step,
                      uint64_t seed);
}  // namespace rv::quant
