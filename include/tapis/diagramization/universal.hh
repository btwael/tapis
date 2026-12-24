//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/diagramization/pass.hh"
#include "tapis/quantifier.hh"

namespace tapis::diagramization {

  //*-- Universal
  class Universal: public Pass {
  public:
    Universal(QuantifierManager &quantifier_manager, bool quantify);

    //*- methods

    void project_view(const Predicate *predicate, LearningView &view) const override;

    void project(const Predicate *predicate, const ice::DatapointValues &values, const Emit &emit) const override;

    ice::LambdaDefinition lift(const ice::LambdaDefinition &definition) const override;

    bool refine() override;

  private:
    QuantifierManager &_quantifier_manager;
    bool _quantify;
  };

} // namespace tapis::diagramization
