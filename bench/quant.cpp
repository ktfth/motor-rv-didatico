#include <chrono>
#include <iomanip>
#include <iostream>
#include <random>

#include <sys/resource.h>

#include "quant/experts.hpp"
using namespace rv::quant;
namespace {
using Clock = std::chrono::steady_clock;
double elapsed(Clock::time_point t) {
  return std::chrono::duration<double>(Clock::now() - t).count();
}
void measure(size_t n, size_t days) {
  auto start = Clock::now();
  auto p = synthetic(days + 1, n, 42);
  auto r = returns(p);
  auto begin = Clock::now();
  auto c = covariance(r);
  double seconds = elapsed(begin);
  Limits l;
  l.cap.assign(n, 1);
  Objective o;
  o.iterations = 100;
  auto sol = optimize(Vec(n), c.shrunk, Vec(n), l, o);
  Config config;
  config.lookback = 63;
  double latency = 0;
  size_t count = 0;
  begin = Clock::now();
  auto run = simulate(p, config, [&](size_t t, const Vec& w) {
    auto when = Clock::now();
    auto a = strategy("momentum", p, r, t, w, config).weights;
    latency += elapsed(when);
    ++count;
    return a;
  });
  double bt = elapsed(begin), total = elapsed(start);
  rusage usage{};
  getrusage(RUSAGE_SELF, &usage);
  std::cout << n << ',' << days << ',' << total << ',' << num(n * days) / total << ',' << 1 / bt
            << ',' << usage.ru_maxrss << ',' << latency * 1e6 / num(count) << ',' << sol.micros
            << ',' << seconds << ',' << sol.status << ',' << sol.residual << ',' << c.delta << ','
            << run.ledger.back().equity << std::endl;
}
}  // namespace
int main(int argc, char** argv) {
  try {
    require(argc == 1 || (argc == 2 && std::string(argv[1]) == "--full"),
            "uso: motor-rv-quant-bench [--full]");
    std::cout << std::setprecision(10)
              << "assets,days,total_s,cells_s,backtests_s,peak_kib,signal_us,solver_us,cov_s,"
                 "status,residual,delta,equity_raw\n";
    for (size_t n : {10u, 50u, 100u, 500u, 1000u})
      for (size_t t : {252u, 1260u, 2520u})
        if (argc == 2 || (n == 10 && t == 252)) measure(n, t);
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
