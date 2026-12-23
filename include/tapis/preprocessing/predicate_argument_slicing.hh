//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/pass.hh"

namespace tapis::preprocessing {

  //*-- PredicateArgumentSlicing
  /// Discard unobservable positions, preserving guard dependencies and joins.
  class PredicateArgumentSlicing final: public TransformationPass {
  public:
    //*- methods

    Problem transform(const Problem &problem) override;

    Solution lift(Solution solution) const override;

  private:
    struct Slice {
      Predicate source;
      Predicate reduced;
      std::vector<std::size_t> positions;
    };

    std::unordered_map<termface::core::Expr, Slice> _slices;
  };

} // namespace tapis::preprocessing
