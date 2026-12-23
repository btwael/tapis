//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include "hcvc/clause/predicate.hh"
#include "hcvc/clause/set.hh"
#include "tapis/engines/buckets.hh"

namespace tapis {

  //*-- Outputs
  class Outputs {
  public:
    std::map<const hcvc::Predicate *, hcvc::Expr> preanalysis_invariants;
    bool preanalysis_converged = false;
    hcvc::ClauseSet clauses;
    ParameterBuckets buckets;
  };

  //*-- get_outputs()
  Outputs &get_outputs();

}
