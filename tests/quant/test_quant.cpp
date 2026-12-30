#include <limits>
#include <sstream>

#include <gtest/gtest.h>

#include "quant/stats.hpp"
using namespace rv::quant;
TEST(Quant, Moments) {
  auto c = covariance({{1, -1, 1, 0}, {-1, 1, -1, 0}, {0, 0, 0, 0}});
  EXPECT_NEAR(c.sample[0], 1, 1e-14);
  EXPECT_NEAR(*c.correlation[1], -1, 1e-14);
  EXPECT_NEAR(*c.correlation[2], 1, 1e-14);
  EXPECT_NEAR(risk2({.5, .5, 0, 0}, c.sample), 0, 1e-14);
  EXPECT_FALSE(correlation({1, 1}, {1, 2}));
  EXPECT_EQ(c.condition_sample, 0);
  EXPECT_DOUBLE_EQ(covariance({{-1, -1}, {1, -1}, {-1, 1}, {1, 1}}).sample[1], 0);
  EXPECT_THROW(covariance({{1}, {std::nan("")}}), std::invalid_argument);
}
TEST(Quant, Risk) {
  EXPECT_DOUBLE_EQ(lpm({-.2, .2}, 0, 1), .1);
  auto t = tail({-.4, -.2, .1, .3}, .625);
  EXPECT_NEAR(t.es, 1. / 3, 1e-12);
  EXPECT_DOUBLE_EQ(t.var, .2);
  auto m = metrics({-.5, 1}, {-.5, 1}, 0, 2);
  EXPECT_EQ(m["recovery"], 1);
  EXPECT_EQ(m["max_drawdown"], .5);
  EXPECT_NEAR(*m["beta"], 1, 1e-12);
  EXPECT_FALSE(metrics({0, 0})["sharpe"]);
  EXPECT_THROW(metrics({-2, 0}), std::invalid_argument);
}
#include "quant/simulation.hpp"
TEST(Quant, CashAndActions) {
  auto p = synthetic(8, 1, 42);
  for (auto& day : p) day[0].close = 10000;
  Config c;
  c.lookback = 1;
  c.capital = 1000000;
  auto one = [](size_t, const Vec&) { return Vec{1}; };
  p[3][0].split = 2;
  for (size_t i = 3; i < 8; ++i) p[i][0].close = 5000;
  p[4][0].distribution = 100;
  auto r = simulate(p, c, one);
  EXPECT_EQ(r.ledger.front().positions[0], 0);
  EXPECT_EQ(r.ledger[1].positions[0], 100);
  EXPECT_EQ(r.ledger[2].equity, c.capital);
  EXPECT_EQ(r.ledger[3].equity, c.capital + 20000);
  p.back()[0].state = "exit";
  p.back()[0].close = 0;
  EXPECT_EQ(simulate(p, c, one).ledger.back().equity, 20000);
  p[2][0].volume = 0;
  EXPECT_EQ(simulate(p, c, one).ledger[1].positions[0], 0);
  p[2][0].available++;
  EXPECT_THROW(validate(p), std::invalid_argument);
}
TEST(Quant, Validation) {
  auto p = synthetic(8, 2, 5);
  p[1] = p[0];
  EXPECT_THROW(validate(p), std::invalid_argument);
  p = synthetic(8, 2, 5);
  p[2].pop_back();
  EXPECT_THROW(validate(p), std::invalid_argument);
  p = synthetic(8, 2, 5);
  p[3][0].close = INT64_MAX;
  EXPECT_THROW(validate(p), std::invalid_argument);
}
#include "quant/portfolio.hpp"
TEST(Quant, Frontier) {
  Limits l;
  l.cap = {1, 1};
  Vec zero{0, 0};
  auto opt = optimize(zero, {1, 0, 0, 4}, zero, l, {});
  ASSERT_EQ(opt.status, "converged");
  EXPECT_NEAR(opt.plan[0][0], .8, 1e-7);
  l.cap = {.4, .4};
  EXPECT_EQ(optimize(zero, {1, 1, 1, 1}, zero, l, {}).status, "infeasible");
  l.cap = {.6, .6};
  Objective o;
  o.iterations = 0;
  EXPECT_EQ(optimize(zero, {1, 1, 1, 1}, zero, l, o).status, "iteration_limit");
  l.sector = {"a", "b"};
  l.sectors = {{"a", .5}};
  l.liquidity = {.5, .5};
  o.iterations = 100;
  o.horizon = 3;
  auto m = optimize(zero, {1, 0, 0, 1}, zero, l, o);
  EXPECT_EQ(m.status, "converged");
  EXPECT_LE(m.violation, 1e-8);
}
TEST(Quant, Causal) {
  auto p = synthetic(150, 6, 37);
  Config c;
  c.lookback = 21;
  c.hold = 7;
  c.skip = 1;
  auto run = [&]() {
    auto r = returns(p);
    return simulate(
        p, c, [&](size_t t, const Vec& w) { return strategy("momentum", p, r, t, w, c).weights; });
  };
  auto a = run();
  for (size_t t = 90; t < p.size(); ++t)
    for (auto& b : p[t]) {
      b.close = 4000000;
      b.volume = 1;
      b.member = false;
    }
  auto changed = run();
  for (size_t i = 0; i < a.ledger.size() && a.ledger[i].date <= 90; ++i) {
    EXPECT_EQ(a.ledger[i].target, changed.ledger[i].target);
    EXPECT_EQ(a.ledger[i].equity, changed.ledger[i].equity);
  }
  EXPECT_NEAR(momentum({{.1}, {.2}, {-.9}}, 3, 2, 1)[0], .32, 1e-12);
}
TEST(Quant, CostMonotone) {
  auto p = synthetic(12, 1, 5);
  for (auto& d : p) d[0].close = 10000;
  Config c;
  c.lookback = 2;
  auto signal = [](size_t, const Vec&) { return Vec{.25}; };
  auto a = simulate(p, c, signal);
  c.fees.ppm[0] = 1000;
  auto b = simulate(p, c, signal);
  EXPECT_EQ(a.ledger.back().positions, b.ledger.back().positions);
  EXPECT_GT(a.ledger.back().equity, b.ledger.back().equity);
}
#include "quant/research.hpp"
TEST(Quant, Selection) {
  Rows x{{1, 1, -1, -1}, {-1, -1, 1, 1}};
  auto p = cscv(x, 2, 10, 42);
  EXPECT_EQ(p.splits.size(), 2u);
  EXPECT_DOUBLE_EQ(p.probability, 1);
  EXPECT_NEAR(p.splits.front().logit, -std::log(2.), 1e-12);
  EXPECT_TRUE(cscv(x, 2, 1, 42).approximate);
  auto a = adjust({.01, .04, .03});
  EXPECT_DOUBLE_EQ(a.holm[1], .06);
  EXPECT_NEAR(a.bh[2], .04, 1e-12);
  EXPECT_NEAR(a.bonferroni[1], .12, 1e-12);
  EXPECT_FALSE(hac({1, 1}, 0).p);
  EXPECT_NEAR(*hac({-1, 1}, 0).p, 1, 1e-12);
}
TEST(Quant, Paths) {
  Scenario s;
  s.paths = 100;
  s.horizon = 10;
  for (auto method : {"normal", "student", "skew", "bootstrap", "block"}) {
    s.method = method;
    EXPECT_EQ(monte_carlo({-.01, .02}, s), monte_carlo({-.01, .02}, s));
  }
  s.crash = 1;
  EXPECT_EQ(monte_carlo({0, 0}, s)["loss_probability"], 1);
}
#include "quant/models.hpp"
TEST(Quant, Factors) {
  Rows x;
  Vec y;
  for (size_t j = 0; j < 40; ++j) {
    Vec z;
    for (size_t i = 0; i < 5; ++i) z.push_back(std::sin(num(j) * num(i + 1)));
    y.push_back(1 + dot(z, {1, 2, 3, 4, 5}));
    x.push_back(z);
  }
  auto reg = ols(x, y);
  EXPECT_NEAR(reg.coefficients.back(), 5, 1e-10);
  EXPECT_THROW(ols({{1}, {1}, {1}}, {1, 2, 3}), std::invalid_argument);
  EXPECT_NEAR(fama_macbeth({x, x}, {y, y}, 0)[1].estimate, 1, 1e-10);
  for (double q : {.05, .1, .25, .5, .75, .9, .95})
    EXPECT_NEAR(quantile_line({1, 2, 3}, {4, 7, 10}, q)[1], 3, 1e-9);
  Vec prices(37, 100), volumes(37, .25);
  prices.back() = 125;
  EXPECT_NEAR(*cgo(prices, volumes), .2, 1e-12);
  EXPECT_FALSE(cgo(prices, Vec(37)));
  std::vector<Fundamental> data;
  for (size_t i = 0; i < 6; ++i)
    data.push_back({1, 2, num(i + 1), num(i % 3), num(i % 3), num(i % 3)});
  EXPECT_THROW(five_factors(data, 1, Vec(6), 0), std::invalid_argument);
  EXPECT_NEAR(five_factors(data, 2, {0, .1, .2, 0, .1, .2}, 0)[2], .2, 1e-12);
}
TEST(Quant, Models) {
  auto p = synthetic(100, 4, 42);
  auto r = returns(p);
  for (auto method : {"linear", "ridge", "elastic", "tree", "boost", "neural"}) {
    auto f = walk_forward(p, r, method, 63, 21, 42);
    auto& m = f.folds[0].model;
    std::stringstream ss;
    m.save(ss);
    auto z = Model::load(ss);
    EXPECT_DOUBLE_EQ(z.predict(features(p, r, 63, 0)), f.scores[63][0]);
  }
  auto f = walk_forward(p, r, "ridge", 63, 21, 42);
  for (size_t i = 70; i < p.size(); ++i)
    for (auto& b : p[i]) b.close *= 2;
  auto g = walk_forward(p, returns(p), "ridge", 63, 21, 42);
  for (size_t i = 63; i < 70; ++i) EXPECT_EQ(f.scores[i], g.scores[i]);
}
#include "quant/experts.hpp"
TEST(Quant, Experts) {
  auto p = synthetic(90, 6, 7);
  Config c;
  c.lookback = 21;
  c.cap = .4;
  auto r = returns(p);
  for (auto mode : {"risk", "regime", "uniform", "lagged"}) {
    auto mix = ensemble(p, r, 70, Vec(6), c, mode);
    EXPECT_NEAR(sum(mix.blend), 1, 1e-10);
    EXPECT_LE(sum(mix.weights), 1 + 1e-10);
    for (double w : mix.weights) EXPECT_LE(w, .4000001);
    EXPECT_EQ(mix.experts.size(), 5u);
  }
  std::stringstream log;
  EXPECT_FALSE(annotate("doc", 1, log));
  EXPECT_THROW(
      annotate("doc", 1, log,
               [](const auto&) { return Annotation{"annotation-v1", "doc", "x", "buy", 1, 1}; }),
      std::invalid_argument);
}

