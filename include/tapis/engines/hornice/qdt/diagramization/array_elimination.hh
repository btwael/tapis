//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/engines/hornice/qdt/diagram.hh"

namespace tapis::HornICE::qdt {

  //*-- ArrayEliminationDiagramization
  class ArrayEliminationDiagramization: public Diagramization {
  public:
    //*- methods

    void project_view(const Predicate *predicate, LearningView &view) const override;

    void project(const Predicate *predicate, const DatapointValues &values, const Emit &emit) const override;
  };

} // namespace tapis::HornICE::qdt
