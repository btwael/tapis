//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <iosfwd>
#include "tapis/engines/attributes/attribute_synthesizer.hh"
#include "tapis/engines/hornice/learner.hh"
#include "tapis/engines/hornice/dt/learner.hh"
#include "tapis/engines/hornice/qdt/diagram.hh"
#include "tapis/engines/hornice/qdt/quantifier.hh"

namespace tapis::HornICE::qdt {

  /// Inspect the initial learning view without starting verification.
  void print_learning_views(std::ostream &out, QuantifierManager &manager);

  //*-- Learner
  class Learner: public tapis::HornICE::Learner {
  public:
    explicit Learner(QuantifierManager &quantifier_manager, bool quantify = true);

    //*- properties

    inline unsigned long initial_value_bound() const { return _attributes.initial_value_bound(); }

    //*- methods

    LearningResult synthesize(const DatapointConstraints &counterexamples) override;

  private:
    const Problem &_problem;
    DatapointSet _source_set;
    DiagramPipeline _diagramization;
    AttributeSynthesizer _attributes;
    dt::Learner _decision_tree;

    //*- methods

    void reset_diagrams();
  };

} // namespace tapis::HornICE::qdt
