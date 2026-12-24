//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <memory>
#include <optional>
#include "tapis/engines/attributes/attribute_synthesizer.hh"
#include "tapis/engines/hornice/hypothesis.hh"

namespace tapis::HornICE::qdt {

  //*-- DecisionTreeLearner
  /// Learn over a fixed set of scalar variables, independently of their origin.
  class DecisionTreeLearner {
  public:
    DecisionTreeLearner(z3::context &context, QuantifierManager &manager, const LearningViews &views);

    //*- properties

    inline const DatapointSet &sample() const { return _sample; }

    inline unsigned long initial_value_bound() const { return _attributes->initial_value_bound(); }

    //*- methods

    bool add_constraints(const DatapointConstraints &constraints);

    std::optional<Hypothesis> learn();

    void reset(const LearningViews &views);

  private:
    QuantifierManager &_manager;
    std::unique_ptr<AttributeSynthesizer> _attributes;
    DatapointSet _sample;
  };

} // namespace tapis::HornICE::qdt
