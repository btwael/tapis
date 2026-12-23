//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/pass.hh"

namespace tapis::preprocessing {

  //*-- AcyclicPredicateElimination
  /// Substitute exact definitions of acyclic predicates. A failed projection
  /// leaves the predicate and all predicates depending on it in the problem.
  class AcyclicPredicateElimination: public TransformationPass {
  public:
    //*- methods

    Problem transform(const Problem &problem) override;

    Solution lift(Solution solution) const override;

  private:
    Solution _definitions;
  };

} // namespace tapis::preprocessing
