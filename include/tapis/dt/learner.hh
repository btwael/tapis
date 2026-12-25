//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <functional>
#include <optional>
#include "tapis/attributes/attribute_source.hh"
#include "tapis/ice/hypothesis.hh"

namespace tapis::dt {

  //*-- Learner
  /// Learn over scalar datapoints. The context and attribute source are
  /// borrowed, so callers can share them with a larger learning pipeline.
  class Learner {
  public:
    Learner(z3::context &context, attributes::AttributeSource &source);

    //*- properties

    inline const ice::DatapointSet &sample() const { return _sample; }

    //*- methods

    bool add_constraints(const ice::DatapointConstraints &constraints);

    /// Lazy projections depend on the active tests. Rebuild them after
    /// a successful refinement before learning another tree.
    std::optional<ice::Hypothesis> learn(const std::function<bool()> &replay = {});

    /// Drop the sample and cached evaluations before releasing the points.
    /// Keep the current tests for the next sample.
    void reset();

  private:
    attributes::AttributeSource &_source;
    ice::DatapointSet _sample;
  };

} // namespace tapis::dt
