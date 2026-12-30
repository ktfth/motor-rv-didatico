#pragma once
#include <algorithm>

#include "base/rounding.hpp"
namespace rv::quant {
// Hipótese experimental isolada. Sem compensação de prejuízos ou tratamento fiscal brasileiro.
struct Tax {
  uint32_t ppm{};
  const char* version() const { return ppm ? "positive-realized-v1" : "absent"; }
  Money on_gain(Money gain) const {
    return fee_half_up(Money::from_raw(std::max<int64_t>(gain.raw(), 0)), ppm);
  }
};
}  // namespace rv::quant