TEST(Quant, TailLevelsAndLimits) {
  for (double level : {.9, .95, .99}) {
    Vec r(100, 0.);
    r.front() = -1;
    auto risk = tail(r, level);
    EXPECT_DOUBLE_EQ(risk.var, 0.);
    EXPECT_NEAR(risk.es, 1 / (100 * (1 - level)), 1e-12);
  }
  EXPECT_THROW(metrics({1e200, 1e200}), std::invalid_argument);
  EXPECT_FALSE(metrics({0., 0.}).at("sharpe"));
  EXPECT_EQ(metrics({-.25, -.25}).at("duration"), 2);
  EXPECT_EQ(metrics({.1, .1}).at("hit_rate"), 1);
  EXPECT_FALSE(metrics({.1, .1}).at("profit_factor"));
  EXPECT_THROW(tail({.1}, 1.), std::invalid_argument);
}
TEST(Quant, AllocationProperties) {
  for (size_t n = 2; n <= 15; ++n) {
    Vec cov(n * n);
    for (size_t i = 0; i < n; ++i) cov[i * n + i] = 1 + num(i) / num(n);
    Limits limits;
    limits.cap.assign(n, 1.25 / num(n));
    auto s = optimize(Vec(n), cov, Vec(n), limits, {});
    ASSERT_EQ(s.status, "converged");
    EXPECT_NEAR(sum(s.plan[0]), 1, 1e-10);
    for (double w : s.plan[0]) {
      EXPECT_GE(w, 0);
      EXPECT_LE(w, limits.cap.front() + 1e-12);
    }
  }
}
TEST(Quant, FeesAndTax) {
  Tax tax{100000};
  EXPECT_EQ(tax.on_gain(rv::Money::from_raw(-1500)).raw(), 0);
  EXPECT_EQ(tax.on_gain(rv::Money::from_raw(1555)).raw(), 156);
  Config c;
  c.lookback = 2;
  c.capital = 1000000;
  c.hold = 1;
  c.fees.ppm[0] = 500;
  auto p = synthetic(7, 1, 10);
  for (auto& day : p) {
    day[0].close = 10000;
    day[0].volume = 100000;
    day[0].lot = 1;
  }
  auto s = simulate(p, c, [](size_t t, const Vec&) { return Vec{t == 2 ? 1. : 0.}; });
  EXPECT_EQ(s.ledger[1].positions[0], 99);
  EXPECT_EQ(s.ledger.back().equity, c.capital - 990);
  EXPECT_NEAR(*s.report({}, 0, .95).at("gross"), 0, 1e-14);
  c.fees.participation = 0;
  EXPECT_EQ(simulate(p, c, [](size_t, const Vec&) { return Vec{1}; }).ledger.back().equity,
            c.capital);
}

