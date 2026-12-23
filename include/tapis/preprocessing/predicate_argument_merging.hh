//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/pass.hh"

namespace tapis::preprocessing {

  //*-- PredicateArgumentMerging
  /// Merge positions identified by certified, strengthened invariants.
  class PredicateArgumentMerging final: public TransformationPass {
  public:
    //*- methods

    Problem transform(const Problem &problem) override;

    Solution lift(Solution solution) const override;

  private:
    struct Merge {
      Predicate source;
      Predicate reduced;
      std::vector<std::size_t> positions;
      std::vector<termface::core::Expr> replacements;
    };

    std::unordered_map<termface::core::Expr, Merge> _merges;
  };

} // namespace tapis::preprocessing
