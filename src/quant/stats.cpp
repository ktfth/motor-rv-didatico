#include "quant/stats.hpp"
namespace rv::quant {
double mean(const Vec& x) {
  require(!x.empty(), "série vazia");
  double m = 0;
  size_t n = 0;
  for (double a : x) {
    require(std::isfinite(a), "observação não finita");
    m += (a - m) / num(++n);
  }
  require(std::isfinite(m), "média fora da escala");
  return m;
}
double variance(const Vec& x) {
  require(x.size() > 1, "variância requer duas observações");
  double m = mean(x), s = 0;
  for (double a : x) s += (a - m) * (a - m);
  require(std::isfinite(s), "variância fora da escala");
  return s / num(x.size() - 1);
}
Metric correlation(const Vec& x, const Vec& y) {
  require(x.size() == y.size() && x.size() > 1, "séries incompatíveis");
  double a = mean(x), b = mean(y), c = 0;
  for (size_t i = 0; i < x.size(); ++i) c += (x[i] - a) * (y[i] - b);
  return ratio(c / num(x.size() - 1), std::sqrt(variance(x)) * std::sqrt(variance(y)));
}
Vec ranks(const Vec& x) {
  (void)mean(x);
  std::vector<size_t> idx(x.size());
  std::iota(idx.begin(), idx.end(), 0u);
  std::sort(idx.begin(), idx.end(), [&](auto i, auto j) { return x[i] < x[j]; });
  Vec r(x.size());
  for (size_t i = 0; i < x.size();) {
    size_t j = i + 1;
    while (j < x.size() && x[idx[i]] == x[idx[j]]) ++j;
    for (size_t k = i; k < j; ++k) r[idx[k]] = num(i + j + 1) / 2;
    i = j;
  }
  return r;
}
double quantile(Vec x, double q) {
  require(q >= 0 && q <= 1, "quantil inválido");
  (void)mean(x);
  std::sort(x.begin(), x.end());
  double pos = q * num(x.size() - 1);
  auto i = static_cast<size_t>(pos);
  return std::lerp(x[i], x[std::min(i + 1, x.size() - 1)], pos - num(i));
}
double lpm(const Vec& x, double target, double p) {
  require(p > 0 && std::isfinite(p) && std::isfinite(target), "parâmetros de LPM");
  (void)mean(x);
  double s = 0;
  for (double a : x) s += std::pow(std::max(0., target - a), p);
  require(std::isfinite(s), "LPM fora de escala");
  return s / num(x.size());
}
Tail tail(Vec x, double confidence) {
  require(confidence > 0 && confidence < 1, "confiança inválida");
  (void)mean(x);
  std::sort(x.begin(), x.end());
  double mass = (1 - confidence) * num(x.size());
  if (std::round(mass) > 0 && std::abs(mass - std::round(mass)) < 1e-11) mass = std::round(mass);
  double s = 0;
  for (size_t i = 0; i < x.size() && num(i) < mass; ++i) s -= x[i] * std::min(1., mass - num(i));
  return {-x[std::min(x.size() - 1, static_cast<size_t>(mass))], s / mass};
}
Drawdown drawdown(const Vec& r) {
  Drawdown d;
  double v = 1, peak = 1;
  size_t start = 0, bottom = 0;
  for (size_t i = 0; i < r.size(); ++i) {
    require(r[i] >= -1 && std::isfinite(r[i]), "retorno inválido");
    v *= 1 + r[i];
    require(std::isfinite(v), "patrimônio fora da escala");
    if (v >= peak) {
      if (bottom && !d.recovery) d.recovery = num(i + 1 - bottom);
      peak = v;
      start = i + 1;
    } else {
      d.duration = std::max(d.duration, i + 1 - start);
      if (1 - v / peak > d.loss) {
        d.loss = 1 - v / peak;
        bottom = i + 1;
        d.recovery.reset();
      }
    }
  }
  return d;
}
Metrics metrics(const Vec& r, const Vec& b, double rf, double periods, double confidence) {
  require(r.size() > 1 && periods > 0 && std::isfinite(periods) && std::isfinite(rf),
          "amostra ou frequência inválida");
  auto dd = drawdown(r);
  auto t = tail(r, confidence);
  double m = mean(r), vol = std::sqrt(variance(r)), down = std::sqrt(lpm(r, rf, 2));
  double wealth = 1, profit = 0, loss = 0, hits = 0;
  for (double v : r) {
    wealth *= 1 + v;
    profit += std::max(v, 0.);
    loss += std::max(-v, 0.);
    hits += v > 0 ? 1 : 0;
  }
  double cagr = std::pow(wealth, periods / num(r.size())) - 1, scale = std::sqrt(periods);
  Metrics out{{"net", wealth - 1},
              {"annual_mean", periods * m},
              {"cagr", cagr},
              {"vol", scale * vol},
              {"downside", scale * down},
              {"sharpe", ratio((m - rf) * scale, vol)},
              {"sortino", ratio((m - rf) * scale, down)},
              {"calmar", ratio(cagr, dd.loss)},
              {"max_drawdown", dd.loss},
              {"duration", num(dd.duration)},
              {"recovery", dd.recovery},
              {"var", t.var},
              {"es", t.es},
              {"hit_rate", hits / num(r.size())},
              {"profit_factor", ratio(profit, loss)},
              {"expectancy", m},
              {"alpha", {}},
              {"beta", {}},
              {"tracking_error", {}},
              {"information_ratio", {}}};
  if (!b.empty()) {
    require(r.size() == b.size(), "benchmark desalinhado");
    Vec active;
    for (size_t i = 0; i < r.size(); ++i) active.push_back(r[i] - b[i]);
    double te = std::sqrt(variance(active));
    out["tracking_error"] = scale * te;
    out["information_ratio"] = ratio(scale * mean(active), te);
    if (auto c = correlation(r, b)) {
      double beta = *c * vol / std::sqrt(variance(b));
      out["beta"] = beta;
      out["alpha"] = m - rf - beta * (mean(b) - rf);
    } else if (variance(b) > 0) {
      out["beta"] = 0;
      out["alpha"] = m - rf;
    }
  }
  for (const auto& [key, v] : out)
    if (v) require(std::isfinite(*v), "métrica inválida " + key);
  return out;
}
double risk2(const Vec& w, const Vec& s) {
  require(s.size() == w.size() * w.size() && !w.empty(), "dimensão da matriz");
  double v = 0;
  for (size_t i = 0; i < w.size(); ++i)
    for (size_t j = 0; j < w.size(); ++j) v += w[i] * w[j] * s[i * w.size() + j];
  require(std::isfinite(v) && v >= -1e-12, "risco inválido");
  return std::max(0., v);
}
// Razão menor/maior pivô de Cholesky, zero sinaliza degeneração.
static double pivots(Vec s, size_t n) {
  double lo = 0, hi = 0;
  for (size_t i = 0; i < n; ++i)
    for (size_t j = 0; j <= i; ++j) {
      double a = s[i * n + j];
      for (size_t k = 0; k < j; ++k) a -= s[i * n + k] * s[j * n + k];
      if (i == j) {
        if (a <= 0) return 0;
        lo = i ? std::min(lo, a) : a;
        hi = std::max(hi, a);
        s[i * n + j] = std::sqrt(a);
      } else
        s[i * n + j] = a / s[j * n + j];
    }
  return lo / hi;
}
Covariance covariance(const Rows& x) {
  require(x.size() > 1 && !x.front().empty(), "amostra insuficiente");
  const size_t n = x.front().size(), m = x.size();
  double t = num(m);
  Covariance c;
  c.mu.resize(n);
  Vec y(m * n), s(n * n), pi(n * n), theta(n * n);
  for (size_t k = 0; k < m; ++k) {
    require(x[k].size() == n, "painel irregular");
    for (size_t i = 0; i < n; ++i) {
      double a = x[k][i];
      require(std::isfinite(a), "dado inválido");
      c.mu[i] += (a - c.mu[i]) / num(k + 1);
    }
  }
  for (size_t i = 0; i < n; ++i)
    for (size_t k = 0; k < m; ++k) y[i * m + k] = x[k][i] - c.mu[i];
  for (size_t i = 0; i < n; ++i)
    for (size_t j = 0; j <= i; ++j) {
      double ab = 0, aabb = 0, aaab = 0, abbb = 0;
      for (size_t k = 0; k < m; ++k) {
        double a = y[i * m + k], b = y[j * m + k], p = a * b;
        ab += p;
        aabb += p * p;
        aaab += a * a * p;
        abbb += b * b * p;
      }
      ab /= t;
      s[i * n + j] = s[j * n + i] = ab;
      pi[i * n + j] = pi[j * n + i] = aabb / t - ab * ab;
      theta[i * n + j] = aaab / t;
      theta[j * n + i] = abbb / t;
    }
  c.sample = s;
  for (auto& a : c.sample) a *= t / (t - 1);
  c.correlation.resize(n * n);
  c.target = s;
  c.shrunk = s;
  double avg = 0, pairs = 0;
  for (size_t i = 0; i < n; ++i)
    for (size_t j = 0; j < n; ++j) {
      double den = std::sqrt(s[i * n + i] * s[j * n + j]);
      if (den > 0) {
        double r = s[i * n + j] / den;
        c.correlation[i * n + j] = r;
        if (i != j) {
          avg += r;
          ++pairs;
        }
      }
    }
  if (pairs > 0) avg /= pairs;
  double gamma = 0, numerator = 0;
  for (size_t i = 0; i < n; ++i)
    for (size_t j = 0; j < n; ++j)
      if (i != j) {
        auto k = i * n + j;
        double a = s[i * n + i], b = s[j * n + j];
        c.target[k] = avg * std::sqrt(a * b);
        double diff = s[k] - c.target[k];
        gamma += diff * diff;
        if (a > 0 && b > 0) numerator += pi[k] - avg * std::sqrt(b / a) * (theta[k] - a * s[k]);
      }
  require(std::isfinite(gamma) && std::isfinite(numerator), "momentos fora da escala");
  c.delta = gamma > 0 ? std::clamp(numerator / (gamma * t), 0., 1.) : 0;
  for (size_t k = 0; k < s.size(); ++k) c.shrunk[k] = std::lerp(s[k], c.target[k], c.delta);
  c.condition_sample = pivots(s, n);
  c.condition_shrunk = pivots(c.shrunk, n);
  return c;
}
}  // namespace rv::quant
