#include "quant/models.hpp"

#include <chrono>
#include <iomanip>
#include <random>
#include <sstream>
namespace rv::quant {
Regression ols(const Rows& x, const Vec& y) {
  require(x.size() == y.size() && !y.empty(), "dimensões OLS");
  (void)mean(y);
  const size_t n = y.size(), k = x.front().size() + 1;
  require(n > k, "graus de liberdade insuficientes");
  Rows q(k, Vec(n, 1)), r(k, Vec(k));
  Vec z(k), beta(k), res = y, se(k);
  for (size_t i = 0; i < n; ++i) {
    require(x[i].size() + 1 == k, "regressores desalinhados");
    for (size_t j = 1; j < k; ++j) q[j][i] = x[i][j - 1];
  }
  double pivot = 1;
  for (size_t j = 0; j < k; ++j) {
    double base = std::sqrt(dot(q[j], q[j]));
    for (int pass = 0; pass < 2; ++pass)
      for (size_t h = 0; h < j; ++h) {
        double a = dot(q[j], q[h]);
        r[h][j] += a;
        for (size_t i = 0; i < n; ++i) q[j][i] -= a * q[h][i];
      }
    r[j][j] = std::sqrt(dot(q[j], q[j]));
    require(r[j][j] > base * 1e-10, "multicolinearidade ou coluna constante");
    pivot = std::min(pivot, r[j][j] / base);
    for (auto& a : q[j]) a /= r[j][j];
    z[j] = dot(q[j], y);
  }
  auto solve = [&](Vec v) {
    for (size_t j = k; j-- > 0;) {
      for (size_t h = j + 1; h < k; ++h) v[j] -= r[j][h] * v[h];
      v[j] /= r[j][j];
    }
    return v;
  };
  beta = solve(z);
  for (size_t i = 0; i < n; ++i) {
    res[i] -= beta[0];
    for (size_t j = 1; j < k; ++j) res[i] -= beta[j] * x[i][j - 1];
  }
  double sigma = dot(res, res) / num(n - k);
  for (size_t j = 0; j < k; ++j) {
    Vec u(k);
    u[j] = 1;
    auto col = solve(u);
    for (size_t h = 0; h < k; ++h) se[h] += col[h] * col[h];
  }
  for (auto& a : se) a = std::sqrt(a * sigma);
  return {beta, res, se, pivot};
}
Vec quantile_line(const Vec& x, const Vec& y, double q) {
  require(x.size() == y.size() && x.size() > 1 && q > 0 && q < 1 && variance(x) > 0,
          "regressão quantílica inválida");
  (void)mean(y);
  auto loss = [&](double b) {
    Vec e = y;
    for (size_t i = 0; i < x.size(); ++i) e[i] -= b * x[i];
    size_t h = static_cast<size_t>(std::ceil(q * num(x.size()))) - 1;
    std::nth_element(e.begin(), e.begin() + static_cast<ptrdiff_t>(h), e.end());
    double a = e[h], s = 0;
    for (double u : e) s += (u - a) * (q - (u < a ? 1 : 0));
    return std::pair{s, a};
  };
  double radius = 1;
  while (loss(-radius).first < loss(-radius / 2).first ||
         loss(radius).first < loss(radius / 2).first) {
    radius *= 2;
    require(radius < 1e15, "inclinação fora do domínio");
  }
  double l = -radius, h = radius;
  for (int k = 0; k < 100; ++k) {
    double a = (2 * l + h) / 3, b = (l + 2 * h) / 3;
    if (loss(a).first < loss(b).first)
      h = b;
    else
      l = a;
  }
  double b = (l + h) / 2;
  return {loss(b).second, b};
}
std::vector<Inference> fama_macbeth(const std::vector<Rows>& x, const Rows& y, size_t lags) {
  require(x.size() == y.size() && x.size() > 1 && !x[0].empty(), "painel Fama-MacBeth inválido");
  Rows columns(x[0][0].size() + 1);
  for (size_t t = 0; t < x.size(); ++t) {
    auto b = ols(x[t], y[t]).coefficients;
    require(b.size() == columns.size(), "fatores inconsistentes");
    for (size_t j = 0; j < b.size(); ++j) columns[j].push_back(b[j]);
  }
  std::vector<Inference> out;
  for (auto& col : columns) out.push_back(hac(col, lags));
  return out;
}
Metric cgo(const Vec& p, const Vec& v) {
  require(p.size() == v.size() && p.size() >= 37 && p.back() > 0 && std::isfinite(p.back()) &&
              v.back() >= 0 && v.back() <= 1,
          "CGO exige 37 meses");
  double survival = 1, price = 0, weight = 0;
  for (size_t n = 1; n <= 36; ++n) {
    size_t i = p.size() - 1 - n;
    require(v[i] >= 0 && v[i] <= 1 && p[i] > 0 && std::isfinite(p[i]),
            "preço ou giro mensal inválido");
    double w = v[i] * survival;
    weight += w;
    price += w * p[i];
    survival *= 1 - v[i];
  }
  if (weight == 0) return {};
  return ratio(p.back() - price / weight, p.back());
}
Vec five_factors(const std::vector<Fundamental>& data, int decision, const Vec& next, double rf) {
  require(data.size() == next.size() && data.size() >= 6, "dados fundamentais insuficientes");
  require(std::isfinite(rf) && std::all_of(next.begin(), next.end(),
                                           [](double x) { return std::isfinite(x) && x >= -1; }),
          "retorno de fator inválido");
  Vec size, book, quality, investment;
  for (auto& d : data) {
    require(
        d.event <= d.available && d.available <= decision && d.size > 0 && std::isfinite(d.size),
        "fundamento indisponível");
    size.push_back(d.size);
    book.push_back(d.book_market);
    quality.push_back(d.profit);
    investment.push_back(d.investment);
  }
  double mid = quantile(size, .5);
  Vec out{dot(size, next) / sum(size) - rf, 0};
  for (const auto& sort : {book, quality, investment}) {
    double lo = quantile(sort, .3), hi = quantile(sort, .7);
    Vec ret(6), cap(6);
    for (size_t i = 0; i < size.size(); ++i) {
      size_t k = (size[i] <= mid ? 0u : 3u) + (sort[i] <= lo ? 0u : (sort[i] >= hi ? 2u : 1u));
      ret[k] += size[i] * next[i];
      cap[k] += size[i];
    }
    for (size_t j = 0; j < 6; ++j) {
      require(cap[j] > 0, "célula de fator vazia");
      ret[j] /= cap[j];
      out[1] += (j < 3 ? 1 : -1) * ret[j] / 9;
    }
    out.push_back((ret[2] + ret[5] - ret[0] - ret[3]) / 2);
  }
  out[4] *= -1;
  return out;
}
namespace {
void normalize(Vec& x, const Model& m) {
  require(x.size() == m.scale.size() && x.size() == m.centers.size(), "dimensão das features");
  for (size_t j = 0; j < x.size(); ++j) {
    require(m.scale[j] > 0 && std::isfinite(m.scale[j]), "escala inválida");
    x[j] = (x[j] - m.centers[j]) / m.scale[j];
    require(std::isfinite(x[j]), "feature não finita");
  }
}
Vec hidden(const Vec& x, const Rows& h) {
  Vec v;
  for (const auto& a : h) v.push_back(std::tanh(dot(x, a)));
  return v;
}
}  // namespace
double Model::predict(Vec x) const {
  normalize(x, *this);
  double y = intercept;
  if (!this->hidden.empty()) x = rv::quant::hidden(x, this->hidden);
  if (!weights.empty()) y += dot(weights, x);
  for (auto& node : trees) y += x.at(node.column) <= node.cut ? node.left : node.right;
  require(std::isfinite(y), "previsão não finita");
  return y;
}
void Model::save(std::ostream& file) const {
  file << std::setprecision(17) << "RVQ1 " << kind << " " << intercept << " " << scale.size() << " "
       << weights.size() << " " << trees.size() << " " << hidden.size() << '\n';
  auto write = [&](const Vec& v) {
    for (double a : v) file << a << " ";
    file << '\n';
  };
  write(centers);
  write(scale);
  write(weights);
  write(importance);
  for (auto& node : trees)
    file << node.column << " " << node.cut << " " << node.left << " " << node.right << '\n';
  for (auto& row : hidden) write(row);
  require(file.good(), "erro ao gravar modelo");
}
Model Model::load(std::istream& file) {
  Model m;
  std::string version;
  size_t k = 0, w = 0, t = 0, h = 0;
  file >> version >> m.kind >> m.intercept >> k >> w >> t >> h;
  require(file && version == "RVQ1" && k > 0 && k <= 1000 && t <= 1000 && h <= 128 &&
              w == (t ? 0 : (h ? h : k)) && std::isfinite(m.intercept),
          "modelo inválido");
  const bool linear = m.kind == "linear" || m.kind == "ridge" || m.kind == "elastic";
  require((linear && !h && !t) || (m.kind == "neural" && h && !t) ||
              (m.kind == "tree" && !h && t == 1) || (m.kind == "boost" && !h && t),
          "tipo de modelo incompatível com parâmetros");
  auto read = [&](size_t count) {
    Vec v(count);
    for (auto& a : v) {
      file >> a;
      require(file && std::isfinite(a), "parâmetro inválido");
    }
    return v;
  };
  m.centers = read(k);
  m.scale = read(k);
  m.weights = read(w);
  m.importance = read(k);
  for (double a : m.scale) require(a > 0, "escala inválida");
  m.trees.resize(t);
  for (auto& a : m.trees) {
    file >> a.column >> a.cut >> a.left >> a.right;
    require(file && a.column < k && std::isfinite(a.cut + a.left + a.right), "árvore inválida");
  }
  for (size_t i = 0; i < h; ++i) m.hidden.push_back(read(k));
  return m;
}
Model fit(const std::string& kind, Rows x, const Vec& y, double penalty, uint64_t seed) {
  require(x.size() == y.size() && x.size() > 1 && penalty >= 0, "treino inválido");
  size_t n = y.size(), k = x.front().size();
  require(k > 0, "features vazias");
  Model m;
  m.kind = kind;
  m.importance.resize(k);
  m.intercept = mean(y);
  for (size_t j = 0; j < k; ++j) {
    Vec col;
    for (auto& row : x) {
      require(row.size() == k, "features incompatíveis");
      col.push_back(row[j]);
    }
    double sd = std::sqrt(variance(col));
    m.centers.push_back(mean(col));
    m.scale.push_back(sd > 1e-12 ? sd : 1.);
  }
  for (auto& row : x) normalize(row, m);
  Vec residual = y;
  for (auto& a : residual) a -= m.intercept;
  if (kind == "tree" || kind == "boost") {
    for (size_t step = 0; step < (kind == "tree" ? 1u : 24u); ++step) {
      double best = -1;
      Stump node{};
      for (size_t j = 0; j < k; ++j) {
        for (double cut : {-1., -.5, 0., .5, 1.}) {
          double l = 0, r = 0;
          size_t count = 0;
          for (size_t i = 0; i < n; ++i) {
            if (x[i][j] <= cut) {
              l += residual[i];
              ++count;
            } else
              r += residual[i];
          }
          if (!count || count == n) continue;
          double gain = l * l / num(count) + r * r / num(n - count);
          if (gain > best) {
            best = gain;
            double rate = kind == "tree" ? 1 : .15;
            node = {j, cut, rate * l / num(count), rate * r / num(n - count)};
          }
        }
      }
      m.trees.push_back(node);
      m.importance[node.column] += std::max(0., best);
      for (size_t i = 0; i < n; ++i)
        residual[i] -= x[i][node.column] <= node.cut ? node.left : node.right;
    }
    return m;
  }
  if (kind == "linear") {
    auto b = ols(x, y).coefficients;
    m.intercept = b[0];
    m.weights.assign(b.begin() + 1, b.end());
  } else {
    require(kind == "ridge" || kind == "elastic" || kind == "neural", "modelo desconhecido");
    if (kind == "neural") {
      std::mt19937_64 rng(seed);
      std::normal_distribution<double> normal(0, .4);
      m.hidden.assign(12, Vec(k));
      for (auto& row : m.hidden)
        for (auto& a : row) a = normal(rng);
      for (auto& row : x) row = hidden(row, m.hidden);
      k = m.hidden.size();
      for (size_t i = 0; i < n; ++i) {
        x[i].push_back(1);
      }
      ++k;
    }
    m.weights.resize(k);
    double alpha = kind == "elastic" ? .5 : 0;
    for (int iter = 0; iter < 3000; ++iter) {
      double change = 0;
      for (size_t j = 0; j < k; ++j) {
        double z = 0, v = 0;
        for (size_t i = 0; i < n; ++i) {
          double a = x[i][j];
          z += a * (residual[i] + a * m.weights[j]);
          v += a * a;
        }
        double reg = (kind == "neural" && j + 1 == k) ? 0 : penalty * num(n);
        double w = v > 0 ? std::copysign(std::max(0., std::abs(z) - reg * alpha), z) /
                               (v + reg * (1 - alpha))
                         : 0;
        double delta = w - m.weights[j];
        for (size_t i = 0; i < n; ++i) residual[i] -= delta * x[i][j];
        change = std::max(change, std::abs(delta));
        m.weights[j] = w;
      }
      if (change < 1e-9) break;
      require(iter < 2999, "modelo não convergiu");
    }
    if (kind == "neural") {
      m.intercept += m.weights.back();
      m.weights.pop_back();
    }
  }
  for (size_t j = 0; j < m.importance.size(); ++j) {
    if (m.hidden.empty())
      m.importance[j] = std::abs(m.weights[j]);
    else
      for (size_t h = 0; h < m.hidden.size(); ++h)
        m.importance[j] += std::abs(m.weights[h] * m.hidden[h][j]);
  }
  return m;
}
Vec features(const Panel& p, const Rows& r, size_t t, size_t i) {
  require(t >= 21 && t < p.size() && t <= r.size() && i < p[t].size(), "janela de features");
  Vec series;
  for (size_t j = t - 21; j < t; ++j) series.push_back(r[j][i]);
  auto compound = [&](size_t length) {
    double v = 1;
    for (size_t j = 21 - length; j < 21; ++j) v *= 1 + series[j];
    return v - 1;
  };
  return {series.back(),
          compound(5),
          compound(21),
          std::sqrt(variance(series)),
          std::log1p(static_cast<double>(p[t][i].volume)),
          drawdown(series).loss};
}
Forecast walk_forward(const Panel& p, const Rows& r, const std::string& kind, size_t start,
                      size_t step, uint64_t seed) {
  require(start >= 50 && start + 1 < p.size() && step > 0, "histórico walk-forward insuficiente");
  using Clock = std::chrono::steady_clock;
  Forecast f;
  f.scores.assign(p.size(), Vec(p.front().size()));
  auto collect = [&](size_t first, size_t until, Rows& x, Vec& y) {
    for (size_t t = first; t < until; ++t)
      for (size_t i = 0; i < p[t].size(); ++i)
        if (p[t][i].liquid() && p[t][i].member && p[t + 1][i].liquid()) {
          x.push_back(features(p, r, t, i));
          y.push_back(r[t + 1][i]);
        }
  };
  for (size_t first = start; first < p.size(); first += step) {
    size_t split = first - (first - 21) / 4, last = std::min(first + step, p.size());
    Rows train, val;
    Vec y, v;
    collect(21, split - 1, train, y);
    collect(split, first - 1, val, v);
    require(!v.empty(), "validação vazia");
    const auto begin = Clock::now();
    double best = 0, chosen = 0;
    Model model;
    bool found = false;
    for (double reg : {.001, .01}) {
      Model candidate = fit(kind, train, y, reg, seed);
      double error = 0;
      for (size_t i = 0; i < v.size(); ++i) {
        double d = v[i] - candidate.predict(val[i]);
        error += d * d;
      }
      if (!found || error < best) {
        best = error;
        model = std::move(candidate);
        chosen = reg;
        found = true;
      }
      if (kind == "linear" || kind == "tree" || kind == "boost") break;
    }
    auto trained = Clock::now();
    Vec pred, truth;
    for (size_t t = first; t < last; ++t)
      for (size_t i = 0; i < p[t].size(); ++i) {
        double a = model.predict(features(p, r, t, i));
        f.scores[t][i] = a;
        if (t + 2 < p.size() && p[t][i].liquid() && p[t][i].member && p[t + 1][i].liquid()) {
          pred.push_back(a);
          truth.push_back(r[t + 1][i]);
        }
      }
    auto end = Clock::now();
    Metrics scores;
    if (pred.size() > 1) {
      double abs = 0, sq = 0;
      for (size_t i = 0; i < pred.size(); ++i) {
        double d = pred[i] - truth[i];
        abs += std::abs(d);
        sq += d * d;
      }
      scores = {{"mae", abs / num(pred.size())},
                {"rmse", std::sqrt(sq / num(pred.size()))},
                {"r2_zero", ratio(dot(truth, truth) - sq, dot(truth, truth))},
                {"ic", correlation(pred, truth)},
                {"rank_ic", correlation(ranks(pred), ranks(truth))}};
    }
    f.folds.push_back({first, last, chosen,
                       std::chrono::duration<double, std::micro>(trained - begin).count(),
                       std::chrono::duration<double, std::micro>(end - trained).count(), scores,
                       std::move(model)});
  }
  return f;
}
}  // namespace rv::quant
