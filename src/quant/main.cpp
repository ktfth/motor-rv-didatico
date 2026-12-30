#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream>

#include <openssl/evp.h>
#include <sys/utsname.h>
#include <unistd.h>

#include "quant/experts.hpp"
namespace fs = std::filesystem;
using namespace rv::quant;
namespace {
using Clock = std::chrono::steady_clock;
using Strings = std::vector<std::string>;
Strings split(const std::string& s) {
  std::istringstream in(s);
  Strings out;
  for (std::string token; std::getline(in, token, ',');) out.push_back(token);
  require(!out.empty() && !s.ends_with(','), "lista inválida");
  return out;
}
template <class T>
T parse(const std::string& text) {
  T v{};
  auto [ptr, err] = std::from_chars(text.data(), text.data() + text.size(), v);
  require(err == std::errc{} && ptr == text.data() + text.size() && std::isfinite(v),
          "número inválido " + text);
  return v;
}
std::string sha(const std::string& text) {
  unsigned char bytes[EVP_MAX_MD_SIZE];
  unsigned int length = 0;
  require(EVP_Digest(text.data(), text.size(), bytes, &length, EVP_sha256(), nullptr) == 1,
          "digest");
  std::ostringstream out;
  for (unsigned int i = 0; i < length; ++i)
    out << std::hex << std::setw(2) << std::setfill('0') << static_cast<unsigned>(bytes[i]);
  return out.str();
}
std::string read(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  require(in.good(), "arquivo indisponível " + file.string());
  std::ostringstream out;
  out << in.rdbuf();
  require(!in.bad() && !out.str().empty(), "arquivo vazio ou ilegível");
  return out.str();
}
std::ofstream output(const fs::path& file) {
  std::ofstream out(file);
  out.exceptions(std::ios::badbit | std::ios::failbit);
  out << std::setprecision(17);
  return out;
}
std::string show(Metric m) {
  if (!m) return "NA";
  require(std::isfinite(*m), "resultado não finito");
  std::ostringstream s;
  s << std::setprecision(15) << *m;
  return s.str();
}
template <class T>
void vector_out(std::ostream& out, const std::vector<T>& v) {
  for (size_t i = 0; i < v.size(); ++i) out << (i ? "|" : "") << v[i];
}
struct Args {
  std::map<std::string, std::string> options{{"days", "505"},
                                             {"assets", "10"},
                                             {"seed", "42"},
                                             {"tax-ppm", "0"},
                                             {"planning", "3"},
                                             {"sector-cap", "1"},
                                             {"fallback", "cash"},
                                             {"lookback", "63"},
                                             {"hold", "21"},
                                             {"skip", "0"},
                                             {"capital", "100000"},
                                             {"fees", "0,0,0,0,0,0,0"},
                                             {"participation", "100000"},
                                             {"cap", "1"},
                                             {"exposure", "1"},
                                             {"turnover", "1"},
                                             {"entry", "0.1"},
                                             {"keep", "0.2"},
                                             {"lambda", "10"},
                                             {"rf", "0"},
                                             {"confidence", "0.95"},
                                             {"blocks", "8"},
                                             {"limit", "10000"},
                                             {"paths", "10000"},
                                             {"horizon", "252"},
                                             {"block", "10"},
                                             {"method", "block"},
                                             {"crash", "0"},
                                             {"vol", "1"},
                                             {"bear", "0"},
                                             {"extra-cost", "0"},
                                             {"strategies", ""},
                                             {"data", ""},
                                             {"benchmark", "equal-weight"},
                                             {"calendar", ""},
                                             {"factors", ""},
                                             {"monthly", ""},
                                             {"out", ""},
                                             {"source", "synthetic"}};
  std::string command;
  std::string get(const std::string& k) const { return options.at(k); }
  size_t count(const std::string& k) const { return parse<size_t>(get(k)); }
  double number(const std::string& k) const { return parse<double>(get(k)); }
  Args(int argc, char** argv) {
    require(argc >= 2 && argc % 2 == 0, "uso: motor-rv-quant comando [--opção valor]");
    command = argv[1];
    std::set<std::string> commands{"validate-data", "features", "analyze",     "backtest",
                                   "optimize",      "risk",     "monte-carlo", "stress-test",
                                   "walk-forward",  "compare",  "research",    "experts"};
    require(commands.contains(command), "comando desconhecido");
    std::set<std::string> seen;
    for (int i = 2; i < argc; i += 2) {
      std::string key = argv[i];
      require(key.starts_with("--") && options.contains(key.substr(2)) && seen.insert(key).second,
              "opção inválida ou duplicada " + key);
      std::string value = argv[i + 1];
      require(!value.empty() && value.find_first_of("\n\r\t") == std::string::npos,
              "argumento inválido");
      options[key.substr(2)] = value;
    }
    if (get("strategies").empty()) {
      std::string names =
          "equal-weight,buy-hold,minimum-variance,mean-variance,shrinkage,momentum,losers,absolute,"
          "downside,multi";
      if (command == "backtest" || command == "risk" || command == "monte-carlo" ||
          command == "stress-test")
        names = "momentum";
      if (command == "walk-forward")
        names = "equal-weight,buy-hold,linear,ridge,elastic,tree,boost,neural";
      if (command == "experts")
        names =
            "equal-weight,momentum,losers,defensive,liquidity,minimum-variance,uniform,risk,lagged,"
            "regime";
      options["strategies"] = names;
    }
    if (get("data").empty())
      require(get("source") == "synthetic" && get("calendar").empty(),
              "sem arquivo use synthetic e calendário ordinal");
    else
      require(seen.contains("--source") && get("source") != "synthetic",
              "informe origem local com --source");
  }
  Config config() const {
    Config c;
    c.lookback = count("lookback");
    c.skip = count("skip");
    c.hold = count("hold");
    c.sector_cap = number("sector-cap");
    c.tax.ppm = parse<uint32_t>(get("tax-ppm"));
    c.planning = count("planning");
    c.fail_fast = get("fallback") == "error";
    require((c.fail_fast || get("fallback") == "cash") && c.sector_cap >= 0 && c.sector_cap <= 1 &&
                c.tax.ppm <= 1000000 && c.planning > 0 && c.planning <= 120,
            "configuração de risco inválida");
    require(c.lookback >= 2 && c.lookback <= 1000000 && c.skip <= 1000000 && c.hold > 0 &&
                c.hold <= 1000000,
            "janela inválida");
    auto capital = parse<Units>(get("capital"));
    require(capital > 0 && capital <= 1000000000, "capital fora da faixa");
    c.capital = rv::Money::from_units(capital).raw();
    c.cap = number("cap");
    c.exposure = number("exposure");
    c.turnover = number("turnover");
    c.entry = number("entry");
    c.keep = number("keep");
    c.lambda = number("lambda");
    require(c.cap > 0 && c.cap <= 1 && c.exposure >= 0 && c.exposure <= 1 && c.turnover >= 0 &&
                c.turnover <= 1 && c.lambda >= 0 && c.entry > 0 && c.entry <= c.keep &&
                c.keep <= 1 && number("confidence") > 0 && number("confidence") < 1,
            "limite inválido");
    auto fees = split(get("fees"));
    require(fees.size() == 7, "sete taxas ppm obrigatórias");
    for (size_t i = 0; i < 6; ++i) c.fees.ppm[i] = parse<uint32_t>(fees[i]);
    c.fees.maintenance = parse<uint32_t>(fees[6]);
    c.fees.participation = parse<uint32_t>(get("participation"));
    return c;
  }
};
void ledger(const fs::path& dir, const std::string& name, const Run& run) {
  auto file = output(dir / (name + ".csv"));
  file << "date,equity_raw,cash_raw,income_raw,realized_raw,unrealized_raw,buy_raw,sell_raw,broker,"
          "trading,exchange,halfspread,slippage,impact,maintenance,tax,turnover,exposure,hhi,units,"
          "fills,target,net,gross\n";
  for (size_t i = 0; i < run.ledger.size(); ++i) {
    auto& row = run.ledger[i];
    file << row.date << ',' << row.equity << ',' << row.cash << ',' << row.income << ','
         << row.realized << ',' << row.unrealized << ',' << row.bought << ',' << row.sold;
    for (auto fee : row.cost) file << ',' << fee;
    file << ',' << row.turnover << ',' << row.exposure << ',' << row.hhi << ',';
    vector_out(file, row.positions);
    file << ',';
    vector_out(file, row.fills);
    file << ',';
    vector_out(file, row.target);
    if (i)
      file << ',' << run.net[i - 1] << ',' << run.gross[i - 1];
    else
      file << ",NA,NA";
    file << '\n';
  }
}
void print_metrics(std::ostream& out, const std::string& name, const Metrics& scores) {
  for (auto& [key, v] : scores) out << name << ',' << key << ',' << show(v) << '\n';
}
void analyze(const Args& a, const Panel& p, const Rows& r, const fs::path& dir) {
  auto report = output(dir / "analysis.csv");
  report << "series,metric,value\n";
  if (!a.get("factors").empty()) {
    std::istringstream in(read(a.get("factors")));
    std::string line;
    require(csv_line(in, line) && line == "date,available,rf,MKT,SMB,HML,RMW,CMA",
            "cabeçalho dos fatores");
    Rows x;
    Vec rf;
    for (size_t t = 1; t < p.size(); ++t) {
      require(csv_line(in, line), "fatores ausentes");
      auto f = split(line);
      require(f.size() == 8 && parse<int>(f[0]) == p[t][0].date &&
                  parse<int>(f[1]) <= p.back()[0].date && parse<int>(f[1]) >= p[t][0].date,
              "fatores fora do corte");
      rf.push_back(parse<double>(f[2]));
      x.emplace_back();
      for (size_t j = 3; j < 8; ++j) x.back().push_back(parse<double>(f[j]));
    }
    require(!csv_line(in, line), "linhas excedentes nos fatores");
    Vec y;
    for (size_t t = 0; t < r.size(); ++t) y.push_back(mean(r[t]) - rf[t]);
    auto reg = ols(x, y);
    Strings labels{"alpha", "MKT", "SMB", "HML", "RMW", "CMA"};
    for (size_t j = 0; j < labels.size(); ++j)
      print_metrics(report, labels[j],
                    {{"beta", reg.coefficients[j]},
                     {"lower95", reg.coefficients[j] - 1.96 * reg.se[j]},
                     {"upper95", reg.coefficients[j] + 1.96 * reg.se[j]}});
    print_metrics(
        report, "equal-weight",
        {{"residual_sd", std::sqrt(variance(reg.residuals))}, {"pivot_ratio", reg.pivot_ratio}});
  } else
    report << "FF5,missing_data,NA\n";
  if (!a.get("monthly").empty()) {
    std::istringstream in(read(a.get("monthly")));
    std::string line;
    require(csv_line(in, line) && line == "month,price_raw,volume,shares", "cabeçalho mensal");
    Vec prices, v;
    int prev = 0;
    while (csv_line(in, line)) {
      auto f = split(line);
      require(f.size() == 4, "dados mensais inválidos");
      int date = parse<int>(f[0]);
      require(date >= 190001 && date <= 299912 && date % 100 >= 1 && date % 100 <= 12,
              "mês inválido");
      int month = date / 100 * 12 + date % 100;
      require(!prev || prev + 1 == month, "lacuna mensal");
      prev = month;
      prices.push_back(parse<double>(f[1]));
      double shares = parse<double>(f[3]);
      require(shares > 0, "ações emitidas ausentes");
      v.push_back(parse<double>(f[2]) / shares);
    }
    auto g = cgo(prices, v);
    report << "monthly,cgo," << show(g) << '\n';
    Vec x, y;
    for (size_t i = 36; i + 1 < prices.size(); ++i) {
      auto z = cgo(Vec(prices.begin() + static_cast<ptrdiff_t>(i - 36),
                       prices.begin() + static_cast<ptrdiff_t>(i + 1)),
                   Vec(v.begin() + static_cast<ptrdiff_t>(i - 36),
                       v.begin() + static_cast<ptrdiff_t>(i + 1)));
      if (z) {
        x.push_back(*z);
        y.push_back(prices[i + 1] / prices[i] - 1);
      }
    }
    if (x.size() >= 10 && variance(x) > 0)
      for (double q : {.05, .1, .25, .5, .75, .9, .95}) {
        auto b = quantile_line(x, y, q);
        report << "monthly,slope_" << q << ',' << b[1] << '\n';
      }
  } else
    report << "CGO,missing_data,NA\n";
}
void write_solver(std::ostream& out, const std::string& name, size_t t, const Solution& s) {
  out << name << ',' << t << ',' << s.status << ',' << s.iterations << ',' << s.micros << ','
      << s.residual << ',' << s.violation << '\n';
}
void run_all(const Args& a, const fs::path& dir, std::ostream& manifest) {
  auto c = a.config();
  auto seed = a.count("seed");
  Panel p;
  if (a.get("data").empty()) {
    p = synthetic(a.count("days"), a.count("assets"), seed);
    std::ostringstream data;
    for (auto& day : p)
      for (auto& b : day)
        data << b.date << ',' << b.id << ',' << b.close << ',' << b.volume << '\n';
    manifest << "data_sha256=" << sha(data.str()) << '\n';
  } else {
    auto bytes = read(a.get("data"));
    manifest << "data_sha256=" << sha(bytes) << '\n';
    std::istringstream input(bytes);
    p = read_market(input, a.get("calendar"));
  }
  for (auto key : {"monthly", "factors", "calendar"})
    if (!a.get(key).empty()) manifest << key << "_sha256=" << sha(read(a.get(key))) << '\n';
  validate(p);
  auto r = returns(p);
  const size_t n = p[0].size(), start = c.lookback + c.skip;
  manifest << "start=" << p[0][0].date << "\nend=" << p.back()[0].date << "\nuniverse=";
  for (auto& b : p.front()) manifest << b.id << '|';
  manifest << "\ntax=" << c.tax.version() << "\nexecution=close_next_v1\nmodel=RVQ1\n";
  if (a.command == "validate-data") {
    std::cout << p.size() << " x " << n << '\n';
    return;
  }
  if (a.command == "analyze") {
    analyze(a, p, r, dir);
    return;
  }
  require(start + 2 < p.size(), "histórico insuficiente");
  if (a.command == "features") {
    require(p.size() > 21, "histórico insuficiente para features");
    auto file = output(dir / "features.csv");
    file << "date,id";
    for (auto& k : registry) file << ',' << k;
    file << '\n';
    for (size_t t = std::max<size_t>(21, start); t < p.size(); ++t)
      for (size_t i = 0; i < n; ++i) {
        file << p[t][i].date << ',' << p[t][i].id;
        for (auto v : features(p, r, t, i)) file << ',' << v;
        file << '\n';
      }
    return;
  }
  auto solver = output(dir / "solver.csv");
  solver << "name,index,status,iterations,micros,residual,violation\n";
  if (a.command == "optimize") {
    auto cov = covariance(r);
    Limits limits;
    limits.cap.assign(n, c.cap);
    limits.exposure = c.exposure;
    auto file = output(dir / "frontier.csv");
    file << "lambda,mean,variance,weights\n";
    Vec grid{0, 1, 5, 10, 50, 100, 500, 1000};
    auto solutions = frontier(cov, limits, grid);
    for (size_t j = 0; j < grid.size(); ++j) {
      auto& s = solutions[j];
      write_solver(solver, "frontier", j, s);
      if (s.status == "converged") {
        auto& w = s.plan[0];
        file << grid[j] << ',' << dot(cov.mu, w) << ',' << risk2(w, cov.sample) << ',';
        vector_out(file, w);
        file << '\n';
      }
    }
    manifest << "delta=" << cov.delta << "\npivot_sample=" << cov.condition_sample
             << "\npivot_shrunk=" << cov.condition_shrunk << '\n';
    return;
  }
  if (a.command == "stress-test") {
    for (auto& day : p)
      for (auto& b : day) b.volume /= 4;
    manifest << "stress_volume_multiplier=0.25\n";
  }
  auto names = split(a.get("strategies"));
  auto bench = a.get("benchmark");
  Vec reference;
  if (bench == "equal-weight" || bench == "buy-hold") {
    reference =
        simulate(
            p, c, [&](size_t t, const Vec& w) { return strategy(bench, p, r, t, w, c).weights; },
            bench == "buy-hold")
            .net;
  } else {
    auto raw = read(bench);
    manifest << "benchmark_sha256=" << sha(raw) << '\n';
    std::istringstream file(raw);
    std::string line;
    require(csv_line(file, line) && line == "date,return", "benchmark inválido");
    for (size_t t = start + 1; t < p.size(); ++t) {
      require(csv_line(file, line), "benchmark incompleto");
      auto row = split(line);
      require(row.size() == 2 && parse<int>(row[0]) == p[t][0].date, "benchmark desalinhado");
      reference.push_back(parse<double>(row[1]));
    }
    require(!csv_line(file, line), "linhas excedentes no benchmark");
  }
  auto report = output(dir / "metrics.csv");
  report << "strategy,metric,value\n";
  auto folds = output(dir / "models.csv");
  folds << "model,first,until,penalty,train_us,predict_us,mae,rmse,r2_zero,ic,rank_ic,importance\n";
  auto experts = output(dir / "experts.csv");
  experts << "mode,index,regime,name,weight,risk,exposure,horizon,reason,scores,target\n";
  Rows columns;
  std::set<std::string> unique;
  Vec raw_p;
  std::vector<bool> defined;
  Strings tested;
  const std::set<std::string> models{"ridge", "elastic", "linear", "tree", "boost", "neural"},
      modes{"uniform", "regime", "lagged", "risk"};
  for (const auto& name : names) {
    require(unique.insert(name).second &&
                name.find_first_not_of("abcdefghijklmnopqrstuvwxyz-") == std::string::npos,
            "nome inválido ou repetido");
    manifest << "attempt=" << name << '\n';
    Forecast predictions;
    if (models.contains(name)) {
      predictions = walk_forward(p, r, name, start, c.hold, seed);
      for (auto& fold : predictions.folds) {
        auto model = output(dir / (name + "-" + std::to_string(fold.first) + ".model"));
        fold.model.save(model);
        folds << name << ',' << fold.first << ',' << fold.last << ',' << fold.penalty << ','
              << fold.train_us << ',' << fold.inference_us;
        for (auto key : {"mae", "rmse", "r2_zero", "ic", "rank_ic"})
          folds << ',' << show(fold.scores[key]);
        folds << ',';
        vector_out(folds, fold.model.importance);
        folds << '\n';
      }
    }
    auto run = simulate(
        p, c,
        [&](size_t t, const Vec& w) {
          if (models.contains(name)) {
            std::vector<bool> ok(n);
            for (size_t i = 0; i < n; ++i) ok[i] = p[t][i].liquid() && p[t][i].member;

            return selected(predictions.scores[t], ok, w, c);
          }
          if (modes.contains(name) || name == "defensive" || name == "liquidity") {
            auto mix = ensemble(p, r, t, w, c, modes.contains(name) ? name : "uniform");
            for (size_t j = 0; j < mix.experts.size(); ++j) {
              auto& e = mix.experts[j];
              experts << name << ',' << t << ',' << mix.regime << ',' << e.name << ','
                      << mix.blend[j] << ',' << e.volatility << ',' << e.exposure << ','
                      << e.horizon << ',' << e.reason << ',';
              vector_out(experts, e.scores);
              experts << ',';
              vector_out(experts, e.weights);
              experts << '\n';
              if (e.name == name) return e.weights;
            }
            return mix.weights;
          }
          auto d = strategy(name, p, r, t, w, c);
          if (d.solver) write_solver(solver, name, t, *d.solver);
          return d.weights;
        },
        name == "buy-hold");
    ledger(dir, name, run);
    auto m = run.report(reference, a.number("rf"), a.number("confidence"));
    print_metrics(report, name, m);
    std::cout << name;
    for (auto key : {"cagr", "sharpe", "max_drawdown", "turnover", "cost_brl"})
      std::cout << " " << key << "=" << show(m[key]);
    std::cout << '\n';
    if (a.command == "monte-carlo" || a.command == "stress-test") {
      Scenario s{
          a.get("method"), a.count("paths"),  a.count("horizon"), a.count("block"),      seed,
          a.number("vol"), a.number("crash"), a.number("bear"),   a.number("extra-cost")};
      require(s.paths <= 1000000 && s.horizon <= 10000, "cenário excessivo");
      if (a.command == "stress-test") {
        s.vol *= 2;
        s.crash = std::max(s.crash, .25);
        s.extra_cost += .0005;
        s.bear += .0003;
      }
      auto mc = monte_carlo(run.net, s);
      for (auto key : {"median", "p05", "p95"})
        mc[std::string("terminal_brl_") + key] = a.number("capital") * (1 + mc.at(key).value());
      if (a.command == "stress-test") {
        auto matrix = covariance(r).sample;
        Vec equal(n, 1 / num(n));
        mc["equal_variance"] = risk2(equal, matrix);
        for (size_t i = 0; i < n; ++i)
          for (size_t j = 0; j < n; ++j)
            if (i != j)
              matrix[i * n + j] =
                  .5 * (matrix[i * n + j] + std::sqrt(matrix[i * n + i] * matrix[j * n + j]));
        mc["equal_variance_corr_shock"] = risk2(equal, matrix);
      }
      print_metrics(report, name, mc);
      for (auto& [key, v] : mc) std::cout << key << "=" << show(v) << " ";
      std::cout << '\n';
    }
    if (a.command == "research") {
      columns.push_back(run.net);
      Vec excess = run.net;
      for (auto& x : excess) x -= a.number("rf");
      auto test = hac(excess, std::min<size_t>(5, excess.size() - 1));
      print_metrics(report, name,
                    {{"t_hac", test.t},
                     {"se_hac", test.se},
                     {"p", test.p},
                     {"low95", test.lower},
                     {"high95", test.upper}});
      defined.push_back(test.p.has_value());
      raw_p.push_back(test.p.value_or(1));
      tested.push_back(name);
    }
    manifest << "complete=" << name << '\n';
  }
  if (a.command == "research") {
    auto adj = adjust(raw_p);
    for (size_t i = 0; i < tested.size(); ++i)
      if (!defined[i])
        print_metrics(report, tested[i], {{"bonferroni", {}}, {"holm", {}}, {"bh", {}}});
      else
        print_metrics(
            report, tested[i],
            {{"bonferroni", adj.bonferroni[i]}, {"holm", adj.holm[i]}, {"bh", adj.bh[i]}});
    size_t blocks = a.count("blocks");
    require(blocks >= 2 && blocks <= 60, "blocos inválidos");
    size_t drop = columns[0].size() % blocks;
    for (auto& column : columns) {
      require(column.size() == columns.front().size(), "séries interrompidas");
    }
    for (auto& column : columns) column.resize(column.size() - drop);
    auto result = cscv(columns, blocks, a.count("limit"), seed);
    manifest << "hypotheses=" << tested.size() << "\ntrim_tail=" << drop
             << "\ncombinations=" << result.splits.size() << "\napproximate=" << result.approximate
             << '\n';
    report << "all,pbo," << result.probability << '\n';
    auto file = output(dir / "cscv.csv");
    file << "winner,train,test,degradation,logit,train_rank,test_rank\n";
    for (auto& s : result.splits) {
      file << names[s.winner] << ',' << s.train << ',' << s.test << ',' << s.train - s.test << ','
           << s.logit << ',';
      vector_out(file, s.train_ranks);
      file << ',';
      vector_out(file, s.test_ranks);
      file << '\n';
    }
  }
}
}  // namespace
int main(int argc, char** argv) {
  std::ofstream manifest;
  auto start = Clock::now();
  try {
    Args a(argc, argv);
    auto id = std::to_string(std::chrono::system_clock::now().time_since_epoch().count()) + "-" +
              std::to_string(::getpid());
    fs::path dir = a.get("out").empty() ? "quant-" + id : a.get("out");
    require(fs::create_directories(dir), "diretório de saída já existe");
    manifest = output(dir / "manifest.txt");
    utsname sys{};
    ::uname(&sys);
    std::ifstream cpu("/proc/cpuinfo");
    std::string line;
    while (std::getline(cpu, line))
      if (line.starts_with("model name")) {
        manifest << "cpu=" << line.substr(line.find(':') + 1) << '\n';
        break;
      }
    manifest << "schema=RVQ1\nid=" << id << "\ncode=" << RV_QUANT_HASH << "\nhost=" << sys.machine
             << ' ' << sys.release << "\ncommand=" << a.command << '\n';
    for (auto& [key, v] : a.options) manifest << key << '=' << v << '\n';
    std::cout << dir << '\n';
    run_all(a, dir, manifest);
    manifest << "status=ok\nseconds=" << std::chrono::duration<double>(Clock::now() - start).count()
             << '\n';
  } catch (const std::exception& e) {
    if (manifest.is_open() && manifest.good())
      manifest << "status=failed\nerror=" << e.what() << '\n';
    std::cerr << e.what() << '\n';
    return 1;
  }
}
