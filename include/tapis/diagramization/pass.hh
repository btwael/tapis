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
  /// Each pass combines the classifications returned by the following passes.
  class Pass {
  public:
    using Next = std::function<z3::expr(const ice::DatapointValues &)>;

    virtual ~Pass() = default;

    //*- methods

    virtual void project_view(const Predicate *predicate, LearningView &view) const = 0;

    virtual z3::expr project(z3::context &context, const Predicate *predicate, const ice::DatapointValues &values,
                             const Next &next) const = 0;

    virtual ice::LambdaDefinition lift(const ice::LambdaDefinition &definition) const;

    /// Return true if new evidence invalidates a projection of earlier samples.
    virtual bool observe(const ice::DatapointConstraints &constraints);

    virtual bool refine();
  };

} // namespace tapis::diagramization
