#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>
namespace rv::quant {
using Vec = std::vector<double>;
using Rows = std::vector<Vec>;
using Metric = std::optional<double>;
using Metrics = std::map<std::string, Metric>;
inline void require(bool condition, const char* msg) {
  if (!condition) throw std::invalid_argument(msg);
}
inline void require(bool condition, const std::string& msg) {
  if (!condition) throw std::invalid_argument(msg);
}
inline double num(size_t n) {
  return static_cast<double>(n);
}
inline double sum(const Vec& x) {
  return std::accumulate(x.begin(), x.end(), 0.0);
}
inline double dot(const Vec& a, const Vec& b) {
  require(a.size() == b.size(), "dimensões distintas");
  return std::inner_product(a.begin(), a.end(), b.begin(), 0.0);
}
inline Metric ratio(double x, double y) {
  if (y == 0) return {};
  require(std::isfinite(x / y), "razão inválida");
  return x / y;
}
double mean(const Vec&);
double variance(const Vec&);
Metric correlation(const Vec&, const Vec&);
Vec ranks(const Vec&);
double quantile(Vec, double);
double lpm(const Vec&, double target, double p);
struct Tail {
  double var, es;
};
Tail tail(Vec, double confidence);
struct Drawdown {
  double loss{};
  size_t duration{};
  Metric recovery;
};
Drawdown drawdown(const Vec&);
Metrics metrics(const Vec& returns, const Vec& benchmark = {}, double rf = 0, double periods = 252,
                double confidence = .95);
struct Covariance {
  Vec mu, sample, target, shrunk;
  std::vector<Metric> correlation;
  double delta{}, condition_sample{}, condition_shrunk{};
};
Covariance covariance(const Rows& returns);
double risk2(const Vec& weights, const Vec& matrix);
}  // namespace rv::quant
