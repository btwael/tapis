//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/engines/engine.hh"
#include "tapis/engines/hornice/learner.hh"
#include "tapis/engines/hornice/teacher.hh"
#include "tapis/engines/hornice/qdt/quantifier.hh"

namespace tapis::HornICE {

  //*-- HornICE
  class HornICE {
  public:
    HornICE(const Problem &problem, Learner &learner);

    //*- methods

    VerificationResult verify();

  private:
    Teacher _teacher;
    Learner &_learner;
  };

} // namespace tapis::HornICE
