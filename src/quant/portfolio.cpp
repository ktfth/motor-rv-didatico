#include "quant/portfolio.hpp"

#include <chrono>
namespace rv::quant {
namespace {
Vec project(Vec x, const Vec& cap, double budget, bool full) {
  double lo = 0, hi = 0, s = 0;
  for (size_t i = 0; i < x.size(); ++i) {
    lo = std::min(lo, x[i] - cap[i]);
    hi = std::max(hi, x[i]);
    s += std::clamp(x[i], 0., cap[i]);
  }
  if (!full && s <= budget) lo = hi = 0;
  for (int iter = 0; iter < 64 && hi > lo; ++iter) {
    double mid = (lo + hi) / 2, total = 0;
    for (size_t i = 0; i < x.size(); ++i) total += std::clamp(x[i] - mid, 0., cap[i]);
    if (total > budget)
      lo = mid;
    else
      hi = mid;
  }
  for (size_t i = 0; i < x.size(); ++i) x[i] = std::clamp(x[i] - hi, 0., cap[i]);
  return x;
}
double distance(const Vec& a, const Vec& b) {
  double d = 0;
  for (size_t i = 0; i < a.size(); ++i) d += std::abs(a[i] - b[i]);
  return d;
}
}  // namespace
Solution optimize(const Vec& mu, const Vec& cov, const Vec& current, const Limits& lim,
                  const Objective& obj, const Rows& downside) {
  const auto start = std::chrono::steady_clock::now();
  const size_t n = mu.size();
  Solution sol;
  auto finish = [&](const std::string& name) {
    sol.status = name;
    sol.micros =
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
    return sol;
  };
  require(n && lim.cap.size() == n && current.size() == n && cov.size() == n * n &&
              obj.horizon > 0 && obj.horizon <= 120 && obj.lambda >= 0 && obj.trading >= 0 &&
              obj.holding >= 0 && obj.tolerance > 0,
          "configuração do otimizador");
  require(lim.exposure >= 0 && lim.exposure <= 1 && lim.turnover >= 0 &&
              (lim.liquidity.empty() || lim.liquidity.size() == n) &&
              (lim.sectors.empty() || lim.sector.size() == n),
          "limites inválidos");
  double bound = 0;
  for (size_t i = 0; i < n; ++i) {
    require(lim.cap[i] >= 0 && lim.cap[i] <= 1 && std::isfinite(mu[i]) && current[i] >= 0 &&
                current[i] <= 1 && (lim.liquidity.empty() || lim.liquidity[i] >= 0),
            "limite individual");
    double row = 0;
    for (size_t j = 0; j < n; ++j) {
      double a = cov[i * n + j];
      require(std::isfinite(a) && std::abs(a - cov[j * n + i]) < 1e-10, "matriz não simétrica");
      row += std::abs(a);
    }
    bound = std::max(bound, row);
  }
  if (!downside.empty()) {
    bound = 0;
    for (const auto& x : downside) {
      require(x.size() == n, "cenário incompatível");
      bound += dot(x, x) / num(downside.size());
    }
  }
  if (obj.invested && sum(lim.cap) + 1e-12 < lim.exposure) {
    sol.violation = lim.exposure - sum(lim.cap);
    return finish("infeasible");
  }
  // Projeção na interseção de caixa, setores e limites de negociação entre vizinhos.
  auto constrain = [&](Rows& plan) {
    for (size_t k = 0; k < 80; ++k) {
      double error = 0;
      for (size_t t = 0; t < plan.size(); ++t) {
        auto& x = plan[t];
        auto before = x;
        x = project(x, lim.cap, lim.exposure, obj.invested);
        for (const auto& [sector, cap] : lim.sectors) {
          require(cap >= 0 && cap <= 1, "teto setorial inválido");
          Vec sub;
          std::vector<size_t> idx;
          for (size_t i = 0; i < n; ++i)
            if (lim.sector[i] == sector) {
              idx.push_back(i);
              sub.push_back(x[i]);
            }
          auto z = project(sub, sub, cap, false);
          for (size_t i = 0; i < idx.size(); ++i) x[idx[i]] = z[i];
        }
        const Vec& old = t ? plan[t - 1] : current;
        Vec a(n);
        for (size_t i = 0; i < n; ++i) a[i] = std::abs(x[i] - old[i]);
        auto size = project(a, lim.liquidity.empty() ? a : lim.liquidity, lim.turnover, false);
        for (size_t i = 0; i < n; ++i) x[i] = old[i] + std::copysign(size[i], x[i] - old[i]);
        error = std::max(error, distance(x, before));
      }
      if (error < 1e-11) break;
    }
  };
  auto violation = [&](const Rows& plan) {
    double v = 0;
    for (size_t t = 0; t < plan.size(); ++t) {
      const auto& x = plan[t];
      const auto& old = t ? plan[t - 1] : current;
      double gap = sum(x) - lim.exposure;
      v = std::max({v, obj.invested ? std::abs(gap) : gap, distance(x, old) - lim.turnover});
      for (size_t i = 0; i < n; ++i) {
        v = std::max({v, -x[i], x[i] - lim.cap[i]});
        if (!lim.liquidity.empty()) v = std::max(v, std::abs(x[i] - old[i]) - lim.liquidity[i]);
      }
      for (const auto& [sector, cap] : lim.sectors) {
        double s = 0;
        for (size_t i = 0; i < n; ++i)
          if (lim.sector[i] == sector) s += x[i];
        v = std::max(v, s - cap);
      }
    }
    return v;
  };
  sol.plan.assign(obj.horizon, current);
  constrain(sol.plan);
  sol.violation = violation(sol.plan);
  if (sol.violation > 1e-7) return finish("infeasible_projection");
  const double smooth = .001;
  const double step = 1 / std::max(1e-6, 2 * obj.lambda * bound + 4 * obj.trading / smooth);
  for (size_t it = 0; it < obj.iterations; ++it) {
    Rows next = sol.plan;
    for (size_t t = 0; t < obj.horizon; ++t) {
      const Vec& x = sol.plan[t];
      const Vec& old = t ? sol.plan[t - 1] : current;
      Vec grad(n, obj.holding);
      for (size_t i = 0; i < n; ++i) {
        grad[i] -= mu[i];
        if (downside.empty())
          for (size_t j = 0; j < n; ++j) grad[i] += 2 * obj.lambda * cov[i * n + j] * x[j];
        auto slope = [&](double dx) { return obj.trading * dx / std::hypot(dx, smooth); };
        grad[i] += slope(x[i] - old[i]);
        if (t + 1 < obj.horizon) grad[i] += slope(x[i] - sol.plan[t + 1][i]);
      }
      for (auto& scenario : downside) {
        double scale = 2 * obj.lambda * std::min(0., dot(x, scenario)) / num(downside.size());
        for (size_t i = 0; i < n; ++i) grad[i] += scale * scenario[i];
      }
      for (size_t i = 0; i < n; ++i) {
        next[t][i] -= step * grad[i];
        require(std::isfinite(next[t][i]), "gradiente inválido");
      }
    }
    constrain(next);
    sol.residual = 0;
    for (size_t t = 0; t < obj.horizon; ++t)
      sol.residual = std::max(sol.residual, distance(next[t], sol.plan[t]));
    sol.plan = std::move(next);
    sol.iterations = it + 1;
    sol.violation = violation(sol.plan);
    if (sol.residual < obj.tolerance && sol.violation <= 1e-8) return finish("converged");
  }
  return finish("iteration_limit");
}
std::vector<Solution> frontier(const Covariance& c, const Limits& l, const Vec& penalties) {
  std::vector<Solution> out;
  for (double lambda : penalties) {
    Objective o;
    o.lambda = lambda;
    out.push_back(optimize(c.mu, c.sample, Vec(c.mu.size()), l, o));
  }
  return out;
}
Vec momentum(const Rows& r, size_t t, size_t window, size_t skip) {
  require(t <= r.size() && skip <= t && window > 0 && window <= t - skip, "histórico insuficiente");
  Vec scores(r[0].size(), 1);
  for (size_t k = t - skip - window; k < t - skip; ++k) {
    require(r[k].size() == scores.size(), "painel irregular");
    for (size_t i = 0; i < scores.size(); ++i) scores[i] *= 1 + r[k][i];
  }
  for (auto& x : scores) {
    x -= 1;
    require(std::isfinite(x), "momentum inválido");
  }
  return scores;
}
Vec selected(const Vec& scores, const std::vector<bool>& eligible, const Vec& current,
             const Config& c, bool absolute) {
  require(c.entry > 0 && c.entry <= c.keep && c.keep <= 1 && scores.size() == eligible.size() &&
              current.size() == scores.size(),
          "bandas inválidas");
  std::vector<size_t> idx;
  Vec w(scores.size());
  for (size_t i = 0; i < w.size(); ++i)
    if (eligible[i]) {
      require(std::isfinite(scores[i]), "score inválido");
      idx.push_back(i);
    }
  std::stable_sort(idx.begin(), idx.end(), [&](auto a, auto b) { return scores[a] > scores[b]; });
  for (size_t j = 0; j < idx.size(); ++j) {
    size_t i = idx[j];
    if ((!absolute || scores[i] > 0) &&
        num(j) < num(idx.size()) * (current[i] > 0 ? c.keep : c.entry))
      w[i] = 1;
  }
  double count = sum(w);
  if (count > 0)
    for (double& a : w) a *= std::min(c.cap, c.exposure / count);
  return w;
}
Decision strategy(const std::string& name, const Panel& p, const Rows& r, size_t t,
                  const Vec& current, const Config& c) {
  size_t n = current.size();
  require(t < p.size() && p[t].size() == n && t >= c.lookback + c.skip, "janela inválida");
  std::vector<bool> ok(n);
  Limits l;
  l.cap.resize(n);
  for (size_t i = 0; i < n; ++i) {
    const auto& b = p[t][i];
    ok[i] = b.liquid() && b.member;
    for (size_t j = t - c.lookback - c.skip; j <= t; ++j)
      if (p[j][i].state == "absent") ok[i] = false;
    l.cap[i] = ok[i] ? c.cap : 0;
    l.sector.push_back(b.sector);
  }
  if (name == "equal-weight" || name == "buy-hold") {
    Config all = c;
    all.entry = all.keep = 1;
    return {selected(Vec(n), ok, current, all), {}};
  }
  if (name == "momentum" || name == "absolute" || name == "losers") {
    auto score = momentum(r, t, c.lookback, c.skip);
    if (name == "losers")
      for (auto& a : score) a = -a;
    return {selected(score, ok, current, c, name == "absolute"), {}};
  }
  require(name == "minimum-variance" || name == "mean-variance" || name == "shrinkage" ||
              name == "downside" || name == "multi",
          "estratégia desconhecida");
  Rows window(r.begin() + static_cast<ptrdiff_t>(t - c.lookback),
              r.begin() + static_cast<ptrdiff_t>(t));
  auto cov = covariance(window);
  bool multi = name == "multi";
  Objective o;
  o.lambda = c.lambda;
  l.exposure = c.exposure;
  if (name != "mean-variance" && !multi) cov.mu.assign(n, 0);
  if (c.sector_cap < 1)
    for (const auto& b : p[t]) l.sectors[b.sector] = c.sector_cap;
  if (multi) {
    o.horizon = c.planning;
    o.iterations = 20000;
    o.invested = false;
    l.turnover = c.turnover;
    o.trading =
        static_cast<double>(std::accumulate(c.fees.ppm.begin(), c.fees.ppm.begin() + 5, 0u)) / 1e6;
    o.holding = c.fees.maintenance / 1e6;
    for (auto& b : p[t])
      l.liquidity.push_back(std::min(1., static_cast<double>(b.volume) *
                                             static_cast<double>(b.close) * c.fees.participation /
                                             1e6 / static_cast<double>(c.capital)));
  }
  auto sol = optimize(cov.mu, name == "shrinkage" ? cov.shrunk : cov.sample, current, l, o,
                      name == "downside" ? window : Rows{});
  if (sol.status != "converged") {
    require(!c.fail_fast, "otimização: " + sol.status);
    return {Vec(n), sol};
  }
  return {sol.plan.front(), sol};
}
}  // namespace rv::quant
