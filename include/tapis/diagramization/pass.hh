//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <functional>
#include "tapis/ice/datapoint.hh"
#include "tapis/ice/hypothesis.hh"
#include "tapis/learning_view.hh"

namespace tapis::diagramization {

  //*-- Pass
  /// A pass emits zero or more tuples for each input tuple.
  class Pass {
  public:
    using Emit = std::function<void(const ice::DatapointValues &)>;

    virtual ~Pass() = default;

    //*- methods

    virtual void project_view(const Predicate *predicate, LearningView &view) const = 0;

    virtual void project(const Predicate *predicate, const ice::DatapointValues &values, const Emit &emit) const = 0;

    virtual ice::LambdaDefinition lift(const ice::LambdaDefinition &definition) const;

    /// Return true if new evidence invalidates a projection of earlier samples.
    virtual bool observe(const ice::DatapointConstraints &constraints);

    virtual bool refine();
  };

} // namespace tapis::diagramization
