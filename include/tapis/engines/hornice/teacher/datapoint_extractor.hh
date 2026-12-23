//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "termface/core/model.hh"
#include "tapis/engines/hornice/datapoint.hh"

namespace tapis::HornICE {

  //*-- DatapointExtractor
  class DatapointExtractor {
  public:
    DatapointExtractor(const Problem &problem, DatapointManager &datapoints);

    //*- methods

    const DatapointConstraint *extract(const CHCClause &clause, const termface::core::Model &model) const;

  private:
    const Problem &_problem;
    DatapointManager &_datapoints;

    //*- methods

    const Datapoint *_extract(const termface::core::Expr &atom, const termface::core::Model &model) const;
  };

} // namespace tapis::HornICE
