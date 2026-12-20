//
// Copyright (c) 2022 Wael-Amine Boutglay
//

#pragma once

#include <unordered_map>
#include "tapis/engines/hornice/datapoint.hh"
#include "tapis/engines/hornice/qdt/quantifier.hh"

namespace tapis::HornICE::qdt {

  //*-- Diagramization
  /// Project concrete datapoints onto scalar values and quantified array reads.
  class Diagramization {
  public:
    Diagramization(QuantifierManager &quantifier_manager, z3::context &context);

    //*- methods

    const Datapoints &get_diagrams(const Datapoint *source);

    /// Replace each source symbol by the conjunction of its projected symbols.
    const DatapointConstraint *reduce(const DatapointConstraint *constraint);

    /// Discard projections and reduced constraints when the quantifiers change.
    void clear();

  private:
    QuantifierManager &_quantifier_manager;
    DatapointManager _manager;
    std::unordered_map<const Datapoint *, Datapoints> _cache;
  };

}