TEST(Quant, MalformedModel) {
  for (auto text : {"RVQ1 alien 0 1 1 0 0\n0 1 1 1\n", "RVQ1 tree 0 1 1 0 0\n0 1 1 1\n",
                    "RVQ1 linear 0 1 0 1 0\n0 1 0 0 1 1 1\n", "RVQ1 neural 0 1 1 0 0\n0 1 0 1\n"}) {
    std::istringstream in(text);
    EXPECT_THROW(Model::load(in), std::invalid_argument);
  }
}
TEST(Quant, NonfiniteFeatures) {
  Model model;
  model.centers = {0};
  model.scale = {1};
  model.trees.push_back({0, 1, 2, 3});
  EXPECT_THROW(model.predict({std::nan("")}), std::invalid_argument);
  model.scale[0] = 0;
  EXPECT_THROW(model.predict({1}), std::invalid_argument);
}
TEST(Quant, InvalidHistory) {
  Scenario s;
  s.paths = 2;
  s.horizon = 2;
  EXPECT_THROW(monte_carlo({-.1, -1.1}, s), std::invalid_argument);
  s.vol = std::numeric_limits<double>::infinity();
  EXPECT_THROW(monte_carlo({.1, .1}, s), std::invalid_argument);
  Vec v(37, .1);
  v.back() = -1;
  EXPECT_THROW(cgo(Vec(37, 10), v), std::invalid_argument);
}
TEST(Quant, InvalidFactors) {
  std::vector<Fundamental> data;
  for (size_t i = 0; i < 6; ++i)
    data.push_back({1, 2, num(i + 1), num(i % 3), num(i % 3), num(i % 3)});
  Vec next(6, 0);
  next[0] = std::nan("");
  EXPECT_THROW(five_factors(data, 2, next, 0), std::invalid_argument);
  EXPECT_THROW(five_factors(data, 2, Vec(6), std::nan("")), std::invalid_argument);
}
