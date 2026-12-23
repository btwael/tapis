//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <optional>
#include "tapis/engines/hornice/qdt/classifier.hh"
#include "tapis/engines/hornice/hypothesis.hh"

namespace tapis::HornICE::qdt {

  //*-- DecisionTreeLearner
  /// Learn over a fixed set of scalar variables, independently of their origin.
  class DecisionTreeLearner {
  public:
    DecisionTreeLearner(Classifier &classifier, z3::context &context);

    //*- properties

    inline const DatapointSet &sample() const { return _sample; }

    //*- methods

    bool add_constraints(const DatapointConstraints &constraints);

    std::optional<Hypothesis> learn();

    void reset(const LearningViews &views);

  private:
    Classifier &_classifier;
    DatapointSet _sample;
  };

} // namespace tapis::HornICE::qdt
