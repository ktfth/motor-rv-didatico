#include "quant/research.hpp"

#include <bit>
#include <random>
namespace rv::quant {
Pbo cscv(const Rows& columns, size_t blocks, size_t limit, uint64_t seed) {
  require(columns.size() >= 2 && blocks >= 2 && blocks <= 60 && blocks % 2 == 0 && limit > 0 &&
              limit <= 1000000,
          "CSCV inválida");
  size_t n = columns.front().size();
  require(n % blocks == 0 && n >= 2 * blocks, "blocos desiguais ou curtos");
  for (auto& col : columns) require(col.size() == n, "estratégias desalinhadas");
  uint64_t combinations = 1;
  for (size_t i = 1; i <= blocks / 2; ++i) combinations = combinations * (blocks / 2 + i) / i;
  Pbo p;
  p.approximate = combinations > limit;
  auto eval = [&](uint64_t mask) {
    Vec train, test;
    for (const auto& column : columns) {
      Vec a, b;
      for (size_t i = 0; i < n; ++i)
        ((mask >> (i / (n / blocks))) & 1 ? a : b).push_back(column[i]);
      // Desempenho definido como retorno médio diário, inclusive quando a variância é zero.
      train.push_back(mean(a));
      test.push_back(mean(b));
    }
    size_t best = static_cast<size_t>(std::max_element(train.begin(), train.end()) - train.begin());
    auto ranks_oos = ranks(test);
    double w = ranks_oos[best] / num(columns.size() + 1);
    double l = std::log(w / (1 - w));
    if (l <= 0) p.probability += 1;
    p.splits.push_back({best, train[best], test[best], l, ranks(train), ranks_oos});
  };
  if (p.approximate) {
    std::mt19937_64 rng(seed);
    std::vector<size_t> indices(blocks);
    std::iota(indices.begin(), indices.end(), 0u);
    for (size_t j = 0; j < limit; ++j) {
      std::shuffle(indices.begin(), indices.end(), rng);
      uint64_t mask = 0;
      for (size_t i = 0; i < blocks / 2; ++i) mask |= 1ULL << indices[i];
      eval(mask);
    }
  } else {
    uint64_t mask = (1ULL << (blocks / 2)) - 1;
    while (mask < (1ULL << blocks)) {
      eval(mask);
      uint64_t low = mask & (~mask + 1), next = mask + low;
      mask = next | (((next ^ mask) >> 2) / low);
    }
  }
  p.probability /= num(p.splits.size());
  return p;
}
Inference hac(const Vec& x, size_t lags) {
  require(x.size() > 1 && lags < x.size(), "lags HAC inválidos");
  double m = mean(x), v = 0;
  for (size_t l = 0; l <= lags; ++l) {
    double gamma = 0;
    for (size_t t = l; t < x.size(); ++t) gamma += (x[t] - m) * (x[t - l] - m);
    v += gamma * (l == 0 ? 1 : 2 * (1 - num(l) / num(lags + 1)));
  }
  require(std::isfinite(v), "HAC fora da escala");
  double se = std::sqrt(std::max(0., v)) / num(x.size());
  if (se == 0) return {m, {}, {}, {}, {}, {}};
  return {m,
          se,
          m / se,
          std::erfc(std::abs(m / se) / std::sqrt(2.)),
          m - 1.95996398454 * se,
          m + 1.95996398454 * se};
}
Adjusted adjust(const Vec& p) {
  size_t n = p.size();
  Adjusted out{Vec(n), Vec(n), Vec(n)};
  std::vector<size_t> idx(n);
  std::iota(idx.begin(), idx.end(), 0u);
  for (double v : p) require(v >= 0 && v <= 1, "p inválido");
  std::sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return p[a] < p[b]; });
  double h = 0, bh = 1;
  for (size_t j = 0; j < n; ++j) {
    auto i = idx[j];
    out.bonferroni[i] = std::min(1., num(n) * p[i]);
    h = std::max(h, std::min(1., num(n - j) * p[i]));
    out.holm[i] = h;
    i = idx[n - j - 1];
    bh = std::min(bh, num(n) * p[i] / num(n - j));
    out.bh[i] = bh;
  }
  return out;
}
Metrics monte_carlo(const Vec& x, const Scenario& s) {
  require(std::all_of(x.begin(), x.end(), [](double r) { return std::isfinite(r) && r >= -1; }),
          "histórico de retornos inválido");
  require(std::isfinite(s.vol) && std::isfinite(s.bear) && std::isfinite(s.extra_cost) &&
              s.paths > 0 && s.horizon > 0 && s.block > 0 && s.vol >= 0 && s.crash >= 0 &&
              s.crash <= 1 && s.bear >= 0 && s.extra_cost >= 0,
          "cenário inválido");
  require(s.method == "normal" || s.method == "student" || s.method == "bootstrap" ||
              s.method == "block" || s.method == "skew",
          "distribuição desconhecida");
  std::mt19937_64 gen(s.seed);
  std::normal_distribution<double> norm;
  std::student_t_distribution<double> heavy(5);
  double mu = mean(x), sd = std::sqrt(variance(x));
  std::uniform_int_distribution<size_t> pick(0, x.size() - 1);
  Vec finals, dds, recoveries, r(s.horizon);
  size_t losses = 0, idx = 0;
  for (size_t k = 0; k < s.paths; ++k) {
    double wealth = 1;
    for (size_t t = 0; t < s.horizon; ++t) {
      if (s.method == "bootstrap" || t % s.block == 0) idx = pick(gen);
      double delta = x[idx] - mu;
      idx = (idx + 1) % x.size();
      if (s.method == "skew") {
        double z = norm(gen);
        delta = sd * (1 - z * z) / std::sqrt(2.);
      }
      if (s.method == "normal") delta = sd * norm(gen);
      if (s.method == "student") delta = sd * heavy(gen) * std::sqrt(.6);
      r[t] = std::max(
          -1., mu + s.vol * delta - s.extra_cost - s.bear - (t == s.horizon / 2 ? s.crash : 0.));
      wealth *= 1 + r[t];
      require(std::isfinite(wealth), "trajetória excedeu limite numérico");
    }
    auto d = drawdown(r);
    dds.push_back(d.loss);
    if (d.recovery) recoveries.push_back(*d.recovery);
    finals.push_back(wealth - 1);
    if (wealth < 1) ++losses;
  }
  return {{"paths", num(s.paths)},
          {"loss_probability", num(losses) / num(s.paths)},
          {"p05", quantile(finals, .05)},
          {"median", quantile(finals, .5)},
          {"p95", quantile(finals, .95)},
          {"worst", quantile(finals, 0)},
          {"es95", tail(finals, .95).es},
          {"drawdown95", quantile(dds, .95)},
          {"recovered", num(recoveries.size())},
          {"mean_recovery", recoveries.empty() ? Metric{} : Metric(mean(recoveries))}};
}
}  // namespace rv::quant
