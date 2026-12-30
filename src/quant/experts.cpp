#include "quant/experts.hpp"

#include <cctype>
#include <ostream>
namespace rv::quant {
namespace {
std::vector<Expert> panel(const Panel& p, const Rows& r, size_t t, const Vec& current,
                          const Config& c, const std::vector<Fundamental>& facts) {
  size_t n = current.size();
  std::vector<bool> ok(n);
  Vec trend = momentum(r, t, c.lookback, c.skip), reverse = trend, liquidity(n), safety(n),
      value(n), quality(n);
  Rows history(r.begin() + static_cast<ptrdiff_t>(t - c.lookback),
               r.begin() + static_cast<ptrdiff_t>(t));
  auto cov = covariance(history);
  bool known = facts.size() == n;
  for (size_t i = 0; i < n; ++i) {
    const auto& b = p[t][i];
    ok[i] = b.liquid() && b.member;
    reverse[i] *= -1;
    liquidity[i] = static_cast<double>(b.volume);
    safety[i] = -std::sqrt(cov.sample[i * n + i]);
    if (known) {
      known = facts[i].event <= facts[i].available && facts[i].available <= b.date;
      value[i] = facts[i].book_market;
      quality[i] = facts[i].profit;
    }
  }
  std::vector<Expert> out;
  auto add = [&](std::string name, const Vec& scores, std::string reason, Vec w = {}) {
    if (w.empty()) w = selected(scores, ok, current, c);
    out.push_back({name, scores, w, std::sqrt(risk2(w, cov.sample)), sum(w), c.hold, t, reason});
  };
  add("momentum", trend, "retorno acumulado");
  add("losers", reverse, "reversão do ranking");
  add("defensive", safety, "menor desvio padrão");
  add("liquidity", liquidity, "volume em ações");
  auto mv = strategy("minimum-variance", p, r, t, current, c);
  add("minimum-variance", mv.weights, mv.solver->status, mv.weights);
  if (known) {
    add("value", value, "book-to-market");
    add("quality", quality, "rentabilidade divulgada");
  }
  return out;
}
}  // namespace
Mixture ensemble(const Panel& p, const Rows& r, size_t t, const Vec& current, const Config& c,
                 const std::string& mode, const std::vector<Fundamental>& facts) {
  require(
      t < p.size() && t >= c.lookback + c.skip && c.lookback >= 2 && current.size() == p[t].size(),
      "histórico dos especialistas");
  Mixture result;
  result.experts = panel(p, r, t, current, c, facts);
  size_t n = result.experts.size();
  Vec market;
  for (size_t j = t - c.lookback; j < t; ++j) market.push_back(mean(r[j]));
  size_t dry = 0;
  for (auto& b : p[t])
    if (!b.liquid()) ++dry;
  double vol = std::sqrt(variance(market)), trend = mean(market) * num(market.size());
  result.regime = dry * 3 >= current.size() ? "liquidity"
                  : vol > .02               ? "high-vol"
                  : trend > .05             ? "up"
                  : trend < -.05            ? "down"
                  : vol < .003              ? "low-vol"
                                            : "sideways";
  result.blend.assign(n, 1);
  result.weights.assign(current.size(), 0);
  if (mode == "lagged") {
    if (t < c.lookback + c.skip + c.hold + 1) {
      result.blend.assign(n, 0);
      return result;
    }
    size_t prior = t - c.hold - 1;
    auto previous = panel(p, r, prior, Vec(current.size()), c, {});
    result.blend.assign(n, 0);
    for (size_t j = 0; j < previous.size(); ++j) {
      double performance = 0;
      for (size_t k = prior + 1; k < t; ++k) performance += dot(previous[j].weights, r[k]);
      result.blend[j] = std::exp(std::clamp(performance * 5, -1., 1.));
    }
  } else
    for (size_t j = 0; j < n; ++j) {
      auto& expert = result.experts[j];
      if (mode == "risk")
        result.blend[j] = 1 / std::max(.001, expert.volatility);
      else if (mode == "regime") {
        std::string preferred = result.regime == "up"          ? "momentum"
                                : result.regime == "sideways"  ? "losers"
                                : result.regime == "liquidity" ? "liquidity"
                                : result.regime == "low-vol"   ? "minimum-variance"
                                                               : "defensive";
        if (expert.name == preferred) result.blend[j] = 3;
      } else
        require(mode == "uniform", "mistura desconhecida");
    }
  for (size_t j = 0; j < n; ++j) {
    double change = 0;
    for (size_t i = 0; i < current.size(); ++i)
      change += std::abs(current[i] - result.experts[j].weights[i]);
    if (mode != "uniform") result.blend[j] /= 1 + change;
  }
  double total = sum(result.blend);
  for (size_t j = 0; j < n; ++j) {
    result.blend[j] /= total;
    for (size_t i = 0; i < current.size(); ++i)
      result.weights[i] += result.blend[j] * result.experts[j].weights[i];
  }
  return result;
}
std::optional<Annotation> annotate(const std::string& document, int now, std::ostream& audit,
                                   const LocalReader& reader) {
  if (!reader) return {};
  auto valid = [](const std::string& s) {
    return !s.empty() && s.size() <= 128 && std::all_of(s.begin(), s.end(), [](unsigned char c) {
      return std::isalnum(c) || c == '-' || c == '_' || c == '.';
    });
  };
  require(valid(document), "identificador inválido");
  auto a = reader(document);
  bool accepted = a.schema == "annotation-v1" && a.document == document && valid(a.model) &&
                  a.available > 0 && a.available <= now && a.confidence >= 0 && a.confidence <= 1 &&
                  (a.label == "positive" || a.label == "negative" || a.label == "neutral");
  audit << document << ',' << now << ',' << (accepted ? "accepted" : "rejected");
  if (accepted)
    audit << ',' << a.model << ',' << a.available << ',' << a.label << ',' << a.confidence;
  audit << '\n';
  require(audit.good() && accepted, "anotação recusada");
  return a;
}
}  // namespace rv::quant
