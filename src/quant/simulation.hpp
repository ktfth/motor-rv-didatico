#pragma once
#include <array>
#include <functional>
#include <iosfwd>

#include "base/rounding.hpp"
#include "quant/stats.hpp"
#include "quant/tax.hpp"
namespace rv::quant {
using Units = int64_t;
struct Bar {
  int date{}, available{}, ingested{};
  std::string id, ticker, sector;
  Units close{}, volume{}, lot = 1, distribution{}, split = 1, group = 1;
  std::string state = "live";
  bool member = true;
  bool liquid() const { return state == "live" && close > 0 && volume > 0; }
};
using Day = std::vector<Bar>;
using Panel = std::vector<Day>;
bool csv_line(std::istream&, std::string&);
Panel read_market(std::istream&, const std::string& calendar = "");
Panel synthetic(size_t days, size_t assets, uint64_t seed);
void validate(const Panel&);
Rows returns(const Panel&);
struct Fees {
  // Corretagem, negociação, emolumentos, meio spread, slippage e impacto em ppm.
  std::array<uint32_t, 6> ppm{0, 0, 0, 0, 0, 0};
  uint32_t maintenance{}, participation = 100000;
};
struct Config {
  Units capital = 100000 * Money::kOne;
  size_t lookback = 63, skip = 0, hold = 21;
  double cap = 1, exposure = 1, entry = .1, keep = .2, turnover = 1, lambda = 10;
  Fees fees{};
  Tax tax{};
  bool fail_fast = false;
  size_t planning = 3;
  double sector_cap = 1;
};
struct Record {
  int date{};
  Units equity{}, cash{}, income{}, realized{}, unrealized{}, bought{}, sold{};
  std::array<Units, 8> cost{};
  std::vector<Units> positions, fills;
  Vec target;
  double turnover{}, exposure{}, hhi{};
  Units expenses() const { return std::accumulate(cost.begin(), cost.end(), Units{}); }
};
struct Run {
  std::vector<Record> ledger;
  Vec net, gross;
  Metrics report(const Vec& benchmark = {}, double rf = 0, double confidence = .95) const;
};
using Signal = std::function<Vec(size_t, const Vec&)>;
Run simulate(const Panel&, const Config&, const Signal&, bool buy_hold = false);
}  // namespace rv::quant
