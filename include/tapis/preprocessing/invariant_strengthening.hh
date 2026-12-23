//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/pass.hh"

namespace tapis::preprocessing {

  //*-- InvariantStrengthening
  class InvariantStrengthening final: public TransformationPass {
  public:
    //*- methods

    Problem transform(const Problem &problem) override;

    Solution lift(Solution solution) const override;

  private:
    Solution _invariants;
  };

} // namespace tapis::preprocessing
