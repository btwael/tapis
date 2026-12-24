//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/diagramization/pass.hh"

namespace tapis::diagramization {

  //*-- ArrayElimination
  class ArrayElimination: public Pass {
  public:
    //*- methods

    void project_view(const Predicate *predicate, LearningView &view) const override;

    z3::expr project(const ice::Datapoint *source, const Predicate *predicate, const ice::DatapointValues &values,
                     const Next &next) const override;
  };

} // namespace tapis::diagramization
