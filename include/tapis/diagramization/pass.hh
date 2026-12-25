//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <functional>
#include "tapis/attributes/attribute.hh"
#include "tapis/ice/datapoint.hh"
#include "tapis/ice/hypothesis.hh"
#include "tapis/diagramization/problem.hh"

namespace tapis::diagramization {

  //*-- Pass
  /// Each pass combines the classifications returned by the following passes.
  class Pass {
  public:
    using Next = std::function<z3::expr(const Predicate *, const ice::DatapointValues &)>;

    virtual ~Pass() = default;

    //*- methods

    virtual void transform(Problem &problem);

    virtual z3::expr project(const ice::Datapoint *source, const Predicate *predicate,
                             const ice::DatapointValues &values, const Next &next) const = 0;

    virtual void lift(ice::Hypothesis &hypothesis) const;

    /// Return true if new evidence invalidates a projection of earlier samples.
    virtual bool observe(const ice::DatapointConstraints &constraints);

    /// Return the earlier points whose projection changes with the sample.
    virtual ice::Datapoints prepare(const ice::DatapointSet &sample, const attributes::Attributes &tests);

    virtual bool refine(const ice::DatapointSet &sample);

  protected:
    /// Default transformation for passes that preserve predicate identity.
    virtual void project_view(const Predicate *source, LearningView &view) const;
  };

} // namespace tapis::diagramization
