//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/pass.hh"

namespace tapis::preprocessing {

  //*-- SharedPredicateFactoring
  /// Factor a shared relation over stable arguments and retain the full residuals.
  class SharedPredicateFactoring final: public TransformationPass {
  public:
    //*- methods

    Problem transform(const Problem &problem) override;

    Solution lift(Solution solution) const override;

  private:
    struct Factor {
      Predicate source;
      std::vector<std::size_t> positions;
      std::size_t group;
    };

    std::vector<Predicate> _shared;
    std::unordered_map<termface::core::Expr, Factor> _factors;
  };

} // namespace tapis::preprocessing
