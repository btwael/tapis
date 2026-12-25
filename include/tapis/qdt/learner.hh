//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <iosfwd>
#include "tapis/attributes/attribute_synthesizer.hh"
#include "tapis/diagramization/pipeline.hh"
#include "tapis/dt/learner.hh"
#include "tapis/ice/learner.hh"
#include "tapis/quantifier.hh"

namespace tapis::qdt {

  /// Inspect the initial learning view without starting verification.
  void print_learning_views(std::ostream &out, QuantifierManager &manager);

  //*-- Learner
  class Learner: public ice::Learner {
  public:
    explicit Learner(QuantifierManager &quantifier_manager, bool quantify = true);

    //*- properties

    inline unsigned long initial_value_bound() const { return _attributes.initial_value_bound(); }

    //*- methods

    ice::LearningResult synthesize(const ice::DatapointConstraints &counterexamples) override;

  private:
    const Problem &_problem;
    ice::DatapointSet _concrete_sample;
    diagramization::Pipeline _diagramization;
    bool _lazy;
    attributes::AttributeSynthesizer _attributes;
    dt::Learner _decision_tree;

    //*- methods

    void reset_projection();

    bool replay();
  };

} // namespace tapis::qdt
