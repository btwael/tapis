//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/engines/hornice/qdt/diagram.hh"
#include "tapis/engines/hornice/qdt/quantifier.hh"

namespace tapis::HornICE::qdt {

  //*-- UniversalDiagramization
  class UniversalDiagramization: public Diagramization {
  public:
    UniversalDiagramization(QuantifierManager &quantifier_manager, bool quantify);

    //*- methods

    void project_view(const Predicate *predicate, LearningView &view) const override;

    void project(const Predicate *predicate, const DatapointValues &values, const Emit &emit) const override;

    LambdaDefinition lift(const LambdaDefinition &definition) const override;

    bool refine() override;

  private:
    QuantifierManager &_quantifier_manager;
    bool _quantify;
  };

} // namespace tapis::HornICE::qdt
