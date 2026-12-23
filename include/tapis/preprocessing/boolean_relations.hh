//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/pass.hh"

namespace tapis::preprocessing {

  //*-- BooleanRelations
  /// Project clause-local Boolean auxiliaries while preserving the relation
  /// between predicate arguments and the variables used by theory constraints.
  class BooleanRelations: public TransformationPass {
  public:
    //*- methods

    Problem transform(const Problem &problem) override;

    Solution lift(Solution solution) const override { return solution; }
  };

} // namespace tapis::preprocessing
