//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/options.hh"
#include "tapis/pass.hh"

namespace tapis::analysis::absint {

  //*-- AbstractInterpreter
  class AbstractInterpreter final: public AnalysisPass {
  public:
    explicit AbstractInterpreter(AbsIntDomain domain);

    //*- methods

    /// Publish only certified invariants over the canonical predicate parameters.
    void run(Problem &problem) const override;

  private:
    AbsIntDomain _domain;
  };

} // namespace tapis::analysis::absint
