//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/engines/attributes/domains/polyhedra.hh"

#include <string>
#include <utility>
#include "tapis/engines/attributes/domains/bound.hh"

namespace tapis::HornICE::qdt {

  //*-- PolyhedraEnumerator
  tf::Expr PolyhedraEnumerator::separator(const Datapoints &group) const {
    // Unit coefficient vectors already cover every varying coordinate.
    return separating_bound(terms(), group);
  }

  void PolyhedraEnumerator::enumerate() {
    auto bound = _bound++;
    std::vector<std::pair<long, tf::Expr>> coefficients;
    for(long k = bound; k > 0; --k) {
      coefficients.emplace_back(-k, context().Int.value(std::to_string(-k))->expr());
      coefficients.emplace_back(k, context().Int.value(std::to_string(k))->expr());
    }
    coefficients.emplace_back(0, context().Int.value("0")->expr());

    // Enumerate the coefficient vectors in order, sharing each left side across all bounds.
    std::vector<tf::Expr> products;
    auto enumerate = [&](auto &self, long sum) -> void {
      if(products.size() == terms().size()) {
        if(sum != 0) {
          auto left = context().add(products);
          for(const auto &coefficient: coefficients) {
            auto formula = context().le(left, coefficient.second);
            emit(formula);
          }
        }
        return;
      }
      const auto &term = terms()[products.size()];
      for(const auto &[value, coefficient]: coefficients) {
        products.push_back(context().mul(coefficient, term));
        self(self, sum + value);
        products.pop_back();
      }
    };
    enumerate(enumerate, 0);
  }

} // namespace tapis::HornICE::qdt
