//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/engines/options.hh"
#include "tapis/pass.hh"

namespace tapis::ai {

  //*-- AbstractInterpreter
  class AbstractInterpreter final: public AnalysisPass {
  public:
    explicit AbstractInterpreter(AbsIntDomain domain);

    //*- methods

    void run(Problem &problem) const override;

  private:
    AbsIntDomain _domain;
  };

}
