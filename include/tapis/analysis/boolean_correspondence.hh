//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/pass.hh"

namespace tapis::analysis {

  //*-- BooleanCorrespondence
  /// Infer Boolean constants, equalities and complements by refining candidate
  /// classes until all facts and rules certify the same family of invariants.
  class BooleanCorrespondence: public AnalysisPass {
  public:
    //*- methods

    void run(Problem &problem) const override;
  };

} // namespace tapis::analysis
