//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/options.hh"
#include "tapis/pass.hh"
#include "tapis/engines/engine.hh"

namespace tapis {

  //*-- Driver
  class Driver {
  public:
    //*- methods

    int run();

  private:
    //*- methods

    /// A certified family can already solve all queries before learning.
    std::optional<Solution> preprocess(ProblemPipeline &pipeline) const;

    VerificationResult verify(ProblemPipeline &pipeline) const;

    void print_passes(const ProblemPipeline &pipeline) const;
  };

} // namespace tapis
