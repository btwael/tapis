//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <map>
#include "tapis/diagramization/pass.hh"

namespace tapis::diagramization {

  //*-- Equality
  /// Representatives are original parameters. The teacher strengthens the
  /// lifted hypothesis with the preanalysis invariant outside the quantifiers.
  class Equality final: public Pass {
  public:
    Equality(const tapis::Problem &problem, const Solution &invariants);

    //*- methods

    void project_view(const Predicate *predicate, LearningView &view) const override;

    z3::expr project(const ice::Datapoint *source, const Predicate *predicate, const ice::DatapointValues &values,
                     const Next &next) const override;

    bool observe(const ice::DatapointConstraints &constraints) override;

  private:
    std::map<const Predicate *, LearningView::Aliases> _aliases;
  };

} // namespace tapis::diagramization
