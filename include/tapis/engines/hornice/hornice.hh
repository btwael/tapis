//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/engines/hornice/learner.hh"
#include "tapis/engines/hornice/teacher.hh"
#include "tapis/engines/hornice/qdt/quantifier.hh"

namespace tapis::HornICE {

  //*-- VerifierResponse
  enum class VerifierResponse {
    SAFE,
    UNSAFE,
    UNKNOWN
  };

  //*-- HornICE
  class HornICE {
  public:
    HornICE(const Problem &problem, Learner &learner);

    //*- methods

    VerifierResponse verify();

  private:
    Teacher _teacher;
    Learner &_learner;
  };

}
