#include "quant/simulation.hpp"

#include <charconv>
#include <random>
#include <set>
#include <sstream>

#include "ingress/simulator.hpp"
namespace rv::quant {
namespace {
Units checked(i128 v) {
  require(v >= -kMaxMoneyRaw && v <= kMaxMoneyRaw, "limite monetário");
  return static_cast<Units>(v);
}
double real(Units x) {
  return static_cast<double>(x);
}
Units value(Units n, Units price) {
  require(n >= 0 && n <= 100000000, "limite de quantidade");
  checked(static_cast<i128>(n) * price);
  return notional_half_even(Qty::from_units(n), Price::from_raw(price * 10000), 1).raw();
}
Units charge(Units amount, uint32_t ppm) {
  return fee_half_up(Money::from_raw(amount), ppm).raw();
}
template <class T>
T integer(const std::string& s) {
  T v{};
  auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
  require(ec == std::errc{} && ptr == s.data() + s.size(), "inteiro inválido " + s);
  return v;
}
}  // namespace
void validate(const Panel& p) {
  require(p.size() >= 2 && !p.front().empty(), "painel vazio ou insuficiente");
  std::set<std::string> ids;
  std::vector<bool> dead(p.front().size()), listed(p.front().size());
  int previous = 0;
  for (const auto& day : p) {
    require(day.size() == p.front().size() && day.front().date > previous,
            "datas duplicadas ou dados ausentes");
    for (size_t i = 0; i < day.size(); ++i) {
      const auto& b = day[i];
      require(b.date == day.front().date && b.available == b.date && b.ingested >= b.available,
              "preço atrasado ou data inválida");
      require(!b.id.empty() &&
                  (previous != 0 ||
                   (b.id.find_first_not_of(
                        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") ==
                        std::string::npos &&
                    b.id.front() != '-')) &&
                  b.id == p.front()[i].id && (previous != 0 || ids.insert(b.id).second),
              "id duplicado ou fora de ordem");
      require(b.close >= 0 && b.close <= 10000000000LL && b.volume >= 0 &&
                  b.volume <= 1000000000000LL && b.lot > 0 && b.lot <= 100000000 &&
                  b.distribution >= 0 && b.distribution <= 10000000000LL && b.split > 0 &&
                  b.group > 0 && b.split <= 1000000 && b.group <= 1000000,
              "preço, volume, lote ou evento inválido");
      require(b.state == "live" || b.state == "halt" || b.state == "exit" || b.state == "absent",
              "estado inválido");
      require(!dead[i] || b.state == "absent", "id deslistado reutilizado");
      if (b.state == "absent") {
        require(b.close == 0 && b.volume == 0 && b.distribution == 0 && (!listed[i] || dead[i]),
                "ausência sem deslistagem");
      }
      if (b.state == "live" || b.state == "halt") require(b.close > 0, "preço ausente");
      if (b.state == "exit") dead[i] = true;
      if (b.state != "absent") listed[i] = true;
    }
    previous = day.front().date;
  }
}
bool csv_line(std::istream& input, std::string& line) {
  if (!std::getline(input, line)) {
    require(input.eof() && !input.bad(), "erro de leitura CSV");
    return false;
  }
  if (line.ends_with('\r')) line.pop_back();
  require(line.size() <= 4096 && !line.ends_with(','), "linha CSV longa ou com campo final vazio");
  return true;
}
Panel read_market(std::istream& input, const std::string& calendar) {
  std::string line;
  auto read = [&]() { return csv_line(input, line); };
  require(read() && line ==
                        "event_time,available_time,ingestion_time,id,ticker,sector,close_raw,"
                        "volume,lot,income_raw,split,group,state,member",
          "cabeçalho CSV inválido");
  Panel p;
  while (read()) {
    std::istringstream ss(line);
    std::vector<std::string> f;
    for (std::string v; std::getline(ss, v, ',');) f.push_back(v);
    require(f.size() == 14 && (f[13] == "1" || f[13] == "0"), "linha inválida");
    Bar b{integer<int>(f[0]),
          integer<int>(f[1]),
          integer<int>(f[2]),
          f[3],
          f[4],
          f[5],
          integer<Units>(f[6]),
          integer<Units>(f[7]),
          integer<Units>(f[8]),
          integer<Units>(f[9]),
          integer<Units>(f[10]),
          integer<Units>(f[11]),
          f[12],
          f[13] == "1"};
    if (p.empty() || p.back().front().date != b.date) p.emplace_back();
    p.back().push_back(b);
  }
  validate(p);
  if (!calendar.empty()) {
    std::vector<ingress::DiaDePregao> days;
    std::string error;
    bool ok = ingress::carrega_calendario(calendar, static_cast<uint32_t>(p.front().front().date),
                                          static_cast<uint32_t>(p.size()), days, error);
    require(ok, error);
    for (size_t i = 0; i < p.size(); ++i)
      require(days[i].data == static_cast<uint32_t>(p[i][0].date),
              "pregão ausente ou fora do calendário");
  }
  return p;
}
Panel synthetic(size_t days, size_t n, uint64_t seed) {
  require(days >= 2 && days <= 100000 && n > 0 && n <= 1000 && days * n <= 4000000,
          "dimensões sintéticas inválidas");
  std::mt19937_64 rng(seed);
  Panel p(days, Day(n));
  for (size_t t = 0; t < days; ++t) {
    Units shock = static_cast<Units>(rng() % 161) - 80;
    for (size_t i = 0; i < n; ++i) {
      auto& b = p[t][i];
      b.date = b.available = b.ingested = static_cast<int>(t + 1);
      b.id = b.ticker = "S" + std::to_string(i);
      b.sector = std::to_string(i % 3);
      b.volume = 10000 + static_cast<Units>(rng() % 150000);
      Units drift = static_cast<Units>((i + t / 84) % 7) - 2;
      Units r = shock + drift + static_cast<Units>(rng() % 401) - 200;
      b.close =
          t ? std::clamp<Units>(mul_div<Rounding::HalfEven>(p[t - 1][i].close, 10000 + r, 10000), 1,
                                10000000000LL)
            : 100000 + static_cast<Units>(i) * 1000;
    }
  }
  return p;
}
Rows returns(const Panel& p) {
  validate(p);
  Rows r(p.size() - 1, Vec(p[0].size()));
  for (size_t t = 1; t < p.size(); ++t)
    for (size_t i = 0; i < p[0].size(); ++i) {
      const auto& b = p[t][i];
      auto prev = p[t - 1][i].close;
      if (prev > 0)
        r[t - 1][i] =
            (real(b.close) * real(b.split) / real(b.group) + real(b.distribution)) / real(prev) - 1;
    }
  return r;
}
Run simulate(const Panel& p, const Config& c, const Signal& signal, bool buy_hold) {
  validate(p);
  require(c.lookback < p.size() && c.skip < p.size() && c.lookback + c.skip + 2 < p.size() &&
              c.hold > 0 && c.cap > 0 && c.cap <= 1 && c.exposure >= 0 && c.exposure <= 1 &&
              c.capital > 0 && money_in_range(c.capital) && c.turnover >= 0 && c.turnover <= 1,
          "configuração ou histórico inválido");
  for (auto f : c.fees.ppm) require(f <= 1000000, "taxa inválida");
  require(c.fees.participation <= 1000000 && c.fees.maintenance <= 1000000 && c.tax.ppm <= 1000000,
          "participação ou manutenção inválida");
  size_t n = p[0].size(), start = c.lookback + c.skip;
  std::vector<Units> qty(n), basis(n), orders(n);
  Units cash = c.capital, prev = cash, realized = 0, income = 0, expenses = 0;
  bool pending = false;
  Run run;
  for (size_t t = start; t < p.size(); ++t) {
    const auto& d = p[t];
    Record rec;
    rec.date = d[0].date;
    auto realize = [&](Units gain) {
      realized = checked(realized + gain);
      auto tax = c.tax.on_gain(Money::from_raw(gain)).raw();
      rec.cost[7] = checked(rec.cost[7] + tax);
      cash -= tax;
    };
    rec.fills.resize(n);
    for (size_t i = 0; i < n; ++i) {
      const auto& b = d[i];
      Units paid = value(qty[i], b.distribution);
      rec.income = checked(rec.income + paid);
      cash = checked(cash + paid);
      require(qty[i] * b.split % b.group == 0, "fração corporativa requer tratamento explícito");
      qty[i] = qty[i] * b.split / b.group;
      if (b.split != b.group) orders[i] = 0;
      if (b.state == "exit") {
        Units amount = value(qty[i], b.close);
        cash = checked(cash + amount);
        realize(amount - basis[i]);
        qty[i] = basis[i] = orders[i] = 0;
      }
    }
    income = checked(income + rec.income);
    auto invested = [&]() {
      Units total = 0;
      for (size_t i = 0; i < n; ++i) total = checked(total + value(qty[i], d[i].close));
      return total;
    };
    Units marked = invested();
    Units initial = checked(cash + marked + rec.cost[7]);
    Units room = static_cast<Units>(real(initial) * c.turnover);
    if (pending)
      for (bool buy : {false, true})
        for (size_t i = 0; i < n; ++i) {
          const auto& b = d[i];
          if (!b.liquid() || (buy && !b.member) || orders[i] == 0 || (orders[i] > 0) != buy)
            continue;
          Units limit =
              std::min({std::abs(orders[i]),
                        mul_div<Rounding::TowardZero>(b.volume, c.fees.participation, 1000000),
                        room / b.close});
          if (buy) {
            Units max_name = static_cast<Units>(real(initial) * c.cap) - value(qty[i], b.close);
            Units max_total = static_cast<Units>(real(initial) * c.exposure) - marked;
            limit = std::max<Units>(0, std::min(limit, std::min(max_name, max_total) / b.close));
          } else
            limit = std::min(limit, qty[i]);
          auto costs = [&](Units amount, Units shares) {
            std::array<Units, 6> fees{};
            for (size_t k = 0; k < fees.size(); ++k) fees[k] = charge(amount, c.fees.ppm[k]);
            fees[5] = mul_div<Rounding::HalfUp>(fees[5], shares, b.volume);
            return fees;
          };
          Units lo = 0, hi = limit / b.lot;
          while (lo < hi) {
            Units mid = (hi + lo + 1) / 2, q = mid * b.lot, amount = value(q, b.close);
            auto fees = costs(amount, q);
            Units total = std::accumulate(fees.begin(), fees.end(), Units{});
            if ((buy ? amount : -amount) + total +
                        (buy ? charge(marked + amount, c.fees.maintenance) : 0) <=
                    cash &&
                (!buy ||
                 (real(value(qty[i], b.close) + amount) <=
                      real(initial - rec.expenses() - total) * c.cap &&
                  real(marked + amount) <= real(initial - rec.expenses() - total) * c.exposure)))
              lo = mid;
            else
              hi = mid - 1;
          }
          Units q = lo * b.lot;
          if (!q) continue;
          Units amount = value(q, b.close);
          auto fees = costs(amount, q);
          for (size_t k = 0; k < fees.size(); ++k) {
            cash -= fees[k];
            rec.cost[k] += fees[k];
          }
          room -= amount;
          marked += buy ? amount : -amount;
          if (buy) {
            cash -= amount;
            rec.bought += amount;
            basis[i] = checked(basis[i] + amount);
            qty[i] += q;
          } else {
            Units removed = mul_div<Rounding::HalfEven>(basis[i], q, qty[i]);
            basis[i] -= removed;
            realize(amount - removed);
            cash = checked(cash + amount);
            qty[i] -= q;
            rec.sold += amount;
          }
          rec.fills[i] = buy ? q : -q;
        }
    pending = false;
    Units assets = invested();
    require(assets == marked, "marca incremental inválida");
    rec.cost[6] = t == start ? 0 : charge(assets, c.fees.maintenance);
    cash -= rec.cost[6];
    require(cash >= 0, "caixa insuficiente para manutenção");
    expenses = checked(expenses + rec.expenses());
    rec.cash = cash;
    rec.equity = checked(cash + assets);
    rec.realized = realized;
    rec.positions = qty;
    for (size_t i = 0; i < n; ++i)
      rec.unrealized = checked(rec.unrealized + value(qty[i], d[i].close) - basis[i]);
    require(rec.equity == c.capital + income + realized + rec.unrealized - expenses,
            "falha de reconciliação");
    Vec w(n);
    if (rec.equity > 0) {
      for (size_t i = 0; i < n; ++i) w[i] = real(value(qty[i], d[i].close)) / real(rec.equity);
      rec.exposure = sum(w);
      rec.hhi = dot(w, w);
    }
    rec.turnover = initial ? real(rec.bought + rec.sold) / real(initial) : 0;
    if (t > start) {
      run.net.push_back(real(rec.equity) / real(prev) - 1);
      run.gross.push_back(real(rec.equity + rec.expenses()) / real(prev) - 1);
    }
    if (rec.equity > 0 && (t - start) % c.hold == 0 && (!buy_hold || t == start)) {
      rec.target = signal(t, w);
      require(rec.target.size() == n, "sinal incompleto");
      for (size_t i = 0; i < n; ++i) {
        double target = rec.target[i];
        require(target >= 0 && target <= c.cap + 1e-10, "limite de concentração");
        if (!d[i].liquid()) {
          orders[i] = 0;
          continue;
        }
        if (!d[i].member) require(target == 0, "fora do universo");
        double desired = real(rec.equity) * target / real(d[i].close);
        require(desired <= 100000000, "posição excessiva");
        orders[i] = static_cast<Units>(std::floor(desired)) - qty[i];
      }
      require(sum(rec.target) <= c.exposure + 1e-10, "limite de exposição");
      pending = true;
    }
    run.ledger.push_back(std::move(rec));
    prev = run.ledger.back().equity;
    if (prev == 0) break;
  }
  return run;
}
Metrics Run::report(const Vec& benchmark, double rf, double confidence) const {
  auto m = metrics(net, benchmark, rf, 252, confidence);
  m["gross"] = metrics(gross)["net"];
  double turnover = 0, cost = 0, exposure = 0, hhi = 0, tax = 0;
  for (const auto& row : ledger) {
    turnover += row.turnover;
    cost += real(row.expenses() - row.cost[7]) / Money::kOne;
    tax += real(row.cost[7]) / Money::kOne;
    exposure += row.exposure;
    hhi += row.hhi;
  }
  m["turnover"] = turnover;
  m["cost_brl"] = cost;
  m["tax_brl"] = tax;
  m["exposure"] = exposure / num(ledger.size());
  m["hhi"] = hhi / num(ledger.size());
  return m;
}
}  // namespace rv::quant
