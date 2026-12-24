//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include "tapis/diagramization/pass.hh"
#include "tapis/quantifier.hh"

namespace tapis::diagramization {

  //*-- Quantification
  /// Use the same quantifier for the Boolean projection and the lifted classifier.
  class Quantification: public Pass {
  public:
    //*- methods

    void project_view(const Predicate *predicate, LearningView &view) const override;

    z3::expr project(z3::context &context, const Predicate *predicate, const ice::DatapointValues &source,
                     const Next &next) const override;

    ice::LambdaDefinition lift(const ice::LambdaDefinition &definition) const override;

    bool refine() override;

  protected:
    Quantification(QuantifierManager &manager, termface::core::Quantifier kind, bool quantify)
        : _manager(manager), _kind(kind), _quantify(quantify) {}

  private:
    QuantifierManager &_manager;
    termface::core::Quantifier _kind;
    bool _quantify;
  };

} // namespace tapis::diagramization
