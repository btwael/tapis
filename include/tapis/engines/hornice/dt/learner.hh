//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <optional>
#include "tapis/engines/attributes/attribute_source.hh"
#include "tapis/engines/hornice/hypothesis.hh"

namespace tapis::HornICE::dt {

  //*-- Learner
  /// Learn over scalar datapoints. The context and attribute source are
  /// borrowed, so callers can share them with a larger learning pipeline.
  class Learner {
  public:
    Learner(z3::context &context, AttributeSource &source);

    //*- properties

    inline const DatapointSet &sample() const { return _sample; }

    //*- methods

    bool add_constraints(const DatapointConstraints &constraints);

    std::optional<Hypothesis> learn();

    /// Drop the sample and cached evaluations before releasing the points.
    /// Keep the current tests for the next sample.
    void reset();

  private:
    AttributeSource &_source;
    DatapointSet _sample;
  };

} // namespace tapis::HornICE::dt
