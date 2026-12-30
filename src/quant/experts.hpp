#pragma once
#include "quant/models.hpp"
namespace rv::quant {
struct Expert {
  std::string name;
  Vec scores, weights;
  double volatility, exposure;
  size_t horizon, as_of;
  std::string reason;
};
struct Mixture {
  std::vector<Expert> experts;
  std::string regime;
  Vec blend, weights;
};
Mixture ensemble(const Panel&, const Rows&, size_t, const Vec&, const Config&,
                 const std::string& mode, const std::vector<Fundamental>& fundamentals = {});
struct Annotation {
  std::string schema, document, model, label;
  double confidence;
  int available;
};
using LocalReader = std::function<Annotation(const std::string&)>;
std::optional<Annotation> annotate(const std::string& document, int now, std::ostream& audit,
                                   const LocalReader& reader = {});
}  // namespace rv::quant
