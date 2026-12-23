//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/pass.hh"

namespace tapis::analysis {

  //*-- BucketAnalysis
  /// Infer the roles of predicate parameters from array accesses and scalar dependencies.
  class BucketAnalysis final: public AnalysisPass {
  public:
    //*- methods

    void run(Problem &problem) const override;
  };

} // namespace tapis::analysis
